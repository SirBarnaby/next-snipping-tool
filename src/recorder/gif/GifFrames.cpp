#include "recorder/gif/GifFrames.h"

#include <objidl.h>
#include <propvarutil.h>
#include <shlwapi.h>

#include <algorithm>
#include <cstring>
#include <optional>
#include <stdexcept>

namespace snip::recorder::gif {
namespace {

// 256 MB in memory. Four 4K screens have half as many.
constexpr std::uint64_t MostPixels = 1ULL << 26;
constexpr UINT MostFrames = 1'000'000;
constexpr Hundredths InsteadOfTooShort{10};

std::optional<std::uint32_t> numberIn(IWICMetadataQueryReader& facts, const wchar_t* name) {
    PROPVARIANT value;
    PropVariantInit(&value);
    std::optional<std::uint32_t> number;
    if (SUCCEEDED(facts.GetMetadataByName(name, &value))) {
        if (value.vt == VT_UI2) {
            number = value.uiVal;
        } else if (value.vt == VT_UI1) {
            number = value.bVal;
        }
    }
    PropVariantClear(&value);
    return number;
}

Hundredths delayOf(IWICBitmapDecoder& decoder, UINT frame) {
    ComPtr<IWICBitmapFrameDecode> one;
    ComPtr<IWICMetadataQueryReader> facts;
    if (FAILED(decoder.GetFrame(frame, &one)) || FAILED(one->GetMetadataQueryReader(&facts))) {
        return InsteadOfTooShort;
    }
    const Hundredths delay{static_cast<int>(numberIn(*facts.Get(), L"/grctlext/Delay").value_or(0))};
    return delay < ShortestDelay ? InsteadOfTooShort : delay;
}

// This one and no other, whatever the file is and whichever decoders are on the PC.
ComPtr<IWICBitmapDecoder> decoderFor(IWICImagingFactory& factory, IStream& stream) {
    ComPtr<IWICBitmapDecoder> decoder;
    require(factory.CreateDecoder(GUID_ContainerFormatGif, &GUID_VendorMicrosoft, &decoder), "GIF decoder");
    require(decoder->Initialize(&stream, WICDecodeMetadataCacheOnDemand), "GIF");
    return decoder;
}

ComPtr<IWICImagingFactory> newFactory() {
    ComPtr<IWICImagingFactory> factory;
    require(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)), "WIC");
    return factory;
}

ComPtr<IStream> streamOf(const std::filesystem::path& file) {
    ComPtr<IStream> stream;
    require(SHCreateStreamOnFileEx(file.c_str(), STGM_READ | STGM_SHARE_DENY_NONE, 0, FALSE, nullptr, &stream), "the GIF");
    return stream;
}

}  // namespace

GifFrames::GifFrames(const std::filesystem::path& file) {
    open(*streamOf(file).Get());
}

GifFrames::GifFrames(std::span<const std::byte> file) {
    const auto factory = newFactory();
    ComPtr<IWICStream> stream;
    require(factory->CreateStream(&stream), "a stream");
    // It is only read, although Windows asks for memory that can be written.
    require(stream->InitializeFromMemory(const_cast<BYTE*>(reinterpret_cast<const BYTE*>(file.data())), static_cast<DWORD>(file.size())),
            "the GIF in memory");
    open(*stream.Get());
}

void GifFrames::open(IStream& stream) {
    factory_ = newFactory();
    decoder_ = decoderFor(*factory_.Get(), stream);

    ComPtr<IWICMetadataQueryReader> facts;
    require(decoder_->GetMetadataQueryReader(&facts), "about the GIF");
    const std::uint32_t width = numberIn(*facts.Get(), L"/logscrdesc/Width").value_or(0);
    const std::uint32_t height = numberIn(*facts.Get(), L"/logscrdesc/Height").value_or(0);
    UINT count = 0;
    require(decoder_->GetFrameCount(&count), "frames of the GIF");
    if (width == 0 || height == 0 || count == 0 || std::uint64_t{width} * height > MostPixels || count > MostFrames) {
        throw std::runtime_error("no GIF that can be shown");
    }
    delays_.reserve(count);
    for (UINT frame = 0; frame < count; ++frame) {
        delays_.push_back(delayOf(*decoder_.Get(), frame));
    }
    picture_ = Image(width, height);
}

const Image& GifFrames::picture(std::size_t frame) {
    if (frame >= delays_.size()) {
        throw std::out_of_range("no such frame");
    }
    if (frame + 1 < drawn_) {
        std::ranges::fill(picture_.pixels(), std::byte{0});
        afterwards_ = Afterwards::Stays;
        drawn_ = 0;
    }
    while (drawn_ <= frame) {
        isDamaged_ = !draw(drawn_++) || isDamaged_;
    }
    return picture_;
}

bool GifFrames::draw(std::size_t frame) {
    leave();
    ComPtr<IWICBitmapFrameDecode> one;
    ComPtr<IWICMetadataQueryReader> facts;
    if (FAILED(decoder_->GetFrame(static_cast<UINT>(frame), &one)) || FAILED(one->GetMetadataQueryReader(&facts))) {
        return false;
    }
    UINT width = 0;
    UINT height = 0;
    if (FAILED(one->GetSize(&width, &height)) || std::uint64_t{width} * height > MostPixels) {
        return false;
    }
    Place place{.left = numberIn(*facts.Get(), L"/imgdesc/Left").value_or(0),
                .top = numberIn(*facts.Get(), L"/imgdesc/Top").value_or(0)};
    if (place.left >= picture_.width() || place.top >= picture_.height()) {
        return false;
    }
    place.width = std::min(width, picture_.width() - place.left);
    place.height = std::min(height, picture_.height() - place.top);
    if (!readPixels(*one.Get(), place)) {
        return false;
    }

    constexpr std::uint32_t Clear = 2;
    constexpr std::uint32_t GoBack = 3;
    const std::uint32_t disposal = numberIn(*facts.Get(), L"/grctlext/Disposal").value_or(0);
    afterwards_ = disposal == Clear    ? Afterwards::IsCleared
                  : disposal == GoBack ? Afterwards::GoesBack
                                       : Afterwards::Stays;
    place_ = place;
    if (afterwards_ == Afterwards::GoesBack) {
        before_ = picture_;
    }
    const std::uint32_t* from = pixels_.data();
    for (std::uint32_t y = 0; y < place.height; ++y, from += place.width) {
        auto* const row = reinterpret_cast<std::uint32_t*>(picture_.row(place.top + y).data()) + place.left;
        for (std::uint32_t x = 0; x < place.width; ++x) {
            row[x] = from[x] >> 24 != 0 ? from[x] : row[x];
        }
    }
    return true;
}

// What the last frame does when its time is over.
void GifFrames::leave() {
    if (afterwards_ == Afterwards::IsCleared) {
        for (std::uint32_t y = 0; y < place_.height; ++y) {
            const auto row = picture_.row(place_.top + y);
            std::ranges::fill(row.subspan(place_.left * Image::BytesPerPixel, place_.width * Image::BytesPerPixel), std::byte{0});
        }
    } else if (afterwards_ == Afterwards::GoesBack) {
        std::ranges::copy(before_.pixels(), picture_.pixels().begin());
    }
    afterwards_ = Afterwards::Stays;
}

bool GifFrames::readPixels(IWICBitmapFrameDecode& frame, const Place& place) {
    ComPtr<IWICFormatConverter> pixels;
    const WICRect wanted{0, 0, static_cast<INT>(place.width), static_cast<INT>(place.height)};
    pixels_.resize(std::size_t{place.width} * place.height);
    const UINT stride = place.width * static_cast<UINT>(Image::BytesPerPixel);
    return SUCCEEDED(factory_->CreateFormatConverter(&pixels)) &&
           SUCCEEDED(pixels->Initialize(&frame, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0,
                                        WICBitmapPaletteTypeCustom)) &&
           SUCCEEDED(pixels->CopyPixels(&wanted, stride, stride * place.height, reinterpret_cast<BYTE*>(pixels_.data())));
}

bool isMoving(const std::filesystem::path& file) noexcept {
    try {
        UINT count = 0;
        return SUCCEEDED(decoderFor(*newFactory().Get(), *streamOf(file).Get())->GetFrameCount(&count)) && count > 1;
    } catch (const std::exception&) {
        return false;
    }
}

}  // namespace snip::recorder::gif

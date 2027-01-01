#include "files/Png.h"

#include "files/WicPacker.h"

#include <propvarutil.h>

namespace snip::files {

std::vector<std::byte> toPng(const Image& image) {
    return packWith(GUID_ContainerFormatPng, image, [](IPropertyBag2& options) {
        // One simple filter. Trying all of them for each row takes several times as long and makes
        // pictures of a screen hardly any smaller.
        setOption(options, L"FilterOption", VT_UI1, [](VARIANT& value) { value.bVal = WICPngFilterSub; });
    });
}

namespace {

// A camera that was held upright writes its picture on its side, and how to turn it beside it.
WICBitmapTransformOptions turnOf(IWICBitmapFrameDecode& frame) {
    ComPtr<IWICMetadataQueryReader> facts;
    PROPVARIANT value;
    PropVariantInit(&value);
    const bool isThere = SUCCEEDED(frame.GetMetadataQueryReader(&facts)) && SUCCEEDED(facts->GetMetadataByName(L"/app1/ifd/{ushort=274}", &value)) && value.vt == VT_UI2;
    const unsigned turn = isThere ? value.uiVal : 1;
    PropVariantClear(&value);
    switch (turn) {
        case 2: return WICBitmapTransformFlipHorizontal;
        case 3: return WICBitmapTransformRotate180;
        case 4: return WICBitmapTransformFlipVertical;
        case 5: return static_cast<WICBitmapTransformOptions>(WICBitmapTransformRotate270 | WICBitmapTransformFlipHorizontal);
        case 6: return WICBitmapTransformRotate90;
        case 7: return static_cast<WICBitmapTransformOptions>(WICBitmapTransformRotate90 | WICBitmapTransformFlipHorizontal);
        case 8: return WICBitmapTransformRotate270;
        default: return WICBitmapTransformRotate0;
    }
}

}  // namespace

std::optional<Image> fromPng(std::span<const std::byte> bytes) {
    ComPtr<IWICImagingFactory> factory;
    require(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)), "WIC");
    ComPtr<IWICStream> stream;
    require(factory->CreateStream(&stream), "WIC stream");
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICBitmapSource> pixels;
    UINT width = 0;
    UINT height = 0;
    if (bytes.empty() ||
        FAILED(stream->InitializeFromMemory(const_cast<BYTE*>(reinterpret_cast<const BYTE*>(bytes.data())),
                                            static_cast<DWORD>(bytes.size()))) ||
        FAILED(factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) ||
        FAILED(decoder->GetFrame(0, &frame)) ||
        FAILED(WICConvertBitmapSource(GUID_WICPixelFormat32bppBGRA, frame.Get(), &pixels))) {
        return std::nullopt;
    }
    if (const auto turn = turnOf(*frame.Get()); turn != WICBitmapTransformRotate0) {
        // Turning asks for the pixels in an order of its own, which is slow while they are still packed.
        ComPtr<IWICBitmap> unpacked;
        ComPtr<IWICBitmapFlipRotator> turned;
        if (FAILED(factory->CreateBitmapFromSource(pixels.Get(), WICBitmapCacheOnLoad, &unpacked)) ||
            FAILED(factory->CreateBitmapFlipRotator(&turned)) || FAILED(turned->Initialize(unpacked.Get(), turn))) {
            return std::nullopt;
        }
        pixels = turned;
    }
    if (FAILED(pixels->GetSize(&width, &height))) {
        return std::nullopt;
    }
    Image image(width, height);
    const auto size = static_cast<UINT>(image.pixels().size());
    if (FAILED(pixels->CopyPixels(nullptr, static_cast<UINT>(image.stride()), size,
                                  reinterpret_cast<BYTE*>(image.pixels().data())))) {
        return std::nullopt;
    }
    return image;
}

}  // namespace snip::files

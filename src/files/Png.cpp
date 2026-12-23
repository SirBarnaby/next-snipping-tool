#include "files/Png.h"

#include "win/Com.h"

#include <objidl.h>
#include <wincodec.h>

#include <algorithm>

namespace snip::files {

std::vector<std::byte> toPng(const Image& image) {
    ComPtr<IWICImagingFactory> factory;
    require(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)), "WIC");
    ComPtr<IStream> stream;
    require(CreateStreamOnHGlobal(nullptr, TRUE, &stream), "CreateStreamOnHGlobal");
    ComPtr<IWICBitmapEncoder> encoder;
    require(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder), "PNG encoder");
    require(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache), "PNG encoder set-up");
    ComPtr<IWICBitmapFrameEncode> frame;
    ComPtr<IPropertyBag2> options;
    require(encoder->CreateNewFrame(&frame, &options), "PNG frame");
    // One simple filter. Trying all of them for each row takes several times as long and makes
    // pictures of a screen hardly any smaller.
    PROPBAG2 name{};
    name.pstrName = const_cast<LPOLESTR>(L"FilterOption");
    VARIANT value{};
    value.vt = VT_UI1;
    value.bVal = WICPngFilterSub;
    require(options->Write(1, &name, &value), "PNG filter");
    require(frame->Initialize(options.Get()), "PNG frame set-up");
    require(frame->SetSize(image.width(), image.height()), "PNG size");
    // Smaller without what nobody needs.
    const bool opaque = image.isOpaque();
    WICPixelFormatGUID format = opaque ? GUID_WICPixelFormat24bppBGR : GUID_WICPixelFormat32bppBGRA;
    require(frame->SetPixelFormat(&format), "PNG format");
    ComPtr<IWICBitmap> source;
    require(factory->CreateBitmapFromMemory(
                image.width(), image.height(), opaque ? GUID_WICPixelFormat32bppBGR : GUID_WICPixelFormat32bppBGRA,
                static_cast<UINT>(image.stride()), static_cast<UINT>(image.pixels().size()),
                const_cast<BYTE*>(reinterpret_cast<const BYTE*>(image.pixels().data())), &source),
            "WIC bitmap");
    require(frame->WriteSource(source.Get(), nullptr), "PNG pixels");
    require(frame->Commit(), "PNG frame commit");
    require(encoder->Commit(), "PNG commit");

    STATSTG about{};
    require(stream->Stat(&about, STATFLAG_NONAME), "PNG size in bytes");
    HGLOBAL memory = nullptr;
    require(GetHGlobalFromStream(stream.Get(), &memory), "GetHGlobalFromStream");
    const auto* const bytes = static_cast<const std::byte*>(GlobalLock(memory));
    std::vector<std::byte> result(bytes, bytes + about.cbSize.QuadPart);
    GlobalUnlock(memory);
    return result;
}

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
        FAILED(WICConvertBitmapSource(GUID_WICPixelFormat32bppBGRA, frame.Get(), &pixels)) ||
        FAILED(pixels->GetSize(&width, &height))) {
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

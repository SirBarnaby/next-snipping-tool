#include "files/Png.h"

#include "files/WicPacker.h"

namespace snip::files {

std::vector<std::byte> toPng(const Image& image) {
    return packWith(GUID_ContainerFormatPng, image, [](IPropertyBag2& options) {
        // One simple filter. Trying all of them for each row takes several times as long and makes
        // pictures of a screen hardly any smaller.
        setOption(options, L"FilterOption", VT_UI1, [](VARIANT& value) { value.bVal = WICPngFilterSub; });
    });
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

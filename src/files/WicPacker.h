#pragma once

#include "core/Image.h"
#include "win/Com.h"

#include <objidl.h>
#include <wincodec.h>

#include <cstddef>
#include <functional>
#include <vector>

namespace snip::files {

// Packs a picture with one of Windows' own encoders. COM must be initialized on the thread. `set` gives the encoder
// its options. What a file has no alpha for has to be opaque already.
[[nodiscard]] inline std::vector<std::byte> packWith(const GUID& container, const Image& image, const std::function<void(IPropertyBag2&)>& set) {
    ComPtr<IWICImagingFactory> factory;
    require(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)), "WIC");
    ComPtr<IStream> stream;
    require(CreateStreamOnHGlobal(nullptr, TRUE, &stream), "CreateStreamOnHGlobal");
    ComPtr<IWICBitmapEncoder> encoder;
    require(factory->CreateEncoder(container, nullptr, &encoder), "encoder");
    require(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache), "encoder set-up");
    ComPtr<IWICBitmapFrameEncode> frame;
    ComPtr<IPropertyBag2> options;
    require(encoder->CreateNewFrame(&frame, &options), "frame");
    set(*options.Get());
    require(frame->Initialize(options.Get()), "frame set-up");
    require(frame->SetSize(image.width(), image.height()), "size of the picture");
    // Smaller without what nobody needs.
    const bool opaque = image.isOpaque();
    WICPixelFormatGUID format = opaque ? GUID_WICPixelFormat24bppBGR : GUID_WICPixelFormat32bppBGRA;
    require(frame->SetPixelFormat(&format), "format of the pixels");
    ComPtr<IWICBitmap> source;
    require(factory->CreateBitmapFromMemory(
                image.width(), image.height(), opaque ? GUID_WICPixelFormat32bppBGR : GUID_WICPixelFormat32bppBGRA,
                static_cast<UINT>(image.stride()), static_cast<UINT>(image.pixels().size()),
                const_cast<BYTE*>(reinterpret_cast<const BYTE*>(image.pixels().data())), &source),
            "WIC bitmap");
    require(frame->WriteSource(source.Get(), nullptr), "pixels");
    require(frame->Commit(), "frame commit");
    require(encoder->Commit(), "encoder commit");

    STATSTG about{};
    require(stream->Stat(&about, STATFLAG_NONAME), "size in bytes");
    HGLOBAL memory = nullptr;
    require(GetHGlobalFromStream(stream.Get(), &memory), "GetHGlobalFromStream");
    const auto* const bytes = static_cast<const std::byte*>(GlobalLock(memory));
    std::vector<std::byte> result(bytes, bytes + about.cbSize.QuadPart);
    GlobalUnlock(memory);
    return result;
}

template <typename Set>
void setOption(IPropertyBag2& options, const wchar_t* name, VARTYPE kind, Set set) {
    PROPBAG2 which{};
    which.pstrName = const_cast<LPOLESTR>(name);
    VARIANT value{};
    value.vt = kind;
    set(value);
    require(options.Write(1, &which, &value), "option of an encoder");
}

}  // namespace snip::files

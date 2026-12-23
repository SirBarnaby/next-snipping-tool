#include "draw/InkPicture.h"

#include "win/Com.h"

#include <d2d1_1.h>
#include <d3d11.h>
#include <inkrenderer.h>

#include <algorithm>
#include <cstdint>

namespace snip::draw {

namespace {

constexpr D2D1_PIXEL_FORMAT Format{DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED};

// Only the outside of a freeform snip is see-through, so mostly nothing changes here.
template <typename Change>
void changeColors(Image& image, Change change) {
    auto* const bytes = reinterpret_cast<std::uint8_t*>(image.pixels().data());
    for (std::size_t i = 0; i < image.pixels().size(); i += Image::BytesPerPixel) {
        if (const unsigned alpha = bytes[i + 3]; alpha != 255) {
            for (std::size_t color = i; color < i + 3; ++color) {
                bytes[color] = static_cast<std::uint8_t>(change(bytes[color], alpha));
            }
        }
    }
}

void divideByAlpha(Image& image) {
    changeColors(image, [](unsigned color, unsigned alpha) {
        return alpha == 0 ? 0 : std::min(255u, (color * 255 + alpha / 2) / alpha);
    });
}

ComPtr<ID2D1DeviceContext> makeContext() {
    // On the processor. It is quick enough for one picture, and it can't be lost halfway.
    ComPtr<ID3D11Device> device;
    require(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0,
                              D3D11_SDK_VERSION, &device, nullptr, nullptr),
            "D3D11CreateDevice");
    ComPtr<IDXGIDevice> chip;
    require(device.As(&chip), "IDXGIDevice");
    ComPtr<ID2D1Factory1> factory;
    require(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf()), "D2D1CreateFactory");
    ComPtr<ID2D1Device> drawing;
    require(factory->CreateDevice(chip.Get(), &drawing), "ID2D1Device");
    ComPtr<ID2D1DeviceContext> context;
    require(drawing->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &context), "ID2D1DeviceContext");
    return context;
}

ComPtr<ID2D1Bitmap1> makeBitmap(ID2D1DeviceContext& context, D2D1_SIZE_U size, D2D1_BITMAP_OPTIONS options,
                                const Image* image = nullptr) {
    ComPtr<ID2D1Bitmap1> bitmap;
    require(context.CreateBitmap(size, image ? image->pixels().data() : nullptr,
                                 image ? static_cast<UINT32>(image->stride()) : 0,
                                 D2D1::BitmapProperties1(options, Format), &bitmap),
            "a bitmap");
    return bitmap;
}

}  // namespace

Image multipliedByAlpha(Image picture) {
    changeColors(picture, [](unsigned color, unsigned alpha) { return (color * alpha + 127) / 255; });
    return picture;
}

Image withInk(const Image& picture, const Strokes& strokes, const Rect& crop) {
    const Image source = multipliedByAlpha(picture);
    const D2D1_SIZE_U size{static_cast<UINT32>(crop.width()), static_cast<UINT32>(crop.height())};

    const auto context = makeContext();
    const auto page = makeBitmap(*context.Get(), {source.width(), source.height()}, D2D1_BITMAP_OPTIONS_NONE, &source);
    const auto target = makeBitmap(*context.Get(), size, D2D1_BITMAP_OPTIONS_TARGET);
    const auto readable = makeBitmap(*context.Get(), size, D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW);
    ComPtr<IInkD2DRenderer> ink;
    require(CoCreateInstance(__uuidof(InkD2DRenderer), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&ink)), "InkD2DRenderer");

    context->SetTarget(target.Get());
    context->BeginDraw();
    context->Clear();
    context->SetTransform(D2D1::Matrix3x2F::Translation(static_cast<float>(-crop.left), static_cast<float>(-crop.top)));
    context->DrawBitmap(page.Get());
    // High contrast is about the screen. The colors in the file stay those that were chosen.
    const HRESULT drawn = ink->Draw(context.Get(), strokes.as<::IUnknown>().get(), FALSE);
    require(context->EndDraw(), "drawing on the snip");
    require(drawn, "drawing the strokes");
    require(readable->CopyFromBitmap(nullptr, target.Get(), nullptr), "reading what was drawn");
    D2D1_MAPPED_RECT rows{};
    require(readable->Map(D2D1_MAP_OPTIONS_READ, &rows), "reading what was drawn");
    Image result = Image::fromRows(size.width, size.height,
                                   {reinterpret_cast<const std::byte*>(rows.bits), std::size_t{rows.pitch} * size.height},
                                   rows.pitch);
    readable->Unmap();
    divideByAlpha(result);
    return result;
}

}  // namespace snip::draw

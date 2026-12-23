#include "ui/Sample.h"

#include <wincodec.h>

#include <cstdint>

namespace snip::ui {

Image samplePage(std::uint32_t width, std::uint32_t height) {
    Image page(width, height);
    auto* const pixels = reinterpret_cast<std::uint32_t*>(page.pixels().data());
    for (std::uint32_t y = 0; y < height; ++y) {
        for (std::uint32_t x = 0; x < width; ++x) {
            const bool title = y < height / 13;
            const bool line = !title && y % 34 > 20 && y % 34 < 28 && x > 40 && x + 60 + (y / 34 * 53) % 200 < width;
            const std::uint32_t bar = x % 90 < 60 ? (x / 90 * 71) % 160 + 40 : 0;
            const bool chart = x > width / 2 && y > height / 2 && y + bar > height;
            pixels[std::size_t{y} * width + x] = title ? 0xFF2B579A : chart ? 0xFF4A9E6B : line ? 0xFFB8B8B8 : 0xFFFFFFFF;
        }
    }
    return page;
}

PanelFacts samplePanel() {
    PanelFacts facts;
    for (int i = 0; i < PanelFacts::Side * PanelFacts::Side; ++i) {
        const int row = i / PanelFacts::Side;
        const int column = i % PanelFacts::Side;
        facts.pixels[static_cast<std::size_t>(i)] =
            look::rgb(row < 4 ? 0x2B579A : (row + column) % 5 == 0 ? 0x4A9E6B : 0xFFFFFF);
    }
    facts.position = {1204, 388};
    facts.area = Size{400, 400};
    return facts;
}

Image drawImage(Size size, Fonts& fonts, const std::function<void(const Canvas& canvas, ID2D1RenderTarget& target)>& draw) {
    ComPtr<IWICImagingFactory> pictures;
    require(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&pictures)), "WIC");
    Image image(static_cast<std::uint32_t>(size.width), static_cast<std::uint32_t>(size.height));
    ComPtr<IWICBitmap> drawn;
    require(pictures->CreateBitmap(image.width(), image.height(), GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &drawn),
            "a bitmap to draw into");
    ComPtr<ID2D1Factory> factory;
    require(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf()), "D2D1CreateFactory");
    ComPtr<ID2D1RenderTarget> target;
    require(factory->CreateWicBitmapRenderTarget(drawn.Get(), D2D1::RenderTargetProperties(), &target), "a target");
    // Smooth in shades of gray, because what is behind it isn't always known.
    target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    target->BeginDraw();
    draw(Canvas(*target.Get(), fonts), *target.Get());
    require(target->EndDraw(), "drawing into memory");
    require(drawn->CopyPixels(nullptr, static_cast<UINT>(image.stride()), static_cast<UINT>(image.pixels().size()),
                              reinterpret_cast<BYTE*>(image.pixels().data())),
            "reading what was drawn");
    return image;
}

ComPtr<ID2D1Bitmap> toBitmap(ID2D1RenderTarget& target, const Image& image) {
    ComPtr<ID2D1Bitmap> bitmap;
    require(target.CreateBitmap(D2D1::SizeU(image.width(), image.height()), image.pixels().data(),
                                static_cast<UINT32>(image.stride()),
                                D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)),
                                &bitmap),
            "a bitmap");
    return bitmap;
}

}  // namespace snip::ui

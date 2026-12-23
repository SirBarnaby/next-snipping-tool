#include "ui/Painter.h"

namespace snip::ui {

const Image& Painter::paint(Size size, Fonts& fonts, const Draw& draw) {
    if (!pictures_) {
        require(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&pictures_)), "WIC");
        require(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory_.GetAddressOf()), "D2D1CreateFactory");
    }
    const auto width = static_cast<std::uint32_t>(size.width);
    const auto height = static_cast<std::uint32_t>(size.height);
    if (!target_ || image_.width() != width || image_.height() != height) {
        target_.Reset();
        drawn_.Reset();
        image_ = Image(width, height);
        require(pictures_->CreateBitmap(width, height, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &drawn_),
                "a bitmap to draw into");
        require(factory_->CreateWicBitmapRenderTarget(drawn_.Get(), D2D1::RenderTargetProperties(), &target_), "a target");
        // Smooth in shades of gray, because what is behind it isn't always known.
        target_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    }
    target_->BeginDraw();
    draw(Canvas(*target_.Get(), fonts), *target_.Get());
    if (const HRESULT result = target_->EndDraw(); FAILED(result)) {
        target_.Reset();  // the next one starts afresh
        require(result, "drawing into memory");
    }
    require(drawn_->CopyPixels(nullptr, static_cast<UINT>(image_.stride()), static_cast<UINT>(image_.pixels().size()),
                               reinterpret_cast<BYTE*>(image_.pixels().data())),
            "reading what was drawn");
    return image_;
}

}  // namespace snip::ui

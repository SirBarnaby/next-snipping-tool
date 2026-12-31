#include "ui/PinFace.h"

#include "theme/AccentLine.h"
#include "ui/Paint.h"
#include "ui/Sample.h"
#include "win/Bitmap.h"
#include "win/Handle.h"

#include <d2d1_1.h>

#include <algorithm>
#include <system_error>
#include <utility>

namespace snip::ui {

ID2D1DCRenderTarget& PinPainter::target() {
    if (!target_) {
        ComPtr<ID2D1Factory1> factory;
        require(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf()), "D2D1CreateFactory");
        const auto format = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
        require(factory->CreateDCRenderTarget(&format, &target_), "CreateDCRenderTarget");
    }
    return *target_.Get();
}

std::shared_ptr<graphics::DeviceAhead> PinPainter::chip() {
    auto chip = chip_.lock();
    if (!chip) {
        chip = std::make_shared<graphics::DeviceAhead>();
        chip_ = chip;
    }
    return chip;
}

void PinPainter::makeAgain() noexcept {
    target_.Reset();
    chip_.reset();
    ++round_;
}

void paintPin(const Canvas& canvas, ID2D1RenderTarget& target, ID2D1Bitmap* picture, Size size, int edge, look::Color color) {
    const Rect inside{edge, edge, edge + size.width, edge + size.height};
    canvas.clear({0, 0, 0, 0});
    const D2D1_RECT_F place = toF(inside);
    // Words in a smaller picture stay readable only this way.
    ComPtr<ID2D1DeviceContext> context;
    if (size.width < static_cast<int>(picture->GetPixelSize().width) &&
        SUCCEEDED(target.QueryInterface(IID_PPV_ARGS(&context)))) {
        context->DrawBitmap(picture, &place, 1.0f, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
    } else {
        canvas.picture(inside, picture);
    }
    if (edge > 0) {
        for (const Rect& side : look::outlineAround(inside, edge).line) {
            canvas.fill(side, color);
        }
    }
}

void PinLayers::place(graphics::Composition& all, const Rect& inside, int edge, look::Color color) {
    if (colorNow != color) {
        surface = all.makeColor(color);
        colorNow = color;
    }
    all.fill(line, surface.Get(), edge > 0 ? inside.grown(edge) : Rect{});
    all.setSmooth(picture, inside.width() != picture.width);
    all.put(picture, {inside.left, inside.top}, inside);
}

// ---- one that stays as it is

namespace {

BLENDFUNCTION blendOf(int opacity) {
    return {AC_SRC_OVER, 0, static_cast<BYTE>(opacity * 255 / 100), AC_SRC_ALPHA};
}

}  // namespace

void StillFace::setPicture(std::shared_ptr<const Image> picture) {
    picture_ = std::move(picture);
    bitmap_.Reset();
}

void StillFace::bringPicture() {
    if (!bitmap_ || bitmapRound_ != painter_.round()) {
        ID2D1RenderTarget& target = painter_.target();
        bitmap_ = picture_->isOpaque() ? toBitmap(target, *picture_) : toBitmap(target, multipliedByAlpha(*picture_));
        bitmapRound_ = painter_.round();
    }
}

void StillFace::draw(const PinShape& shape, int edge, look::Color color) {
    const Rect area = shape.area();
    SIZE size{area.width() + 2 * edge, area.height() + 2 * edge};
    const Bitmap bitmap(size.cx, size.cy);
    const Owned<HDC, DeleteDC> memory(CreateCompatibleDC(nullptr));
    if (!bitmap.handle || !memory) {
        throwLastError("memory for a pin");
    }
    const HGDIOBJ before = SelectObject(memory.get(), bitmap.handle.get());
    const auto paint = [&] {
        bringPicture();
        ID2D1DCRenderTarget& target = painter_.target();
        const RECT whole{0, 0, size.cx, size.cy};
        require(target.BindDC(memory.get(), &whole), "BindDC");
        target.BeginDraw();
        paintPin(Canvas(target, painter_.fonts()), target, bitmap_.Get(), {area.width(), area.height()}, edge, color);
        require(target.EndDraw(), "EndDraw");
    };
    try {
        paint();
    } catch (const std::system_error&) {
        painter_.makeAgain();  // the graphics chip was reset meanwhile, which any of the steps can notice
        paint();
    }
    GdiFlush();
    POINT place{area.left - edge, area.top - edge};
    POINT start{};
    BLENDFUNCTION blend = blendOf(shape.opacity());
    const BOOL worked = UpdateLayeredWindow(window_, nullptr, &place, &size, memory.get(), &start, 0, &blend, ULW_ALPHA);
    SelectObject(memory.get(), before);
    if (!worked) {
        throwLastError("UpdateLayeredWindow");
    }
}

// The picture stays as Windows has it.
void StillFace::fade(const PinShape& shape) {
    BLENDFUNCTION blend = blendOf(shape.opacity());
    UpdateLayeredWindow(window_, nullptr, nullptr, nullptr, nullptr, nullptr, 0, &blend, ULW_ALPHA);
}

// ---- one that plays

PlayingFace::Layers::Layers(std::shared_ptr<graphics::DeviceAhead> ahead, HWND window) : chip(std::move(ahead)), all(chip->get(), window) {
    pin.addTo(all);
}

// The chip may have been reset, which any of the steps can notice. Then everything on it is made
// once more.
template <typename Work>
void PlayingFace::onChip(Work work) {
    const auto attempt = [&] {
        if (layers_ && layers_->all.isLost()) {
            painter_.makeAgain();
        }
        if (!layers_ || round_ != painter_.round()) {
            layers_.reset();
            layers_.emplace(painter_.chip(), window_);
            round_ = painter_.round();
            bringPicture();
            if (shape_) {
                place();
            }
        }
        work();
        layers_->all.show();
    };
    try {
        attempt();
    } catch (const std::system_error&) {
        painter_.makeAgain();
        attempt();
    }
}

void PlayingFace::bringPicture() {
    if (!picture_) {
        return;
    }
    if (picture_->whole() != Rect{0, 0, layers_->pin.picture.width, layers_->pin.picture.height}) {
        isOpaque_ = picture_->isOpaque();  // all pictures of a GIF are alike in that
    }
    if (isOpaque_) {  // many times a second, so without a copy
        layers_->all.drawWhole(layers_->pin.picture, *picture_, true);
    } else {
        layers_->all.drawWhole(layers_->pin.picture, multipliedByAlpha(*picture_), false);
    }
}

void PlayingFace::place() {
    const Rect area = shape_->area();
    layers_->pin.place(layers_->all, {edge_, edge_, edge_ + area.width(), edge_ + area.height()}, edge_, color_);
    layers_->all.setOpacity(shape_->opacity() / 100.0);
}

void PlayingFace::setPicture(std::shared_ptr<const Image> picture) {
    const bool hasRoom = picture_ && picture_->width() == picture->width() && picture_->height() == picture->height();
    picture_ = std::move(picture);
    if (hasRoom && shape_) {
        onChip([this] { bringPicture(); });
    } else {
        layers_.reset();  // draw() follows, with the new size
    }
}

void PlayingFace::draw(const PinShape& shape, int edge, look::Color color) {
    shape_ = shape;
    edge_ = edge;
    color_ = color;
    onChip([this] { place(); });
    const Rect area = shape.area();
    SetWindowPos(window_, nullptr, area.left - edge, area.top - edge, area.width() + 2 * edge, area.height() + 2 * edge,
                 SWP_NOZORDER | SWP_NOACTIVATE);
}

void PlayingFace::fade(const PinShape& shape) {
    shape_ = shape;
    onChip([this] { layers_->all.setOpacity(shape_->opacity() / 100.0); });
}

// One that is paused gets no pictures, by which it would notice that the chip was reset.
void PlayingFace::repair() {
    if (shape_) {
        onChip([] {});
    }
}

}  // namespace snip::ui

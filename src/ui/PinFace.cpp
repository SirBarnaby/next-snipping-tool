#include "ui/PinFace.h"

#include "theme/AccentLine.h"
#include "ui/Sample.h"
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

const graphics::Device& PinPainter::chip() {
    if (!chip_) {
        chip_ = graphics::createDevice();
    }
    return *chip_;
}

void PinPainter::makeAgain() noexcept {
    target_.Reset();
    chip_.reset();
    ++round_;
}

void paintPin(const Canvas& canvas, ID2D1RenderTarget& target, ID2D1Bitmap* picture, Size size, int edge, look::Color accent) {
    const Rect inside{edge, edge, edge + size.width, edge + size.height};
    canvas.clear({0, 0, 0, 0});
    const D2D1_RECT_F place{static_cast<float>(inside.left), static_cast<float>(inside.top),
                            static_cast<float>(inside.right), static_cast<float>(inside.bottom)};
    // Words in a smaller picture stay readable only this way.
    ComPtr<ID2D1DeviceContext> context;
    if (size.width < static_cast<int>(picture->GetPixelSize().width) &&
        SUCCEEDED(target.QueryInterface(IID_PPV_ARGS(&context)))) {
        context->DrawBitmap(picture, &place, 1.0f, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
    } else {
        canvas.picture(inside, picture);
    }
    if (edge > 0) {
        const auto outline = look::doubleOutlineAround(inside, edge / 3);
        for (std::size_t side = 0; side < outline.line.size(); ++side) {
            canvas.fill(outline.inner[side], look::DoubleOutline::InnerColor);
            canvas.fill(outline.line[side], accent);
            canvas.fill(outline.outer[side], look::DoubleOutline::OuterColor);
        }
    }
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
        bitmap_ = toBitmap(painter_.target(), picture_->isOpaque() ? *picture_ : multipliedByAlpha(*picture_));
        bitmapRound_ = painter_.round();
    }
}

void StillFace::draw(const PinShape& shape, int edge, look::Color accent) {
    const Rect area = shape.area();
    SIZE size{area.width() + 2 * edge, area.height() + 2 * edge};
    BITMAPINFO about{};
    about.bmiHeader = {sizeof(BITMAPINFOHEADER), size.cx, -size.cy, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    void* pixels = nullptr;
    const Owned<HBITMAP, DeleteObject> bitmap(CreateDIBSection(nullptr, &about, DIB_RGB_COLORS, &pixels, nullptr, 0));
    const Owned<HDC, DeleteDC> memory(CreateCompatibleDC(nullptr));
    if (!bitmap || !memory) {
        throwLastError("memory for a pin");
    }
    const HGDIOBJ before = SelectObject(memory.get(), bitmap.get());
    const auto paint = [&] {
        bringPicture();
        ID2D1DCRenderTarget& target = painter_.target();
        const RECT whole{0, 0, size.cx, size.cy};
        require(target.BindDC(memory.get(), &whole), "BindDC");
        target.BeginDraw();
        paintPin(Canvas(target, painter_.fonts()), target, bitmap_.Get(), {area.width(), area.height()}, edge, accent);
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

PlayingFace::Layers::Layers(const graphics::Device& chip, HWND window)
    : all(chip, window), white(all.makeColor(look::DoubleOutline::InnerColor)), black(all.makeColor(look::DoubleOutline::OuterColor)) {
    all.add(picture);
    for (auto& line : outline) {
        all.add(line);
    }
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
    const int width = static_cast<int>(picture_->width());
    const int height = static_cast<int>(picture_->height());
    auto& layer = layers_->picture;
    if (layer.width != width || layer.height != height) {
        isOpaque_ = picture_->isOpaque();  // all pictures of a GIF are alike in that
        layers_->all.makeRoom(layer, width, height, isOpaque_);
    }
    if (isOpaque_) {
        layers_->all.draw(layer, *picture_, {0, 0, width, height});
    } else {
        layers_->all.draw(layer, multipliedByAlpha(*picture_), {0, 0, width, height});
    }
}

void PlayingFace::place() {
    const Rect area = shape_->area();
    const Rect inside{edge_, edge_, edge_ + area.width(), edge_ + area.height()};
    auto& all = layers_->all;
    all.setSmooth(layers_->picture, area.width() != layers_->picture.width);
    all.put(layers_->picture, {edge_, edge_}, inside);
    if (layers_->accentColor != accent_) {
        layers_->accent = all.makeColor(accent_);
        layers_->accentColor = accent_;
    }
    const auto lines = edge_ > 0 ? look::doubleOutlineAround(inside, edge_ / 3) : look::DoubleOutline{};
    for (std::size_t side = 0; side < lines.line.size(); ++side) {
        all.fill(layers_->outline[side], layers_->white.Get(), lines.inner[side]);
        all.fill(layers_->outline[4 + side], layers_->accent.Get(), lines.line[side]);
        all.fill(layers_->outline[8 + side], layers_->black.Get(), lines.outer[side]);
    }
    all.setOpacity(shape_->opacity() / 100.0);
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

void PlayingFace::draw(const PinShape& shape, int edge, look::Color accent) {
    shape_ = shape;
    edge_ = edge;
    accent_ = accent;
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

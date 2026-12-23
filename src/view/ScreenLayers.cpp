#include "view/ScreenLayers.h"

#include "theme/AccentLine.h"

#include <dxgi1_2.h>

#include <algorithm>
#include <utility>

namespace snip::view {

namespace {

// Windows wants colors already multiplied by how solid they are.
std::uint32_t multiplied(look::Color color) noexcept {
    const auto part = [&](std::uint8_t value) { return static_cast<std::uint32_t>((value * color.alpha + 127) / 255); };
    return static_cast<std::uint32_t>(color.alpha) << 24 | part(color.red) << 16 | part(color.green) << 8 | part(color.blue);
}

// Where a new part of a surface has to be drawn. Windows keeps several in one texture.
class Drawing {
public:
    Drawing(IDCompositionSurface& surface, const Rect& part) : surface_(surface) {
        const RECT area{part.left, part.top, part.right, part.bottom};
        POINT at{};
        require(surface.BeginDraw(&area, IID_PPV_ARGS(&texture_), &at), "BeginDraw");
        box_ = {static_cast<UINT>(at.x), static_cast<UINT>(at.y), 0, static_cast<UINT>(at.x + part.width()),
                static_cast<UINT>(at.y + part.height()), 1};
    }
    ~Drawing() { surface_.EndDraw(); }
    Drawing(const Drawing&) = delete;
    Drawing& operator=(const Drawing&) = delete;

    [[nodiscard]] ID3D11Texture2D* texture() const noexcept { return texture_.Get(); }
    [[nodiscard]] const D3D11_BOX& box() const noexcept { return box_; }

private:
    IDCompositionSurface& surface_;
    ComPtr<ID3D11Texture2D> texture_;
    D3D11_BOX box_{};
};

}  // namespace

std::array<Rect, 4> around(const Rect& whole, const Rect& hole) noexcept {
    const Rect in = hole.intersected(whole);
    if (in.empty()) {
        return {whole};
    }
    return {Rect{whole.left, whole.top, whole.right, in.top}, Rect{whole.left, in.bottom, whole.right, whole.bottom},
            Rect{whole.left, in.top, in.left, in.bottom}, Rect{in.right, in.top, whole.right, in.bottom}};
}

ScreenLayers::ScreenLayers(graphics::Device device, HWND window, const Rect& screen)
    : device_(std::move(device)), screen_(screen) {
    ComPtr<IDXGIDevice> dxgi;
    require(device_.device.As(&dxgi), "IDXGIDevice");
    require(DCompositionCreateDevice(dxgi.Get(), IID_PPV_ARGS(&composition_)), "DCompositionCreateDevice");
    require(composition_->CreateTargetForHwnd(window, TRUE, &target_), "CreateTargetForHwnd");
    require(composition_->CreateVisual(&root_), "CreateVisual");
    // One pixel of a color is made as large as needed, with sharp edges.
    require(root_->SetBitmapInterpolationMode(DCOMPOSITION_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR), "SetBitmapInterpolationMode");
    require(root_->SetBorderMode(DCOMPOSITION_BORDER_MODE_HARD), "SetBorderMode");
    require(target_->SetRoot(root_.Get()), "SetRoot");

    add(picture_);
    std::ranges::for_each(dimmed_, [this](Layer& layer) { add(layer); });
    std::ranges::for_each(guides_, [this](Layer& layer) { add(layer); });
    std::ranges::for_each(outline_, [this](Layer& layer) { add(layer); });
    add(freeform_);
    add(panel_);
    add(toolbar_);
    dimColor_ = makeColor(look::Dim);
    picture_.size = {screen.width(), screen.height()};
    picture_.surface = makeSurface(screen.width(), screen.height(), true);
    setLines({.line = look::rgb(0xFFFFFF), .edge = look::rgb(0x000000)});
}

ComPtr<IDCompositionSurface> ScreenLayers::makeSurface(int width, int height, bool isOpaque) const {
    ComPtr<IDCompositionSurface> surface;
    require(composition_->CreateSurface(static_cast<UINT>(width), static_cast<UINT>(height), DXGI_FORMAT_B8G8R8A8_UNORM,
                                        isOpaque ? DXGI_ALPHA_MODE_IGNORE : DXGI_ALPHA_MODE_PREMULTIPLIED, &surface),
            "CreateSurface");
    return surface;
}

ComPtr<IDCompositionSurface> ScreenLayers::makeColor(look::Color color) const {
    auto surface = makeSurface(1, 1, false);
    const std::uint32_t pixel = multiplied(color);
    const Drawing drawing(*surface.Get(), {0, 0, 1, 1});
    device_.context->UpdateSubresource(drawing.texture(), 0, &drawing.box(), &pixel, sizeof pixel, 0);
    return surface;
}

void ScreenLayers::add(Layer& layer) {
    require(composition_->CreateVisual(&layer.visual), "CreateVisual");
    // Behind no other one, which means on top of all of them.
    require(root_->AddVisual(layer.visual.Get(), FALSE, nullptr), "AddVisual");
}

// ---- moving

void ScreenLayers::setContent(Layer& layer, IDCompositionSurface* surface) {
    if (layer.shown != surface) {
        require(layer.visual->SetContent(surface), "SetContent");
        layer.shown = surface;
        isNew_ = true;
    }
}

void ScreenLayers::fill(Layer& layer, IDCompositionSurface* color, const Rect& place) {
    const Rect here = place.intersected(screen_);
    setContent(layer, here.empty() ? nullptr : color);
    if (here.empty() || here == layer.place) {
        return;
    }
    // Moved on the pixels of this screen, and as many times as large as the one pixel of the color.
    const D2D_MATRIX_3X2_F shape{static_cast<float>(here.width()), 0, 0, static_cast<float>(here.height()),
                                 static_cast<float>(here.left - screen_.left), static_cast<float>(here.top - screen_.top)};
    require(layer.visual->SetTransform(shape), "SetTransform");
    layer.place = here;
    isNew_ = true;
}

void ScreenLayers::put(Layer& layer, std::optional<Point> corner) {
    const Rect place = corner ? Rect{corner->x, corner->y, corner->x + layer.size.width, corner->y + layer.size.height} : Rect{};
    const bool isHere = !place.intersected(screen_).empty();
    setContent(layer, isHere ? layer.surface.Get() : nullptr);
    if (!isHere || place == layer.place) {
        return;
    }
    require(layer.visual->SetOffsetX(static_cast<float>(place.left - screen_.left)), "SetOffsetX");
    require(layer.visual->SetOffsetY(static_cast<float>(place.top - screen_.top)), "SetOffsetY");
    layer.place = place;
    isNew_ = true;
}

void ScreenLayers::dim(const std::optional<Rect>& area, bool isOutlined) {
    const auto parts = around(screen_, area.value_or(Rect{}));
    for (std::size_t i = 0; i < parts.size(); ++i) {
        fill(dimmed_[i], dimColor_.Get(), parts[i]);
    }
    outline(isOutlined ? area : std::nullopt);
}

void ScreenLayers::outline(const std::optional<Rect>& area) {
    const auto shape = area ? look::outlineAround(*area, lines_.width) : look::Outline{};
    for (std::size_t i = 0; i < shape.line.size(); ++i) {
        fill(outline_[i], lineColor_.Get(), shape.line[i]);
        fill(outline_[4 + i], edgeColor_.Get(), shape.edge[i]);
    }
}

void ScreenLayers::guide(const std::optional<Point>& crossing) {
    std::array<Rect, 4> parts{};
    if (crossing && screen_.contains(*crossing)) {
        const auto [x, y] = *crossing;
        const int width = lines_.width;
        parts = {Rect{screen_.left, y, screen_.right, y + width}, Rect{screen_.left, y + width, screen_.right, y + 2 * width},
                 Rect{x, screen_.top, x + width, screen_.bottom}, Rect{x + width, screen_.top, x + 2 * width, screen_.bottom}};
    }
    // The edges first, so that the lines cross on top of them.
    fill(guides_[0], edgeColor_.Get(), parts[1]);
    fill(guides_[1], edgeColor_.Get(), parts[3]);
    fill(guides_[2], lineColor_.Get(), parts[0]);
    fill(guides_[3], lineColor_.Get(), parts[2]);
}

// ---- drawing

void ScreenLayers::setLines(const Lines& lines) {
    if (lineColor_ && lines.line == lines_.line && lines.edge == lines_.edge) {
        lines_ = lines;
        return;
    }
    lines_ = lines;
    lineColor_ = makeColor(lines.line);
    edgeColor_ = makeColor(lines.edge);
}

void ScreenLayers::setPicture(const capture::ScreenPicture* picture) {
    if (picture) {
        // Only what is on this screen fits. It can have changed its size a moment ago.
        const Rect part{0, 0, std::min(screen_.width(), picture->screen.width()),
                        std::min(screen_.height(), picture->screen.height())};
        const Drawing drawing(*picture_.surface.Get(), part);
        const D3D11_BOX from{0, 0, 0, static_cast<UINT>(part.right), static_cast<UINT>(part.bottom), 1};
        device_.context->CopySubresourceRegion(drawing.texture(), 0, drawing.box().left, drawing.box().top, 0,
                                               picture->texture.Get(), 0, &from);
        isNew_ = true;
    }
    put(picture_, picture ? std::optional(Point{screen_.left, screen_.top}) : std::nullopt);
}

void ScreenLayers::draw(Layer& layer, const Image& picture, const Rect& changed) {
    const ui::Size size{static_cast<int>(picture.width()), static_cast<int>(picture.height())};
    if (!layer.surface || layer.size.width != size.width || layer.size.height != size.height) {
        layer.surface = makeSurface(size.width, size.height, false);
        layer.size = size;
        layer.place = {};
        setContent(layer, nullptr);
    }
    const Drawing drawing(*layer.surface.Get(), changed);
    const std::byte* const from = picture.row(static_cast<std::uint32_t>(changed.top)).data() +
                                  static_cast<std::size_t>(changed.left) * Image::BytesPerPixel;
    device_.context->UpdateSubresource(drawing.texture(), 0, &drawing.box(), from, static_cast<UINT>(picture.stride()), 0);
    isNew_ = true;
}

void ScreenLayers::drawToolbar(const Image& picture) {
    draw(toolbar_, picture, {0, 0, static_cast<int>(picture.width()), static_cast<int>(picture.height())});
}
void ScreenLayers::placeToolbar(std::optional<Point> corner) {
    put(toolbar_, corner);
}
void ScreenLayers::drawPanel(const Image& picture) {
    draw(panel_, picture, {0, 0, static_cast<int>(picture.width()), static_cast<int>(picture.height())});
}
void ScreenLayers::placePanel(std::optional<Point> corner) {
    put(panel_, corner);
}

void ScreenLayers::drawFreeform(const Image& part, Point corner) {
    const Image nothing = freeform_.shown ? Image{} : Image(static_cast<std::uint32_t>(screen_.width()), static_cast<std::uint32_t>(screen_.height()));
    if (!freeform_.shown) {
        draw(freeform_, nothing, {0, 0, screen_.width(), screen_.height()});  // the line before is gone
        put(freeform_, Point{screen_.left, screen_.top});
    }
    const Rect place{corner.x - screen_.left, corner.y - screen_.top, corner.x - screen_.left + static_cast<int>(part.width()),
                     corner.y - screen_.top + static_cast<int>(part.height())};
    const Drawing drawing(*freeform_.surface.Get(), place);
    device_.context->UpdateSubresource(drawing.texture(), 0, &drawing.box(), part.pixels().data(), static_cast<UINT>(part.stride()), 0);
    isNew_ = true;
}
void ScreenLayers::removeFreeform() {
    setContent(freeform_, nullptr);
}

void ScreenLayers::show() {
    if (std::exchange(isNew_, false)) {
        require(composition_->Commit(), "Commit");
    }
}

void ScreenLayers::clear() {
    for (Layer* const layer : {&picture_, &freeform_, &panel_, &toolbar_}) {
        setContent(*layer, nullptr);
    }
    for (Layer& layer : dimmed_) {
        setContent(layer, nullptr);
    }
    guide(std::nullopt);
    outline(std::nullopt);
}

}  // namespace snip::view

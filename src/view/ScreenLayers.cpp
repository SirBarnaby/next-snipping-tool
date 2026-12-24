#include "view/ScreenLayers.h"

#include "theme/AccentLine.h"

#include <algorithm>
#include <utility>

namespace snip::view {

std::array<Rect, 4> around(const Rect& whole, const Rect& hole) noexcept {
    const Rect in = hole.intersected(whole);
    if (in.empty()) {
        return {whole};
    }
    return {Rect{whole.left, whole.top, whole.right, in.top}, Rect{whole.left, in.bottom, whole.right, whole.bottom},
            Rect{whole.left, in.top, in.left, in.bottom}, Rect{in.right, in.top, whole.right, in.bottom}};
}

ScreenLayers::ScreenLayers(graphics::Device device, HWND window, const Rect& screen)
    : screen_(screen), layers_(std::move(device), window) {
    const auto add = [this](Layer& layer) { layers_.add(layer); };
    add(picture_);
    std::ranges::for_each(dimmed_, add);
    std::ranges::for_each(guides_, add);
    std::ranges::for_each(outline_, add);
    add(freeform_);
    add(panel_);
    add(note_);
    add(toolbar_);
    dimColor_ = layers_.makeColor(look::Dim);
    layers_.makeRoom(picture_, screen.width(), screen.height(), true);
    setLines({.line = look::rgb(0xFFFFFF), .edge = look::rgb(0x000000)});
}

Rect ScreenLayers::here(const Rect& place) const noexcept {
    const Rect part = place.intersected(screen_);
    return part.empty() ? Rect{} : part.moved(-screen_.left, -screen_.top);
}

void ScreenLayers::fill(Layer& layer, const graphics::Composition::Surface& color, const Rect& place) {
    layers_.fill(layer, color.Get(), here(place));
}

void ScreenLayers::dim(const std::optional<Rect>& area, bool isOutlined) {
    const auto parts = around(screen_, area.value_or(Rect{}));
    for (std::size_t i = 0; i < parts.size(); ++i) {
        fill(dimmed_[i], dimColor_, parts[i]);
    }
    outline(isOutlined ? area : std::nullopt);
}

void ScreenLayers::outline(const std::optional<Rect>& area) {
    const auto shape = area ? look::outlineAround(*area, lines_.width) : look::Outline{};
    for (std::size_t i = 0; i < shape.line.size(); ++i) {
        fill(outline_[i], lineColor_, shape.line[i]);
        fill(outline_[4 + i], edgeColor_, shape.edge[i]);
    }
}

void ScreenLayers::guide(const std::optional<Point>& crossing) {
    std::array<Rect, 4> parts{};
    if (crossing && screen_.contains(*crossing)) {
        const auto [x, y] = *crossing;
        const int width = lines_.width;
        const int whole = width + look::EdgeWidth;
        parts = {Rect{screen_.left, y, screen_.right, y + width}, Rect{screen_.left, y + width, screen_.right, y + whole},
                 Rect{x, screen_.top, x + width, screen_.bottom}, Rect{x + width, screen_.top, x + whole, screen_.bottom}};
    }
    // The edges first, so that the lines cross on top of them.
    fill(guides_[0], edgeColor_, parts[1]);
    fill(guides_[1], edgeColor_, parts[3]);
    fill(guides_[2], lineColor_, parts[0]);
    fill(guides_[3], lineColor_, parts[2]);
}

void ScreenLayers::setLines(const Lines& lines) {
    const bool isOther = !lineColor_ || lines.line != lines_.line || lines.edge != lines_.edge;
    lines_ = lines;
    if (isOther) {
        lineColor_ = layers_.makeColor(lines.line);
        edgeColor_ = layers_.makeColor(lines.edge);
    }
}

void ScreenLayers::setPicture(const capture::ScreenPicture* picture) {
    if (!picture) {
        layers_.remove(picture_);
        return;
    }
    // Only what is on this screen fits. It can have changed its size a moment ago.
    layers_.draw(picture_, picture->texture.Get(),
                 {0, 0, std::min(screen_.width(), picture->screen.width()), std::min(screen_.height(), picture->screen.height())});
    layers_.put(picture_, {});
}

void ScreenLayers::drawWhole(Layer& layer, const Image& picture) {
    const int width = static_cast<int>(picture.width());
    const int height = static_cast<int>(picture.height());
    if (layer.width != width || layer.height != height) {
        layers_.makeRoom(layer, width, height, false);
    }
    layers_.draw(layer, picture, {0, 0, width, height});
}

void ScreenLayers::place(Layer& layer, std::optional<Point> corner) {
    if (corner && !Rect{corner->x, corner->y, corner->x + layer.width, corner->y + layer.height}.intersected(screen_).empty()) {
        layers_.put(layer, {corner->x - screen_.left, corner->y - screen_.top});
    } else {
        layers_.remove(layer);
    }
}

void ScreenLayers::drawFreeform(const Image& part, Point corner) {
    if (!freeform_.shown) {
        // The line before is gone, and around the new one there is nothing.
        drawWhole(freeform_, Image(static_cast<std::uint32_t>(screen_.width()), static_cast<std::uint32_t>(screen_.height())));
        layers_.put(freeform_, {});
    }
    const Rect place{corner.x, corner.y, corner.x + static_cast<int>(part.width()), corner.y + static_cast<int>(part.height())};
    layers_.draw(freeform_, part, place.moved(-screen_.left, -screen_.top));
}

void ScreenLayers::clear() {
    for (Layer* const layer : {&picture_, &freeform_, &panel_, &note_, &toolbar_}) {
        layers_.remove(*layer);
    }
    for (Layer& layer : dimmed_) {
        layers_.remove(layer);
    }
    guide(std::nullopt);
    outline(std::nullopt);
}

}  // namespace snip::view

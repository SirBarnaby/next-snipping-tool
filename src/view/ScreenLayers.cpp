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
    const auto addAll = [this](auto& layers, const auto&... group) {
        for (Layer& layer : layers) {
            layers_.add(layer, group...);
        }
    };
    layers_.add(picture_);
    layers_.add(dimming_);
    addAll(dimmed_, dimming_);
    addAll(guides_);
    layers_.add(areaEdge_);
    addAll(outline_, areaEdge_);
    addAll(windowsEdge_, areaEdge_);
    layers_.add(freeform_, areaEdge_);
    layers_.add(panel_);
    layers_.add(note_);
    layers_.add(light_);
    layers_.add(flash_, light_);
    layers_.add(lightEdge_);
    addAll(flashEdge_, lightEdge_);
    layers_.add(bar_);
    layers_.add(toolbar_, bar_);
    dimColor_ = layers_.makeColor(look::Dim);
    flashColor_ = layers_.makeColor(look::rgb(0xFFFFFF));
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

void ScreenLayers::dim(const std::optional<Rect>& area, bool isOutlined, bool isWindow) {
    const auto parts = around(screen_, area.value_or(Rect{}));
    for (std::size_t i = 0; i < parts.size(); ++i) {
        fill(dimmed_[i], dimColor_, parts[i]);
    }
    auto outlined = isOutlined ? area : std::nullopt;
    const bool isLikeWindows = lines_.likeWindows > 0;
    outline(isLikeWindows ? std::nullopt : outlined);
    if (outlined && isWindow) {
        --outlined->right;
        --outlined->bottom;
    }
    placeWindowsEdge(isLikeWindows ? outlined : std::nullopt);
}

// Each part as it is drawn at the upper left, or mirrored. A side is one pixel long and gets stretched.
void ScreenLayers::drawWindowsEdge(int percent) {
    edge_ = look::windowsEdge(percent);
    const int side = edge_.side();
    const auto parts = look::windowsEdgeAround({0, 0, 4 * side, 4 * side}, edge_);
    for (std::size_t i = 0; i < parts.size(); ++i) {
        const int width = std::min(parts[i].place.width(), side);
        const int height = std::min(parts[i].place.height(), side);
        const bool isCorner = i < 4;
        const bool isUpright = i >= 6;
        Image picture(static_cast<std::uint32_t>(isCorner || isUpright ? width : 1), static_cast<std::uint32_t>(isCorner || !isUpright ? height : 1));
        auto* const pixels = reinterpret_cast<std::uint32_t*>(picture.pixels().data());
        for (int y = 0; y < static_cast<int>(picture.height()); ++y) {
            for (int x = 0; x < static_cast<int>(picture.width()); ++x) {
                const int column = !isCorner && !isUpright ? side - 1 : parts[i].isRight ? side - 1 - x : x;
                const int row = isUpright ? side - 1 : parts[i].isBottom ? side - 1 - y : y;
                const std::uint32_t white = edge_.at(row, column);
                pixels[y * static_cast<int>(picture.width()) + x] = white * 0x01010101U;  // multiplied by itself, as Windows wants it
            }
        }
        layers_.setSmooth(windowsEdge_[i], false);
        drawWhole(windowsEdge_[i], picture);
    }
}

void ScreenLayers::placeWindowsEdge(const std::optional<Rect>& area) {
    const auto parts = look::windowsEdgeAround(area.value_or(Rect{}), edge_);
    for (std::size_t i = 0; i < parts.size(); ++i) {
        Layer& layer = windowsEdge_[i];
        const auto& [place, shown, isRight, isBottom] = parts[i];
        if (!area || shown.empty()) {
            layers_.remove(layer);
            continue;
        }
        // In the units of its picture, of which a side has only one along itself.
        const Rect part{(shown.left - place.left) * layer.width / place.width(), (shown.top - place.top) * layer.height / place.height(),
                        layer.width - (place.right - shown.right) * layer.width / place.width(),
                        layer.height - (place.bottom - shown.bottom) * layer.height / place.height()};
        layers_.crop(layer, shown == place ? std::nullopt : std::optional(part));
        layers_.put(layer, {place.left - screen_.left, place.top - screen_.top}, place);
    }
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
    const bool isOtherEdge = lines.likeWindows != lines_.likeWindows && lines.likeWindows > 0;
    lines_ = lines;
    if (isOtherEdge) {
        drawWindowsEdge(lines.likeWindows);
    }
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

void ScreenLayers::moveToolbar(const motion::Path& way, const motion::Path& opacity) {
    layers_.slide(bar_, way.times(toolbar_.place.bottom));
    layers_.fade(bar_, opacity);
}

void ScreenLayers::flash(const Rect& area, int width) {
    fill(flash_, flashColor_, area);
    const auto edge = around(area, {area.left + width, area.top + width, area.right - width, area.bottom - width});
    for (std::size_t i = 0; i < edge.size(); ++i) {
        fill(flashEdge_[i], flashColor_, edge[i]);
    }
    layers_.fade(light_, motion::view::Flash);
    layers_.fade(lightEdge_, motion::view::FlashEdge);
}

void ScreenLayers::clearStill() {
    for (Layer* const layer : {&picture_, &panel_, &note_}) {
        layers_.remove(*layer);
    }
    guide(std::nullopt);
}

void ScreenLayers::clear() {
    clearStill();
    for (Layer* const layer : {&freeform_, &toolbar_, &flash_}) {
        layers_.remove(*layer);
    }
    std::ranges::for_each(dimmed_, [this](Layer& layer) { layers_.remove(layer); });
    std::ranges::for_each(flashEdge_, [this](Layer& layer) { layers_.remove(layer); });
    outline(std::nullopt);
    placeWindowsEdge(std::nullopt);
}

}  // namespace snip::view

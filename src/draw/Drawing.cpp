#include "draw/Drawing.h"

#include <algorithm>
#include <iterator>
#include <utility>

namespace snip::draw {

void Drawing::add(std::span<const StrokeNumber> strokes) {
    Sheet next = now();
    next.strokes.insert(next.strokes.end(), strokes.begin(), strokes.end());
    change(std::move(next));
}

void Drawing::erase(std::span<const StrokeNumber> strokes) {
    Sheet next = now();
    std::erase_if(next.strokes, [&](StrokeNumber stroke) { return std::ranges::find(strokes, stroke) != strokes.end(); });
    change(std::move(next));
}

void Drawing::eraseAll() {
    change({.strokes = {}, .crop = now().crop});
}

void Drawing::cropTo(const Rect& area) {
    const Rect inside = area.intersected(picture_);
    if (!inside.empty()) {
        change({.strokes = now().strokes, .crop = inside});
    }
}

void Drawing::undo() noexcept {
    current_ -= canUndo() ? 1 : 0;
}

void Drawing::redo() noexcept {
    current_ += canRedo() ? 1 : 0;
}

void Drawing::change(Sheet sheet) {
    if (sheet != now()) {
        steps_.resize(current_ + 1);
        steps_.push_back(std::move(sheet));
        ++current_;
    }
}

}  // namespace snip::draw

#include "draw/Drawing.h"

#include <algorithm>
#include <iterator>
#include <utility>

namespace snip::draw {

Drawing::Drawing(Extent picture, bool isChanged) : picture_(picture), steps_(1) {
    steps_[0].framing.crop = {.right = picture.width, .bottom = picture.height};
    if (!isChanged) {
        saved_ = steps_[0];
    }
}

void Drawing::change(const std::function<void(Sheet&)>& edit, const std::optional<Series>& series) {
    if (series && series == series_) {
        steps_.pop_back();  // the last one goes on, and nothing can be redone after it
        --current_;
    }
    series_.reset();
    Sheet next = now();
    edit(next);
    if (next == now()) {
        return;
    }
    steps_.resize(current_ + 1);
    steps_.push_back(std::move(next));
    ++current_;
    series_ = series;
}

void Drawing::put(const marks::Marks& marks, const std::optional<Series>& series) {
    change([&](Sheet& sheet) { draw::put(sheet, marks); }, series);
}

void Drawing::remove(std::span<const MarkId> ids, const std::optional<Series>& series) {
    change([&](Sheet& sheet) { draw::remove(sheet, ids); }, series);
}

void Drawing::eraseAll() {
    marks::Marks gone;
    std::ranges::remove_copy_if(now().marks, std::back_inserter(gone), marks::isBlur);
    remove(marks::idsOf(gone));
}

void Drawing::cropTo(const Rect& area) {
    const Rect inside = area.intersected(recorder::asRect({.right = picture().width, .bottom = picture().height}));
    if (!inside.empty()) {
        change([&](Sheet& sheet) { sheet.framing.cropTo(recorder::asArea(inside)); });
    }
}

void Drawing::rotate() {
    change([size = picture()](Sheet& sheet) { turn(sheet, size); });
}

void Drawing::undo() noexcept {
    current_ -= canUndo() ? 1 : 0;
    settle();
}

void Drawing::redo() noexcept {
    current_ += canRedo() ? 1 : 0;
    settle();
}

}  // namespace snip::draw

#include "draw/Drawing.h"

#include <algorithm>
#include <iterator>
#include <utility>

namespace snip::draw {

std::vector<StrokeNumber> strokesOf(const Sheet& sheet) {
    std::vector<StrokeNumber> strokes;
    for (const Mark& mark : sheet.marks) {
        if (const auto* const stroke = std::get_if<StrokeNumber>(&mark)) {
            strokes.push_back(*stroke);
        }
    }
    return strokes;
}

std::vector<Rect> blurredPlaces(const Sheet& sheet) {
    std::vector<Rect> places;
    for (const Mark& mark : sheet.marks) {
        if (const auto* const blur = std::get_if<Blur>(&mark)) {
            places.push_back(blur->area);
        }
    }
    return places;
}

std::vector<bool> groundOf(const Sheet& sheet, const std::function<Rect(const Mark& mark)>& boundsOf) {
    std::vector<bool> isGround(sheet.marks.size());
    std::vector<Rect> later;
    for (std::size_t i = sheet.marks.size(); i-- > 0;) {
        if (const auto* const blur = std::get_if<Blur>(&sheet.marks[i])) {
            isGround[i] = true;
            later.push_back(blur->area);
        } else if (!later.empty()) {
            const Rect bounds = boundsOf(sheet.marks[i]);
            isGround[i] = std::ranges::any_of(later, [&](const Rect& area) { return !area.intersected(bounds).empty(); });
        }
    }
    return isGround;
}

void Drawing::add(std::span<const StrokeNumber> strokes) {
    Sheet next = now();
    next.marks.insert(next.marks.end(), strokes.begin(), strokes.end());
    change(std::move(next));
}

void Drawing::erase(std::span<const StrokeNumber> strokes) {
    Sheet next = now();
    std::erase_if(next.marks, [&](const Mark& mark) {
        const auto* const stroke = std::get_if<StrokeNumber>(&mark);
        return stroke && std::ranges::find(strokes, *stroke) != strokes.end();
    });
    change(std::move(next));
}

void Drawing::eraseAll() {
    Sheet next = now();
    std::erase_if(next.marks, [](const Mark& mark) { return !std::holds_alternative<Blur>(mark); });
    change(std::move(next));
}

void Drawing::cropTo(const Rect& area) {
    const Rect inside = area.intersected(picture_);
    if (!inside.empty()) {
        Sheet next = now();
        next.crop = inside;
        change(std::move(next));
    }
}

void Drawing::blur(const Rect& area, std::uint64_t chance) {
    const Rect inside = area.intersected(picture_);
    if (!inside.empty()) {
        Sheet next = now();
        next.marks.emplace_back(Blur{.area = inside, .chance = chance});
        change(std::move(next));
    }
}

void Drawing::write(Words words) {
    if (!words.text.empty()) {
        Sheet next = now();
        next.marks.emplace_back(std::move(words));
        change(std::move(next));
    }
}

void Drawing::remove(std::size_t which) {
    Sheet next = now();
    next.marks.erase(next.marks.begin() + static_cast<std::ptrdiff_t>(which));
    change(std::move(next));
}

void Drawing::rewrite(std::size_t which, Words words) {
    if (now().marks[which] == Mark(words)) {
        return;
    }
    Sheet next = now();
    next.marks.erase(next.marks.begin() + static_cast<std::ptrdiff_t>(which));
    if (!words.text.empty()) {
        next.marks.emplace_back(std::move(words));
    }
    change(std::move(next));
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

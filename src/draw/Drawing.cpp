#include "draw/Drawing.h"

#include <algorithm>
#include <iterator>
#include <utility>

namespace snip::draw {

Sheet without(Sheet sheet, const Mark& mark) {
    const auto last = std::ranges::find(sheet.marks.rbegin(), sheet.marks.rend(), mark);
    if (last != sheet.marks.rend()) {
        sheet.marks.erase(std::next(last).base());
    }
    return sheet;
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

Layers layersOf(const Sheet& sheet, const std::function<Rect(const Mark& mark)>& boundsOf) {
    Layers layers;
    std::vector<Rect> later;
    for (std::size_t i = sheet.marks.size(); i-- > 0;) {
        const Mark& mark = sheet.marks[i];
        const auto* const blur = std::get_if<Blur>(&mark);
        const bool isHidden = !blur && !later.empty() &&
                              std::ranges::any_of(later, [bounds = boundsOf(mark)](const Rect& area) { return !area.intersected(bounds).empty(); });
        if (blur) {
            later.push_back(blur->area);
        }
        (blur || isHidden ? layers.ground : std::holds_alternative<Words>(mark) ? layers.words : layers.strokes).push_back(i);
    }
    for (auto* const each : {&layers.ground, &layers.strokes, &layers.words}) {
        std::ranges::reverse(*each);
    }
    return layers;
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

void Drawing::remove(const Mark& mark) { change(without(now(), mark)); }

void Drawing::rewrite(const Words& before, Words words) {
    if (before == words) {
        return;
    }
    Sheet next = without(now(), before);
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

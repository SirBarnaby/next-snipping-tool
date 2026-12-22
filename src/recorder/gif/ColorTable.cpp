#include "recorder/gif/ColorTable.h"

#include "recorder/gif/ColorReducer.h"
#include "recorder/gif/Hash.h"

#include <algorithm>
#include <functional>
#include <iterator>
#include <utility>

namespace snip::recorder::gif {
namespace {

// Most used first. Low places need fewer bits in the file.
void appendByUse(std::vector<Rgb>& colors, std::vector<ColorCounter::Entry> entries) {
    std::ranges::stable_sort(entries, std::ranges::greater{}, &ColorCounter::Entry::count);
    std::ranges::transform(entries, std::back_inserter(colors), &ColorCounter::Entry::color);
}

}  // namespace

ColorTable::ColorTable(std::vector<Rgb> colors) : colors_(std::move(colors)) {
    for (std::size_t i = 0; i < colors_.size(); ++i) {
        std::size_t slot = hashSlot(colors_[i], SlotCount);
        while (slots_[slot] != 0) {
            slot = (slot + 1) % SlotCount;
        }
        slots_[slot] = static_cast<std::uint16_t>(i + 1);
    }
}

ColorTable ColorTable::forColors(const ColorCounter& counter, std::size_t most) {
    const auto entries = counter.entries();
    if (entries.size() > most) {
        return ColorTable(reduceColors(entries, most));
    }
    std::vector<Rgb> colors;
    appendByUse(colors, {entries.begin(), entries.end()});
    return ColorTable(std::move(colors));
}

bool ColorTable::tryAdd(const ColorCounter& counter) {
    std::vector<ColorCounter::Entry> missing;
    for (const auto& entry : counter.entries()) {
        if (!find(entry.color)) {
            missing.push_back(entry);
        }
        if (colors_.size() + missing.size() > MostColors) {
            return false;
        }
    }
    if (!missing.empty()) {
        std::vector<Rgb> colors = colors_;
        appendByUse(colors, std::move(missing));
        *this = ColorTable(std::move(colors));
    }
    return true;
}

std::optional<std::uint8_t> ColorTable::find(Rgb color) const noexcept {
    for (std::size_t slot = hashSlot(color, SlotCount); slots_[slot] != 0;
         slot = (slot + 1) % SlotCount) {
        const auto place = static_cast<std::uint8_t>(slots_[slot] - 1);
        if (colors_[place] == color) {
            return place;
        }
    }
    return std::nullopt;
}

}  // namespace snip::recorder::gif

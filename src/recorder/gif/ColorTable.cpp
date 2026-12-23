#include "recorder/gif/ColorTable.h"

#include "recorder/gif/ColorReducer.h"
#include "recorder/gif/Hash.h"

#include <algorithm>
#include <functional>
#include <iterator>
#include <utility>

namespace snip::recorder::gif {

ColorTable::ColorTable(std::vector<Rgb> colors) : colors_(std::move(colors)) {
    for (std::size_t i = 0; i < colors_.size(); ++i) {
        slots_[slotOf(colors_[i])] = static_cast<std::uint16_t>(i + 1);
    }
}

ColorTable ColorTable::forColors(const ColorCounter& counter, std::size_t most) {
    if (counter.entries().size() > most) {
        return ColorTable(reduceColors(counter.entries(), most));
    }
    ColorTable table({});
    table.add(counter);
    return table;
}

// Most used first. Low places need fewer bits in the file.
void ColorTable::add(const ColorCounter& missing) {
    std::vector<ColorCounter::Entry> entries(missing.entries().begin(), missing.entries().end());
    std::ranges::stable_sort(entries, std::ranges::greater{}, &ColorCounter::Entry::count);
    std::vector<Rgb> colors = colors_;
    std::ranges::transform(entries, std::back_inserter(colors), &ColorCounter::Entry::color);
    *this = ColorTable(std::move(colors));
}

std::size_t ColorTable::slotOf(Rgb color) const noexcept {
    return findSlot(slots_, color, [this](std::size_t place) { return colors_[place]; });
}

std::optional<std::uint8_t> ColorTable::find(Rgb color) const noexcept {
    const std::uint16_t found = slots_[slotOf(color)];
    return found == 0 ? std::nullopt : std::optional(static_cast<std::uint8_t>(found - 1));
}

}  // namespace snip::recorder::gif

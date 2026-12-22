#include "recorder/gif/ColorCounter.h"

#include "recorder/gif/Hash.h"

#include <algorithm>

namespace snip::recorder::gif {
namespace {

constexpr std::size_t SmallestSlotCount = 1024;

}  // namespace

ColorCounter::ColorCounter() : slots_(SmallestSlotCount) {}

void ColorCounter::clear() {
    entries_.clear();
    std::ranges::fill(slots_, 0U);
    last_ = 0;
}

std::size_t ColorCounter::slotOf(Rgb color) const noexcept {
    std::size_t slot = hashSlot(color, slots_.size());
    while (slots_[slot] != 0 && entries_[slots_[slot] - 1].color != color) {
        slot = (slot + 1) % slots_.size();
    }
    return slot;
}

void ColorCounter::placeEntries() {
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        slots_[slotOf(entries_[i].color)] = static_cast<std::uint32_t>(i + 1);
    }
}

void ColorCounter::add(Rgb color, std::uint32_t count) {
    // Pixels side by side are often the same.
    if (last_ < entries_.size() && entries_[last_].color == color) {
        entries_[last_].count += count;
        return;
    }
    const std::size_t slot = slotOf(color);
    if (slots_[slot] != 0) {
        last_ = slots_[slot] - 1;
        entries_[last_].count += count;
        return;
    }
    last_ = entries_.size();
    entries_.push_back({color, count});
    slots_[slot] = static_cast<std::uint32_t>(entries_.size());
    if (entries_.size() * 2 > slots_.size()) {
        slots_.assign(slots_.size() * 4, 0U);
        placeEntries();
    }
}

}  // namespace snip::recorder::gif

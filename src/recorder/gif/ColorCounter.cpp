#include "recorder/gif/ColorCounter.h"

#include "recorder/gif/Hash.h"

#include <algorithm>
#include <limits>
#include <utility>

namespace snip::recorder::gif {
namespace {

constexpr std::size_t SmallestSlotCount = 1024;

// Hours of video have more pixels than a number can hold.
void addTo(std::uint32_t& sum, std::uint32_t count) {
    sum += std::min(count, std::numeric_limits<std::uint32_t>::max() - sum);
}

// The middle of all colors that share their upper bits.
Rgb roughly(Rgb color) {
    constexpr Rgb Dropped = 0x070707;
    constexpr Rgb Middle = 0x040404;
    return (color & ~Dropped) | Middle;
}

}  // namespace

ColorCounter::ColorCounter() : slots_(SmallestSlotCount) {}

void ColorCounter::clear() {
    entries_.clear();
    std::ranges::fill(slots_, 0U);
    last_ = 0;
}

std::size_t ColorCounter::slotOf(Rgb color) const noexcept {
    return findSlot(slots_, color, [this](std::size_t place) { return entries_[place].color; });
}

void ColorCounter::placeEntries() {
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        slots_[slotOf(entries_[i].color)] = static_cast<std::uint32_t>(i + 1);
    }
}

void ColorCounter::add(Rgb color, std::uint32_t count) {
    // Pixels side by side are often the same.
    if (last_ < entries_.size() && entries_[last_].color == color) {
        addTo(entries_[last_].count, count);
        return;
    }
    const std::size_t slot = slotOf(color);
    if (slots_[slot] != 0) {
        last_ = slots_[slot] - 1;
        addTo(entries_[last_].count, count);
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

void ColorCounter::joinRare() {
    std::vector<Entry> all = std::move(entries_);
    clear();
    const auto middle = all.begin() + static_cast<std::ptrdiff_t>(all.size() / 2);
    std::ranges::nth_element(all, middle, std::ranges::greater{}, &Entry::count);
    for (auto entry = all.begin(); entry != all.end(); ++entry) {
        add(entry < middle ? entry->color : roughly(entry->color), entry->count);
    }
}

}  // namespace snip::recorder::gif

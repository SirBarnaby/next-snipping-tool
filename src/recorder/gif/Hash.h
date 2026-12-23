#pragma once

#include "recorder/Color.h"

#include <bit>
#include <cassert>
#include <cstddef>
#include <cstdint>

namespace snip::recorder::gif {

// The slot of a color in an open table, or the free one where it belongs. A slot holds the
// color's place plus one, 0 when free. The number of slots is a power of two.
template <typename Slots, typename ColorAt>
constexpr std::size_t findSlot(const Slots& slots, Rgb color, const ColorAt& colorAt) noexcept {
    assert(slots.size() > 1 && std::has_single_bit(slots.size()));
    constexpr std::uint32_t Multiplier = 2654435761;  // Knuth's multiplicative hash
    std::size_t slot = (color * Multiplier) >> (32 - std::countr_zero(slots.size()));
    while (slots[slot] != 0 && colorAt(slots[slot] - 1U) != color) {
        slot = (slot + 1) % slots.size();
    }
    return slot;
}

}  // namespace snip::recorder::gif

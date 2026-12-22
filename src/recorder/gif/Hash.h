#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>

namespace snip::recorder::gif {

// Where a value starts looking in an open table. The number of slots is a power of two.
constexpr std::size_t hashSlot(std::uint32_t value, std::size_t slotCount) noexcept {
    constexpr std::uint32_t Multiplier = 2654435761;  // Knuth's multiplicative hash
    return (value * Multiplier) >> (32 - std::countr_zero(slotCount));
}

}  // namespace snip::recorder::gif

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

namespace snip::recorder {

// Reads 8 bytes at a time, unlike std::hash in Microsoft's library.
[[nodiscard]] inline std::uint64_t hashOf(std::span<const std::byte> bytes) noexcept {
    constexpr std::uint64_t Multiplier = 0x9E3779B97F4A7C15;
    std::uint64_t hash = bytes.size();
    while (!bytes.empty()) {
        std::uint64_t value = 0;
        const std::size_t size = std::min(bytes.size(), sizeof value);
        std::memcpy(&value, bytes.data(), size);
        hash = (hash ^ value) * Multiplier;
        hash ^= hash >> 32;
        bytes = bytes.subspan(size);
    }
    return hash;
}

}  // namespace snip::recorder

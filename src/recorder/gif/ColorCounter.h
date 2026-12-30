#pragma once

#include "recorder/Color.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace snip::recorder::gif {

// Counts how often each color occurs. Reused from frame to frame to keep its memory.
class ColorCounter {
public:
    struct Entry {
        Rgb color;
        std::uint32_t count;
    };

    ColorCounter();

    void clear();
    void add(Rgb color, std::uint32_t count = 1);
    // Makes about half as many of them, or fewer. The rare ones become one with those close to them.
    void joinRare();

    // Each color once, in the order it was first seen.
    [[nodiscard]] std::span<const Entry> entries() const noexcept { return entries_; }

private:
    [[nodiscard]] std::size_t slotOf(Rgb color) const noexcept;
    void placeEntries();

    std::vector<Entry> entries_;
    std::vector<std::uint32_t> slots_;  // place in entries_ plus one, 0 when free
    std::size_t last_ = 0;              // the entry added to most recently
};

}  // namespace snip::recorder::gif

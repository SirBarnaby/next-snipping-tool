#pragma once

#include "recorder/Area.h"
#include "recorder/Hundredths.h"
#include "recorder/gif/ColorTable.h"

#include <cstddef>
#include <cstdint>
#include <vector>

// The parts of a GIF89a file. Each function appends one part.
namespace snip::recorder::gif {

using Bytes = std::vector<std::byte>;

inline constexpr std::uint32_t LongestSide = 0xFFFF;
inline constexpr Hundredths LongestDelay{0xFFFF};

// How often a GIF plays, if not until it is closed.
inline constexpr std::uint32_t RepeatsForever = 0;
inline constexpr std::uint32_t MostRepeats = 0xFFFF;

// What comes before the first frame.
struct Start {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::size_t mostColors = ColorTable::MostColors;  // that the shared table can grow to
    std::uint32_t repeats = RepeatsForever;
};
// Always takes the same room for the same start, so that it can be written again over itself when the
// table has grown.
void putStart(Bytes& out, const Start& start, const ColorTable& shared);

// Comes before the frame it belongs to.
void putDelay(Bytes& out, Hundredths delay);

// Where the frame's pixels go, and its own table if it has one. The packed pixels come right
// after it.
void putPlace(Bytes& out, const Area& area, const ColorTable* own = nullptr);

// A frame that changes nothing and only takes time.
void putPause(Bytes& out, Hundredths delay);

void putEnd(Bytes& out);

// The bytes that a table of its own adds to a frame.
[[nodiscard]] std::size_t roomForTable(std::size_t colorCount);

}  // namespace snip::recorder::gif

#pragma once

#include "recorder/Hundredths.h"
#include "recorder/gif/Area.h"
#include "recorder/gif/ColorTable.h"

#include <cstddef>
#include <cstdint>
#include <vector>

// The parts of a GIF89a file. Each function appends one part.
namespace snip::recorder::gif {

using Bytes = std::vector<std::byte>;

inline constexpr std::uint32_t LongestSide = 0xFFFF;
inline constexpr Hundredths LongestDelay{0xFFFF};

// The size and the shared colors. Always takes the same room, so that it can be written
// again over itself when the table has grown.
void putStart(Bytes& out, std::uint32_t width, std::uint32_t height, const ColorTable& shared);
void putRepeatForever(Bytes& out);

// Comes before the frame it belongs to.
void putDelay(Bytes& out, Hundredths delay);

// Where the frame's pixels go. The packed pixels come right after it.
void putPlace(Bytes& out, const Area& area);
void putPlace(Bytes& out, const Area& area, const ColorTable& own);

// A frame that changes nothing and only takes time.
void putPause(Bytes& out, Hundredths delay);

void putEnd(Bytes& out);

// The bytes that a table of its own adds to a frame.
[[nodiscard]] std::size_t roomForTable(std::size_t colorCount);

}  // namespace snip::recorder::gif

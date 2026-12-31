#pragma once

#include "recorder/Clip.h"

#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>

namespace snip::test {

// A box filled with one color, multiplied by its alpha, and what it looks like without anything of Windows.
inline recorder::ClipMark markAt(marks::MarkId id, const Rect& place, std::uint32_t color, std::optional<std::uint32_t> highlighter = std::nullopt) {
    Image painted(static_cast<std::uint32_t>(place.width()), static_cast<std::uint32_t>(place.height()));
    for (std::size_t i = 0; i < painted.pixels().size(); i += Image::BytesPerPixel) {
        std::memcpy(&painted.pixels()[i], &color, sizeof color);
    }
    const marks::Shape box{.kind = marks::Shape::Kind::Box, .from = {place.left, place.top}, .to = {place.right, place.bottom}};
    return {.mark = {.id = id, .style = {.color = color & 0xFFFFFF, .fill = color & 0xFFFFFF}, .what = box},
            .picture = std::make_shared<const marks::MarkPicture>(Point{place.left, place.top}, painted, highlighter)};
}

}  // namespace snip::test

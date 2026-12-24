#pragma once

#include "core/Image.h"
#include "core/Rect.h"

#include <cstdint>
#include <span>

namespace snip {

// A place that nobody can read any more.
struct Blur {
    Rect area;
    std::uint64_t chance = 0;  // where its pattern comes from, so that it looks the same each time

    friend bool operator==(const Blur&, const Blur&) = default;
};

// What the blurred place shows. `area` has to lie in the picture. Nothing that lies there gets into it,
// not even a rough color, since even short words could be worked out from that. Its colors come from a
// thin ring around it and run together. `all` are the places of all blurs on the snip, as what
// lies under another one doesn't count either. A soft pattern shows that something is hidden.
[[nodiscard]] Image blurred(const Image& picture, const Blur& blur, std::span<const Rect> all);

}  // namespace snip

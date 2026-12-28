#pragma once

#include "core/Image.h"

namespace snip {

struct ShadowStyle {
    int blur = 0;         // how far each of its three passes goes
    int down = 0;         // below the thing itself
    double strength = 0;  // from 0 to 1, where it is darkest

    // The room that it needs on each side.
    [[nodiscard]] constexpr int margin() const noexcept { return 3 * blur + down; }

    friend bool operator==(const ShadowStyle&, const ShadowStyle&) = default;
};

// The soft shadow of something of this size, black and with its alpha multiplied in. The picture is larger by the
// margin on each side. It is clear where the thing lies over it, so that nothing shows through one that is faded.
// `shape` is for one that can be seen through in places. It is stretched to the size.
[[nodiscard]] Image shadowOf(int width, int height, const ShadowStyle& style, const Image* shape = nullptr);

}  // namespace snip

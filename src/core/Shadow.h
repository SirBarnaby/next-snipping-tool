#pragma once

#include "core/Image.h"

#include <algorithm>
#include <array>

namespace snip {

struct ShadowLayer {
    int blur = 0;         // how far each of its three passes goes
    int down = 0;         // below the thing itself
    double strength = 0;  // from 0 to 1, where it is darkest

    friend bool operator==(const ShadowLayer&, const ShadowLayer&) = default;
};
// Windows 10 gives its windows a wide one and a narrow one, which lie over each other.
struct ShadowStyle {
    std::array<ShadowLayer, 2> layers;

    // The room that they need on each side.
    [[nodiscard]] constexpr int margin() const noexcept {
        int most = 0;
        for (const ShadowLayer& layer : layers) {
            most = std::max(most, 3 * layer.blur + layer.down);
        }
        return most;
    }

    friend bool operator==(const ShadowStyle&, const ShadowStyle&) = default;
};

// The soft shadow of something of this size, black and with its alpha multiplied in. The picture is larger by the
// margin on each side. It is clear where the thing lies over it, so that nothing shows through one that is faded.
// `shape` is for one that can be seen through in places. It is stretched to the size.
[[nodiscard]] Image shadowOf(int width, int height, const ShadowStyle& style, const Image* shape = nullptr);

}  // namespace snip

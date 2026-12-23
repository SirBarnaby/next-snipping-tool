#pragma once

#include "win/Clock.h"

#include <algorithm>
#include <optional>

namespace snip::capture {

enum class Loss {
    // Locked, an admin prompt, another resolution. Capture goes on by itself afterwards. The
    // screen may then have another size or place, which each picture says.
    Screen,
    // The graphics chip was reset. Everything on it is gone and must be made again.
    Graphics,
};

// Whether someone who was told of one loss must hear of the next. Trying again finds the same
// loss again and again, but a reset chip never comes back by itself.
[[nodiscard]] constexpr bool isNews(std::optional<Loss> told, Loss loss) noexcept {
    return !told || (*told == Loss::Screen && loss == Loss::Graphics);
}

inline constexpr Time FirstRetry = std::chrono::milliseconds(200);
inline constexpr Time LastRetry = std::chrono::milliseconds(3200);

// How long to wait before the next try. While Windows only refuses, as during an admin prompt,
// the screen can be back at any moment. After any other failure the tries come further and
// further apart, because trying in a loop could wake a display that is off.
[[nodiscard]] constexpr Time nextRetry(Time last, bool isRefused) noexcept {
    return isRefused ? FirstRetry : std::min(last * 2, LastRetry);
}

}  // namespace snip::capture

#pragma once

#include <chrono>

namespace snip::recorder {

// GIF counts time in hundredths of a second.
using Hundredths = std::chrono::duration<int, std::centi>;

// Browsers play anything shorter as a tenth of a second.
inline constexpr Hundredths ShortestDelay{2};

}  // namespace snip::recorder

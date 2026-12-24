#pragma once

#include "core/Saving.h"

#include <cstdint>
#include <vector>

namespace snip {

// A recording that nothing needs at the moment. The pictures it was made of stay on the disk all the
// same, so that Edit is there when its GIF comes back from the recent snips.
struct KeptRecording {
    SnipNumber snip = 0;
    std::uint64_t moment = 0;  // when it was stopped
    std::uint64_t bytes = 0;   // on the disk
};

// All of them together. At 800 by 600 and 20 frames a second a minute of a page that scrolls takes about
// 170 MB, and one of somebody typing about 16, so this is more than most people record in a day.
inline constexpr std::uint64_t MostKept = std::uint64_t{1} << 30;
// With less than this on the drive, other things matter more.
inline constexpr std::uint64_t LeastFree = std::uint64_t{5} << 30;

// Which ones have to go, with so many bytes free on the drive. The newest stay the longest.
[[nodiscard]] std::vector<SnipNumber> toLetGo(std::vector<KeptRecording> all, std::uint64_t freeBytes);

}  // namespace snip

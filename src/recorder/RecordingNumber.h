#pragma once

#include <cstdint>
#include <random>

namespace snip::recorder {

// By this the app and an editor know which recording they talk about. An editor can outlive the
// app that opened it, so the number must not be one that the app gives out again after a restart.
// It has 63 bits, because the editor gets it in words and readNumber() takes 19 digits.
[[nodiscard]] inline std::uint64_t newRecordingNumber() {
    std::random_device random;
    const std::uint64_t half = random();
    return (half << 32 | random()) >> 1;
}

}  // namespace snip::recorder

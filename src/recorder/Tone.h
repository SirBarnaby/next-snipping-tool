#pragma once

#include "core/Image.h"
#include "recorder/Area.h"
#include "recorder/Color.h"
#include "recorder/ColorChoice.h"

#include <array>
#include <cstdint>

namespace snip::recorder {

// Brightness, contrast, hue and saturation, and gray for the modes that have no colors.
class Tone {
public:
    explicit Tone(const ColorChoice& choice);

    // Nothing would look different.
    [[nodiscard]] bool isNeutral() const noexcept { return isNeutral_; }
    [[nodiscard]] Rgb of(Rgb color) const noexcept;
    // Both have the same size.
    void apply(const Image& from, Image& to, const Area& area) const;

private:
    std::array<std::uint8_t, 256> levels_{};  // for brightness and contrast
    // How much of its red, green and blue each channel of a color has afterwards, out of Whole.
    static constexpr int Whole = 1 << 16;
    using Mix = std::array<std::array<int, 3>, 3>;
    [[nodiscard]] static Mix mixFor(const ColorChoice& choice);
    Mix mix_{};
    bool isMixed_ = false;
    bool isNeutral_ = true;
};

}  // namespace snip::recorder

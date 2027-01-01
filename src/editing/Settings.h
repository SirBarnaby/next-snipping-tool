#pragma once

#include "recorder/Color.h"
#include "recorder/ColorChoice.h"
#include "recorder/Hundredths.h"
#include "text/Text.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

// What there is to set in an editor, and how it is written and read.
namespace snip::editing {

using recorder::ColorModes;
using recorder::Ditherings;
using recorder::Hundredths;
using recorder::Rgb;

// Everything that is a number, or one of a few choices.
enum class Setting : std::uint8_t {
    Delay,  // of the chosen frames, in hundredths of a second
    Rate,   // frames per second
    Speed,  // in percent. As it was recorded is 100
    Repeats,  // 0 is forever
    Width,
    Height,
    Scale,
    Colors,  // see ColorMode
    MostColors,
    Dithering,  // see the enum of that name
    DitheringAmount,
    IgnoredChanges,
    Brightness,
    Contrast,
    Saturation,
    Hue,
    CropLeft,  // these are in pixels of the whole picture
    CropTop,
    CropWidth,
    CropHeight,
    Brush,
    KeptPicture,  // see the enum of that name
    Color,  // these are for marks, and the first one is for Fill too. As 0xRRGGBB
    Ground,  // what a box is filled with, or words stand on. NoColor for none
    Thickness,
    TextSize,
    Opacity,
    Corner,
    MarkLeft,  // of the one that is chosen, in pixels of the picture
    MarkTop,
    MarkWidth,
    MarkHeight,
    BorderWidth,  // around the picture. 0 is none
    BorderColor,
    MarkPlace,  // has no value. It makes one step of several nudges
};

inline constexpr std::int32_t NoColor = -1;

// What Freeze keeps in the chosen frames.
enum class KeptPicture : std::uint8_t {
    Before,  // the frame before them
    Shown,
};

struct Limits {
    std::int32_t least = 0;
    std::int32_t most = 0;
};

// What it is now, and changing it. An editor has only some of them.
class Settings {
public:
    Settings() = default;
    Settings(const Settings&) = delete;
    Settings& operator=(const Settings&) = delete;
    virtual ~Settings() = default;

    // Nothing if what is chosen differs in it.
    [[nodiscard]] virtual std::optional<std::int32_t> value(Setting setting) const = 0;
    [[nodiscard]] virtual Limits limits(Setting setting) const = 0;
    [[nodiscard]] virtual bool isOn(Setting setting) const = 0;
    // Anything outside the limits becomes the closest that is possible. The same setting several times
    // in a row is one step, as when a slider is dragged.
    virtual void set(Setting setting, std::int32_t value) = 0;
    virtual void nudge(Setting setting, std::int32_t by) = 0;
    // The slider was let go, so what comes next is another step.
    virtual void settle() noexcept = 0;
};

// ---- Words ----

struct SettingWords {
    Text label;  // beside it. What it belongs to stands above
    Text name;   // for Narrator and the tooltip, which have to do without that
};
[[nodiscard]] SettingWords wordsOf(Setting setting) noexcept;  // not for MarkPlace
// What stands in its box.
[[nodiscard]] std::wstring valueWords(Setting setting, std::int32_t value, wchar_t decimalPoint);
// What somebody has typed there, with or without its unit. Nothing if it is no number.
[[nodiscard]] std::optional<std::int32_t> readValue(Setting setting, std::wstring_view words) noexcept;
// What its list offers. Nothing if it has none.
[[nodiscard]] std::span<const std::int32_t> usualValues(Setting setting) noexcept;
// How far the arrow keys go from a value, up or down.
[[nodiscard]] std::int32_t stepFrom(Setting setting, std::int32_t value, bool isUp) noexcept;

// Such as #0078D7, and the way back.
[[nodiscard]] std::wstring colorWords(Rgb color);
[[nodiscard]] std::optional<Rgb> readColor(std::wstring_view words) noexcept;

// Such as 0.05, always with two places.
[[nodiscard]] std::wstring secondsWords(Hundredths time, wchar_t decimalPoint);
// What somebody has typed, with a point or a comma. Nothing if it is no time.
[[nodiscard]] std::optional<Hundredths> readSeconds(std::wstring_view words) noexcept;

}  // namespace snip::editing

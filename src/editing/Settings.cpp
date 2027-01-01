#include "editing/Settings.h"

#include "ui/PanelLayout.h"

#include <algorithm>
#include <array>
#include <initializer_list>
#include <iterator>
#include <utility>

namespace snip::editing {

using recorder::makeRgb;

namespace {

constexpr std::pair<Setting, SettingWords> Words[] = {
    {Setting::Delay, {Text::ShownFor, Text::ShownForSeconds}},
    {Setting::Rate, {Text::FrameRate, Text::FrameRate}},
    {Setting::Speed, {Text::Speed, Text::Speed}},
    {Setting::Repeats, {Text::Repeat, Text::Repeat}},
    {Setting::Width, {Text::Width, Text::Width}},
    {Setting::Height, {Text::Height, Text::Height}},
    {Setting::Scale, {Text::Scale, Text::Scale}},
    {Setting::Colors, {Text::ColorMode, Text::ColorModeName}},
    {Setting::MostColors, {Text::MostColors, Text::MostColorsName}},
    {Setting::Dithering, {Text::Dithering, Text::Dithering}},
    {Setting::DitheringAmount, {Text::Amount, Text::DitheringAmount}},
    {Setting::IgnoredChanges, {Text::IgnoreChanges, Text::IgnoreChangesName}},
    {Setting::Brightness, {Text::Brightness, Text::Brightness}},
    {Setting::Contrast, {Text::Contrast, Text::Contrast}},
    {Setting::Saturation, {Text::Saturation, Text::Saturation}},
    {Setting::Hue, {Text::Hue, Text::Hue}},
    {Setting::CropLeft, {Text::CropLeft, Text::CropLeftName}},
    {Setting::CropTop, {Text::CropTop, Text::CropTopName}},
    {Setting::CropWidth, {Text::Width, Text::Width}},
    {Setting::CropHeight, {Text::Height, Text::Height}},
    {Setting::Brush, {Text::Brush, Text::BrushSize}},
    {Setting::KeptPicture, {Text::KeepPictureOf, Text::KeepPictureOf}},
    {Setting::Color, {Text::FillColor, Text::FillColor}},
    {Setting::Ground, {Text::GroundColor, Text::GroundColorName}},
    {Setting::Thickness, {Text::Thickness, Text::Thickness}},
    {Setting::TextSize, {Text::TextSize, Text::TextSizeName}},
    {Setting::Opacity, {Text::Opacity, Text::Opacity}},
    {Setting::Corner, {Text::Corners, Text::CornersName}},
    {Setting::MarkLeft, {Text::CropLeft, Text::CropLeftName}},
    {Setting::MarkTop, {Text::CropTop, Text::CropTopName}},
    {Setting::MarkWidth, {Text::Width, Text::Width}},
    {Setting::MarkHeight, {Text::Height, Text::Height}},
    {Setting::BorderWidth, {Text::PinBorder, Text::BorderWidth}},
    {Setting::BorderColor, {Text::FillColor, Text::PinBorderColor}},
};

std::wstring choiceWords(std::initializer_list<Text> choices, std::int32_t value) {
    return std::wstring(text(*std::next(choices.begin(), value)));
}

}  // namespace

SettingWords wordsOf(Setting setting) noexcept { return std::ranges::find(Words, setting, &std::pair<Setting, SettingWords>::first)->second; }

std::wstring valueWords(Setting setting, std::int32_t value, wchar_t decimalPoint) {
    const std::wstring number = std::to_wstring(value);
    switch (setting) {
        case Setting::Delay: return text(Text::FrameSeconds, {secondsWords(Hundredths{value}, decimalPoint)});
        case Setting::Rate: return text(Text::RateValue, {number});
        case Setting::Speed:
        case Setting::Scale:
        case Setting::Opacity:
        case Setting::DitheringAmount: return text(Text::PercentValue, {number});
        case Setting::Repeats:
            return value == 0 ? std::wstring(text(Text::Forever)) : value == 1 ? std::wstring(text(Text::Once)) : text(Text::TimesValue, {number});
        case Setting::Colors:
            return choiceWords({Text::QuantizeEach, Text::QuantizeAll, Text::FixedColors, Text::Grayscale, Text::Monochrome}, value);
        case Setting::Dithering: return choiceWords({Text::DitheringNone, Text::DitheringPattern, Text::DitheringDiffusion}, value);
        case Setting::Color:
        case Setting::BorderColor: return colorWords(static_cast<Rgb>(value));
        case Setting::Ground: return value == NoColor ? std::wstring(text(Text::NoColor)) : colorWords(static_cast<Rgb>(value));
        case Setting::BorderWidth: return value == 0 ? std::wstring(text(Text::NoBorder)) : number;
        case Setting::KeptPicture: return choiceWords({Text::FrameBeforeThem, Text::ThisFrame}, value);
        default: return number;
    }
}

std::optional<std::int32_t> readValue(Setting setting, std::wstring_view words) noexcept {
    if (setting == Setting::Delay) {
        const std::size_t last = words.find_last_of(L"0123456789");
        const std::optional<Hundredths> time = readSeconds(words.substr(0, last == std::wstring_view::npos ? 0 : last + 1));
        return time ? std::optional(time->count()) : std::nullopt;
    }
    std::size_t place = words.find_first_not_of(L" \u00A0");
    if (place == std::wstring_view::npos) {
        return std::nullopt;
    }
    const bool isNegative = words[place] == L'-';
    place += isNegative || words[place] == L'+' ? 1 : 0;
    const std::size_t first = place;
    std::int32_t number = 0;
    for (; place < words.size() && words[place] >= L'0' && words[place] <= L'9'; ++place) {
        number = std::min(number * 10 + (words[place] - L'0'), 100'000'000);
    }
    if (place == first) {
        return std::nullopt;
    }
    if (place + 1 < words.size() && (words[place] == L'.' || words[place] == L',') && words[place + 1] >= L'5' && words[place + 1] <= L'9') {
        ++number;
    }
    return isNegative ? -number : number;
}

std::span<const std::int32_t> usualValues(Setting setting) noexcept {
    static constexpr std::array<std::int32_t, 8> Delays = {2, 3, 5, 10, 20, 50, 100, 200};
    static constexpr std::array<std::int32_t, 9> Rates = {50, 33, 25, 20, 15, 12, 10, 8, 5};
    static constexpr std::array<std::int32_t, 9> Speeds = {25, 50, 75, 100, 125, 150, 200, 300, 400};
    static constexpr std::array<std::int32_t, 6> Repeats = {0, 1, 2, 3, 5, 10};
    static constexpr std::array<std::int32_t, 8> Scales = {25, 50, 75, 100, 150, 200, 300, 400};
    static constexpr std::array<std::int32_t, ColorModes> Modes = {0, 1, 2, 3, 4};
    static constexpr std::array<std::int32_t, Ditherings> Dithers = {0, 1, 2};
    static constexpr std::array<std::int32_t, 2> Kept = {0, 1};
    static constexpr std::array<std::int32_t, 10> Lines = {1, 2, 3, 4, 6, 8, 12, 16, 24, 32};
    static constexpr std::array<std::int32_t, 10> Fonts = {10, 12, 14, 18, 24, 32, 40, 48, 64, 96};
    static constexpr std::array<std::int32_t, 5> Opacities = {100, 80, 60, 40, 20};
    static constexpr std::array<std::int32_t, 6> Corners = {0, 4, 8, 12, 20, 40};
    static constexpr std::array<std::int32_t, 7> Borders = {0, 1, 2, 3, 4, 8, 16};
    switch (setting) {
        case Setting::Delay: return Delays;
        case Setting::Rate: return Rates;
        case Setting::Speed: return Speeds;
        case Setting::Repeats: return Repeats;
        case Setting::Scale: return Scales;
        case Setting::Colors: return Modes;
        case Setting::Dithering: return Dithers;
        case Setting::KeptPicture: return Kept;
        case Setting::Thickness: return Lines;
        case Setting::TextSize: return Fonts;
        case Setting::Opacity: return Opacities;
        case Setting::Corner: return Corners;
        case Setting::BorderWidth: return Borders;
        default: return {};
    }
}

std::int32_t stepFrom(Setting setting, std::int32_t value, bool isUp) noexcept {
    if (setting == Setting::Rate) {  // most rates between those can't be told apart, or need uneven times
        std::int32_t next = value;
        for (const std::int32_t rate : usualValues(setting)) {  // the highest one first
            if (isUp ? rate > value : rate < value) {
                next = rate;
                if (!isUp) {
                    break;
                }
            }
        }
        return next - value;
    }
    const std::int32_t step = setting == Setting::Speed || setting == Setting::Scale || setting == Setting::Opacity ? 5 : 1;
    return isUp ? step : -step;
}

std::wstring colorWords(Rgb color) { return ui::colorWords(look::rgb(color)); }

std::optional<Rgb> readColor(std::wstring_view words) noexcept {
    Rgb color = 0;
    std::size_t digits = 0;
    for (const wchar_t letter : words) {
        const wchar_t small = letter >= L'A' && letter <= L'F' ? static_cast<wchar_t>(letter - L'A' + L'a') : letter;
        const bool isNumber = small >= L'0' && small <= L'9';
        if (letter == L'#' || letter == L' ') {
            continue;
        }
        if (!isNumber && (small < L'a' || small > L'f')) {
            return std::nullopt;
        }
        color = color << 4 | static_cast<Rgb>(isNumber ? small - L'0' : small - L'a' + 10);
        if (++digits > 6) {
            return std::nullopt;
        }
    }
    if (digits == 3) {  // as #07D, which is short for #0077DD
        return makeRgb(static_cast<int>(color >> 8) * 17, static_cast<int>(color >> 4 & 0xF) * 17, static_cast<int>(color & 0xF) * 17);
    }
    return digits == 6 ? std::optional(color) : std::nullopt;
}

std::wstring secondsWords(Hundredths time, wchar_t decimalPoint) {
    const std::wstring rest = std::to_wstring(time.count() % 100);
    std::wstring words = std::to_wstring(time.count() / 100) + decimalPoint;
    return words + (rest.size() < 2 ? L"0" : L"") + rest;
}

std::optional<Hundredths> readSeconds(std::wstring_view words) noexcept {
    const auto isSpace = [](wchar_t letter) { return letter == L' ' || letter == L'\u00A0'; };
    while (!words.empty() && isSpace(words.front())) {
        words.remove_prefix(1);
    }
    while (!words.empty() && isSpace(words.back())) {
        words.remove_suffix(1);
    }
    constexpr int Most = 100'000'000;  // far more than a frame can have
    int hundredths = 0;
    int places = -1;  // after the point
    bool hasDigit = false;
    bool roundsUp = false;
    for (const wchar_t letter : words) {
        if ((letter == L'.' || letter == L',') && places < 0) {
            places = 0;
            continue;
        }
        if (letter < L'0' || letter > L'9') {
            return std::nullopt;
        }
        hasDigit = true;
        if (places == 2) {
            roundsUp = letter >= L'5';
        }
        if (places < 2) {
            hundredths = std::min(hundredths * 10 + (letter - L'0'), Most);
        }
        places += places >= 0 ? 1 : 0;
    }
    if (!hasDigit) {
        return std::nullopt;
    }
    for (int i = std::clamp(places, 0, 2); i < 2; ++i) {
        hundredths = std::min(hundredths, Most) * 10;
    }
    return Hundredths{hundredths + (roundsUp ? 1 : 0)};
}

}  // namespace snip::editing

#include "recorder/editor/EditorWords.h"

#include "core/FileNames.h"
#include "core/Saving.h"
#include "recorder/BarLayout.h"
#include "text/Text.h"

#include <algorithm>
#include <array>
#include <initializer_list>
#include <iterator>
#include <variant>

namespace snip::recorder::editor {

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

std::wstring framePosition(std::size_t frame, std::size_t count) {
    return text(Text::FramePosition, {std::to_wstring(frame + 1), std::to_wstring(count)});
}

std::wstring frameName(std::size_t frame, std::size_t count, Hundredths delay, wchar_t decimalPoint) {
    return text(Text::FrameName, {std::to_wstring(frame + 1), std::to_wstring(count), secondsWords(delay, decimalPoint)});
}

std::wstring chosenWords(std::size_t count, std::optional<std::uint64_t> bytes, wchar_t decimalPoint) {
    const std::wstring chosen = countedText(count, Text::ChosenOne, Text::ChosenOther);
    return bytes ? text(Text::ChosenSize, {chosen, sizeWords(*bytes, decimalPoint)}) : chosen;
}

GifWords gifWords(const Clip& clip, std::uint64_t bytes, wchar_t decimalPoint) {
    const std::wstring width = std::to_wstring(clip.view.width());
    const std::wstring height = std::to_wstring(clip.view.height());
    const std::wstring seconds = secondsWords(clip.length(), decimalPoint);
    const std::wstring size = sizeWords(bytes, decimalPoint);
    const std::wstring rate = std::to_wstring(clip.rate());
    const std::wstring frames = countedText(clip.frames.size(), Text::FramesOne, Text::FramesOther);
    // Those that don't come from the person. Black and white are two, whatever the slider says.
    const ColorChoice& choice = clip.view.colors;
    const std::uint32_t most = choice.mode == ColorMode::Monochrome ? 2 : choice.mode == ColorMode::Fixed ? ColorChoice::MostColors : choice.most;
    return {.pixels = text(Text::AreaSize, {width, height}),
            .rate = text(Text::RateValue, {rate}),
            .frames = frames,
            .length = text(Text::FrameSeconds, {seconds}),
            .colors = text(Text::ColorCount, {std::to_wstring(most)}),
            .size = size,
            .name = text(Text::FinishedGifName, {width, height, frames, seconds, size})};
}

std::wstring markName(const marks::Mark& mark, const std::wstring& kind) {
    const Rect frame = frameOf(mark);
    const auto* const words = std::get_if<marks::Words>(&mark.what);
    const auto* const step = std::get_if<marks::Step>(&mark.what);
    const std::wstring what = words ? words->text : step ? std::to_wstring(step->number) : std::wstring{};
    return text(Text::MarkName, {what.empty() ? kind : text(Text::MarkAndWords, {kind, what}), std::to_wstring(frame.left), std::to_wstring(frame.top)});
}

std::wstring recordedSizeWords(std::uint64_t bytes, std::uint64_t recorded, wchar_t decimalPoint) {
    const std::wstring before = sizeWords(recorded, decimalPoint);
    return before == sizeWords(bytes, decimalPoint) ? std::wstring{} : text(Text::SizeAsRecorded, {before});
}

// ---- Settings ----

SettingWords wordsOf(Setting setting) noexcept {
    switch (setting) {
        case Setting::Delay: return {Text::ShownFor, Text::ShownForSeconds};
        case Setting::Rate: return {Text::FrameRate, Text::FrameRate};
        case Setting::Speed: return {Text::Speed, Text::Speed};
        case Setting::Repeats: return {Text::Repeat, Text::Repeat};
        case Setting::Width:
        case Setting::CropWidth: return {Text::Width, Text::Width};
        case Setting::Height:
        case Setting::CropHeight: return {Text::Height, Text::Height};
        case Setting::Scale: return {Text::Scale, Text::Scale};
        case Setting::Colors: return {Text::ColorMode, Text::ColorModeName};
        case Setting::MostColors: return {Text::MostColors, Text::MostColorsName};
        case Setting::Dithering: return {Text::Dithering, Text::Dithering};
        case Setting::DitheringAmount: return {Text::Amount, Text::DitheringAmount};
        case Setting::IgnoredChanges: return {Text::IgnoreChanges, Text::IgnoreChangesName};
        case Setting::Brightness: return {Text::Brightness, Text::Brightness};
        case Setting::Contrast: return {Text::Contrast, Text::Contrast};
        case Setting::Saturation: return {Text::Saturation, Text::Saturation};
        case Setting::CropLeft: return {Text::CropLeft, Text::CropLeftName};
        case Setting::CropTop: return {Text::CropTop, Text::CropTopName};
        case Setting::Brush: return {Text::Brush, Text::BrushSize};
        case Setting::Color: return {Text::FillColor, Text::FillColor};
        case Setting::Ground: return {Text::GroundColor, Text::GroundColorName};
        case Setting::Thickness: return {Text::Thickness, Text::Thickness};
        case Setting::TextSize: return {Text::TextSize, Text::TextSizeName};
        case Setting::Opacity: return {Text::Opacity, Text::Opacity};
        case Setting::Corner: return {Text::Corners, Text::CornersName};
        case Setting::MarkPlace:
        case Setting::KeptPicture: break;
    }
    return {Text::KeepPictureOf, Text::KeepPictureOf};
}

namespace {

std::wstring choiceWords(std::initializer_list<Text> choices, std::int32_t value) {
    return std::wstring(text(*std::next(choices.begin(), value)));
}

}  // namespace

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
        case Setting::Color: return colorWords(static_cast<Rgb>(value));
        case Setting::Ground: return value == NoColor ? std::wstring(text(Text::NoColor)) : colorWords(static_cast<Rgb>(value));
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

std::wstring colorWords(Rgb color) {
    constexpr std::wstring_view Digits = L"0123456789ABCDEF";
    std::wstring words = L"#";
    for (int shift = 20; shift >= 0; shift -= 4) {
        words += Digits[(color >> shift) & 0xF];
    }
    return words;
}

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

ProblemWords problemWords(const EditorLife::Problem& problem, const std::wstring& place) {
    return problemWords(problem.task == SaveDesk::Task::Copy ? Text::CouldNotCopyGif : Text::ChangesNotSaved, problem.why,
                        place);
}

ProblemWords problemWords(Text what, std::optional<SaveFailure> why, const std::wstring& place) {
    const bool isKnown = why && !(place.empty() && why == SaveFailure::DriveGone);
    return {.what = std::wstring(text(what)),
            .why = isKnown ? reasonOf(*why, {.path = place, .name = {}}) : std::wstring(text(Text::TryAgain))};
}

std::wstring titleWords(const std::wstring& place) {
    return place.empty() ? std::wstring(text(Text::EditorTitle)) : folderName(place);  // the last part, for a file too
}

}  // namespace snip::recorder::editor

#include "recorder/editor/EditorWords.h"

#include "core/FileNames.h"
#include "core/Saving.h"
#include "recorder/BarLayout.h"
#include "text/Text.h"

#include <algorithm>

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

GifWords gifWords(Extent pixels, Hundredths length, std::uint64_t bytes, wchar_t decimalPoint) {
    const std::wstring width = std::to_wstring(pixels.width);
    const std::wstring height = std::to_wstring(pixels.height);
    const std::wstring seconds = secondsWords(length, decimalPoint);
    const std::wstring size = sizeWords(bytes, decimalPoint);
    return {.pixels = text(Text::AreaSize, {width, height}),
            .length = text(Text::FrameSeconds, {seconds}),
            .size = size,
            .name = text(Text::FinishedGifName, {width, height, seconds, size})};
}

SpeedWords speedWords(std::uint32_t percent, Hundredths length, std::size_t fewer, wchar_t decimalPoint) {
    const std::wstring speed = std::to_wstring(percent);
    const std::wstring seconds = secondsWords(length, decimalPoint);
    if (fewer == 0) {
        return {.shown = text(Text::SpeedOption, {speed, seconds}), .name = text(Text::SpeedOptionName, {speed, seconds})};
    }
    const std::wstring gone = countedText(fewer, Text::FramesFewerOne, Text::FramesFewerOther);
    return {.shown = text(Text::SpeedOptionFewer, {speed, seconds, gone}),
            .name = text(Text::SpeedOptionFewerName, {speed, seconds, gone})};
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

#include "recorder/editor/EditorWords.h"

#include "core/Saving.h"
#include "recorder/BarLayout.h"
#include "text/Text.h"

#include <algorithm>

namespace snip::recorder::editor {
namespace {

std::wstring_view nameIn(std::wstring_view path) {
    const std::size_t end = path.find_last_of(L'\\');
    return end == std::wstring_view::npos ? path : path.substr(end + 1);
}

}  // namespace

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
    GifWords words{.pixels = text(Text::AreaSize, {width, height}),
                   .length = text(Text::FrameSeconds, {secondsWords(length, decimalPoint)}),
                   .size = sizeWords(bytes, decimalPoint),
                   .name = {}};
    words.name = text(Text::FinishedGifName, {width, height, words.length, words.size});
    return words;
}

ProblemWords problemWords(const EditorLife::Problem& problem, const std::wstring& place) {
    const std::wstring again(text(Text::TryAgain));
    if (problem.task == SaveDesk::Task::Copy) {
        return {.what = std::wstring(text(Text::CouldNotCopyGif)), .why = again};
    }
    if (problem.why == SaveFailure::FileInUse) {
        return {.what = std::wstring(text(Text::GifInUse)), .why = {}};
    }
    ProblemWords words{.what = std::wstring(text(Text::ChangesNotSaved)), .why = again};
    if (problem.why && !(place.empty() && problem.why == SaveFailure::DriveGone)) {
        words.why = reasonOf(*problem.why, {.path = place, .name = {}});
    }
    return words;
}

std::wstring titleWords(const std::wstring& place) {
    return std::wstring(place.empty() ? text(Text::EditorTitle) : nameIn(place));
}

}  // namespace snip::recorder::editor

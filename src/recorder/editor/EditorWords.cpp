#include "recorder/editor/EditorWords.h"

#include "core/FileNames.h"
#include "core/Saving.h"
#include "recorder/BarLayout.h"
#include "text/Text.h"

#include <algorithm>
#include <iterator>
#include <variant>

namespace snip::recorder::editor {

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
    return {.pixels = text(Text::AreaSize, {width, height}),
            .rate = text(Text::RateValue, {rate}),
            .frames = frames,
            .length = text(Text::FrameSeconds, {seconds}),
            .colors = text(Text::ColorCount, {std::to_wstring(clip.view.colors.mostInTable())}),
            .size = size,
            .name = text(Text::FinishedGifName, {width, height, frames, seconds, size})};
}

std::wstring recordedSizeWords(std::uint64_t bytes, std::uint64_t recorded, wchar_t decimalPoint) {
    const std::wstring before = sizeWords(recorded, decimalPoint);
    return before == sizeWords(bytes, decimalPoint) ? std::wstring{} : text(Text::SizeAsRecorded, {before});
}

ProblemWords problemWords(const EditorLife::Problem& problem, const std::wstring& place) {
    if (!problem.video.empty()) {
        return problemWords(Text::CouldNotSaveVideo, problem.why, problem.video);
    }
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

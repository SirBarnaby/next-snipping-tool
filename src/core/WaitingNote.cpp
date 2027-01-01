#include "core/WaitingNote.h"

#include "core/Number.h"
#include "core/Split.h"

namespace snip {

namespace {

// The second kind has an ending too. It is only written if there is one, so that an earlier version of the app can
// read all others.
constexpr std::wstring_view FirstLine = L"to be saved, 2";
constexpr std::wstring_view FirstLineWithEnding = L"to be saved, 3";
constexpr std::wstring_view LastLine = L"end";

}  // namespace

std::wstring write(const WaitingNote& note) {
    std::wstring words(note.ending.empty() ? FirstLine : FirstLineWithEnding);
    // None of these can have a line break in it, since Windows allows none in a name.
    for (const std::wstring& line : {note.folder.path, note.folder.name, note.stem, std::to_wstring(note.fileTime),
                                     std::to_wstring(note.recording)}) {
        words += L"\n" + line;
    }
    if (!note.ending.empty()) {
        words += L"\n" + note.ending;
    }
    return words + L"\n" + std::wstring(LastLine);
}

std::optional<WaitingNote> readNote(std::wstring_view words) {
    constexpr std::size_t Lines = 7;
    const auto lines = split(words, L'\n');
    const bool hasEnding = lines.front() == FirstLineWithEnding;
    if (lines.size() != Lines + (hasEnding ? 1 : 0)) {
        return std::nullopt;
    }
    const auto time = readNumber(lines[4]);
    const auto recording = readNumber(lines[5]);
    // The last line shows that nothing is cut off.
    if ((!hasEnding && lines.front() != FirstLine) || lines.back() != LastLine || lines[1].empty() || lines[3].empty() || !time ||
        !recording || (hasEnding && lines[6].empty())) {
        return std::nullopt;
    }
    return WaitingNote{.folder = {.path = std::wstring(lines[1]), .name = std::wstring(lines[2])},
                       .stem = std::wstring(lines[3]),
                       .fileTime = *time,
                       .recording = *recording,
                       .ending = hasEnding ? std::wstring(lines[6]) : std::wstring{}};
}

}  // namespace snip

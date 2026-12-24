#include "core/WaitingNote.h"

#include "core/Number.h"
#include "core/Split.h"

namespace snip {

namespace {

constexpr std::wstring_view FirstLine = L"to be saved, 2";
constexpr std::wstring_view LastLine = L"end";

}  // namespace

std::wstring write(const WaitingNote& note) {
    std::wstring words(FirstLine);
    // None of these can have a line break in it, since Windows allows none in a name.
    for (const std::wstring& line : {note.folder.path, note.folder.name, note.stem, std::to_wstring(note.fileTime),
                                     std::to_wstring(note.recording)}) {
        words += L"\n" + line;
    }
    return words + L"\n" + std::wstring(LastLine);
}

std::optional<WaitingNote> readNote(std::wstring_view words) {
    constexpr std::size_t Lines = 7;
    const auto lines = split(words, L'\n');
    if (lines.size() != Lines) {
        return std::nullopt;
    }
    const auto time = readNumber(lines[4]);
    const auto recording = readNumber(lines[5]);
    // The last line shows that nothing is cut off.
    if (lines.front() != FirstLine || lines.back() != LastLine || lines[1].empty() || lines[3].empty() || !time ||
        !recording) {
        return std::nullopt;
    }
    return WaitingNote{.folder = {.path = std::wstring(lines[1]), .name = std::wstring(lines[2])},
                       .stem = std::wstring(lines[3]),
                       .fileTime = *time,
                       .recording = *recording};
}

}  // namespace snip

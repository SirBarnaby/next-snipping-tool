#include "core/WaitingNote.h"

#include <array>

namespace snip {

namespace {

constexpr std::wstring_view FirstLine = L"to be saved, 1";
constexpr std::wstring_view LastLine = L"end";

}  // namespace

std::wstring write(const WaitingNote& note) {
    std::wstring words(FirstLine);
    // None of these can have a line break in it, since Windows allows none in a name.
    for (const std::wstring& line : {note.folder.path, note.folder.name, note.stem, std::to_wstring(note.fileTime)}) {
        words += L"\n" + line;
    }
    return words + L"\n" + std::wstring(LastLine);
}

std::optional<WaitingNote> readNote(std::wstring_view words) {
    std::array<std::wstring_view, 6> lines{};
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const std::size_t end = words.find(L'\n');
        const bool isLast = i + 1 == lines.size();
        if ((end == words.npos) != isLast) {
            return std::nullopt;
        }
        lines[i] = words.substr(0, end);
        words = isLast ? std::wstring_view{} : words.substr(end + 1);
    }
    // The last line shows that nothing is cut off.
    if (lines.front() != FirstLine || lines.back() != LastLine || lines[1].empty() || lines[3].empty() ||
        lines[4].empty() || lines[4].size() > 19) {
        return std::nullopt;
    }
    std::uint64_t time = 0;
    for (const wchar_t digit : lines[4]) {
        if (digit < L'0' || digit > L'9') {
            return std::nullopt;
        }
        time = time * 10 + static_cast<std::uint64_t>(digit - L'0');
    }
    return WaitingNote{.folder = {.path = std::wstring(lines[1]), .name = std::wstring(lines[2])},
                       .stem = std::wstring(lines[3]),
                       .fileTime = time};
}

}  // namespace snip

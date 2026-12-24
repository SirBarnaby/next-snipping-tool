#include "core/RecentSnips.h"

#include "core/FileNames.h"
#include "core/Number.h"
#include "text/Text.h"

#include <array>
#include <optional>

namespace snip {

namespace {

constexpr std::wstring_view FirstLine = L"recent snips, 2";
constexpr std::wstring_view LastLine = L"end";
constexpr std::size_t LinesEach = 11;
constexpr wchar_t BetweenNames = L'|';  // no file can have it in its name

std::wstring nameOf(const std::wstring& path) { return path.substr(path.rfind(L'\\') + 1); }

// Our own copies lie in our own folder and nowhere else.
bool isName(std::wstring_view words) { return words.find_first_of(L"\\/:") == std::wstring_view::npos; }

std::wstring namesOf(const std::vector<std::wstring>& paths) {
    std::wstring names;
    for (const std::wstring& path : paths) {
        names += (names.empty() ? L"" : std::wstring(1, BetweenNames)) + nameOf(path);
    }
    return names;
}

std::vector<std::wstring> readNames(std::wstring_view words) {
    std::vector<std::wstring> names;
    while (!words.empty()) {
        const std::size_t end = words.find(BetweenNames);
        if (const auto name = words.substr(0, end); !name.empty()) {
            names.emplace_back(name);
        }
        words = end == std::wstring_view::npos ? std::wstring_view{} : words.substr(end + 1);
    }
    return names;
}

// A screen can lie to the left of the main one, or above it.
std::optional<std::int32_t> readSide(std::wstring_view words) {
    const bool isNegative = words.starts_with(L'-');
    const auto number = readNumber(isNegative ? words.substr(1) : words);
    constexpr std::uint64_t Most = 1'000'000;
    if (!number || *number > Most) {
        return std::nullopt;
    }
    return static_cast<std::int32_t>(*number) * (isNegative ? -1 : 1);
}

std::optional<RecentSnip> readOne(const std::array<std::wstring_view, LinesEach>& lines) {
    const auto recording = readNumber(lines[0]);
    const auto taken = readNumber(lines[1]);
    const auto stamp = readNumber(lines[5]);
    std::array<std::optional<std::int32_t>, 4> sides;
    for (std::size_t i = 0; i < sides.size(); ++i) {
        sides[i] = readSide(lines[6 + i]);
        if (!sides[i]) {
            return std::nullopt;
        }
    }
    if (!recording || !taken || !stamp || lines[2].empty() || !isName(lines[3]) || !isName(lines[10]) || (lines[3].empty() && lines[4].empty())) {
        return std::nullopt;
    }
    return RecentSnip{.recording = *recording,
                      .taken = *taken,
                      .stem = std::wstring(lines[2]),
                      .ownFile = std::wstring(lines[3]),
                      .versions = readNames(lines[10]),
                      .saved = {.place = std::wstring(lines[4]), .stamp = *stamp},
                      .place = {*sides[0], *sides[1], *sides[2], *sides[3]}};
}

}  // namespace

std::wstring write(const std::vector<RecentSnip>& all) {
    std::wstring words(FirstLine);
    for (const RecentSnip& snip : all) {
        // None of these can have a line break in it, since Windows allows none in a name.
        for (const std::wstring& line :
             {std::to_wstring(snip.recording), std::to_wstring(snip.taken), snip.stem, nameOf(snip.ownFile), snip.saved.place,
              std::to_wstring(snip.saved.stamp), std::to_wstring(snip.place.left), std::to_wstring(snip.place.top),
              std::to_wstring(snip.place.right), std::to_wstring(snip.place.bottom), namesOf(snip.versions)}) {
            words += L"\n" + line;
        }
    }
    return words + L"\n" + std::wstring(LastLine);
}

std::vector<RecentSnip> readRecent(std::wstring_view words) {
    std::vector<std::wstring_view> lines;
    while (true) {
        const std::size_t end = words.find(L'\n');
        lines.push_back(words.substr(0, end));
        if (end == std::wstring_view::npos) {
            break;
        }
        words.remove_prefix(end + 1);
    }
    std::vector<RecentSnip> all;
    // The last line shows that nothing is cut off.
    if (lines.front() != FirstLine || lines.back() != LastLine) {
        return all;
    }
    for (std::size_t first = 1; first + LinesEach < lines.size() && all.size() < RecentRemembered; first += LinesEach) {
        std::array<std::wstring_view, LinesEach> its;
        std::copy_n(lines.begin() + static_cast<std::ptrdiff_t>(first), LinesEach, its.begin());
        if (auto snip = readOne(its)) {
            all.push_back(std::move(*snip));
        }
    }
    return all;
}

std::wstring recentWords(bool isGif, bool isYesterday, const std::wstring& time) {
    if (isGif) {
        return text(isYesterday ? Text::RecentGifYesterday : Text::RecentGif, {time});
    }
    return isYesterday ? text(Text::RecentYesterday, {time}) : time;
}

}  // namespace snip

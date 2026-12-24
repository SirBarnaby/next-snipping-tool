#pragma once

#include <cstddef>
#include <string_view>
#include <vector>

namespace snip {

// What stands between these letters, which can be nothing. There is always at least one part.
[[nodiscard]] inline std::vector<std::wstring_view> split(std::wstring_view words, wchar_t between) {
    std::vector<std::wstring_view> parts;
    for (std::size_t end = 0; (end = words.find(between)) != std::wstring_view::npos; words.remove_prefix(end + 1)) {
        parts.push_back(words.substr(0, end));
    }
    parts.push_back(words);
    return parts;
}

}  // namespace snip

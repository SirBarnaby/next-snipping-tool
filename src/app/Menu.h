#pragma once

#include <windows.h>

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace snip::app {

struct MenuLine {
    std::wstring words;
    bool isChosen = false;
    bool startsGroup = false;  // has a line above it
};

template <typename Item>
[[nodiscard]] std::vector<MenuLine> linesOf(const std::vector<Item>& items) {
    std::vector<MenuLine> lines;
    for (const Item& item : items) {
        lines.push_back({.words = item.words, .isChosen = item.isChosen, .startsGroup = item.startsGroup});
    }
    return lines;
}

// Windows' own menu. Returns which line was chosen, once it is closed. `owner` is a real window
// of ours, which comes to the front for it.
enum class Opens { Above, Below };
[[nodiscard]] std::optional<std::size_t> showMenu(HWND owner, POINT at, const std::vector<MenuLine>& lines,
                                                  Opens opens = Opens::Above);

// Windows takes one & in a menu for the letter to press, so a folder "R&D" needs two.
[[nodiscard]] std::wstring menuWords(const std::wstring& words);

}  // namespace snip::app

#pragma once

#include "core/Image.h"
#include "win/Handle.h"
#include "win/WindowsLook.h"

#include <windows.h>

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace snip::app {

struct MenuLine {
    std::wstring words;
    bool isChosen = false;
    bool startsGroup = false;  // has a line above it
    bool isInside = false;     // in a menu that the last line without this opens
    std::shared_ptr<const Image> picture;
};

template <typename Item>
[[nodiscard]] std::vector<MenuLine> linesOf(const std::vector<Item>& items) {
    std::vector<MenuLine> lines;
    for (const Item& item : items) {
        MenuLine& line = lines.emplace_back(MenuLine{.words = item.words, .isChosen = item.isChosen, .startsGroup = item.startsGroup});
        if constexpr (requires { item.isInside; }) {
            line.isInside = item.isInside;
        }
        if constexpr (requires { item.picture; }) {
            line.picture = item.picture;
        }
    }
    return lines;
}

// Windows' own menu. Returns which line was chosen, once it is closed. `owner` is a real window of ours.
struct MenuOptions {
    bool isDark = false;
    bool opensAbove = false;  // as beside the taskbar. Without room on that side, Windows takes the other
    // Only then the menu gets the keys, and closes with a click somewhere else. Otherwise `owner` covers the
    // whole screen, and gets each key as a WM_KEYDOWN from whoever hears it. After a key Windows doesn't let
    // us come to the front, and a menu of the program that is there would close.
    bool comesForward = true;
};
[[nodiscard]] std::optional<std::size_t> showMenu(HWND owner, POINT at, const std::vector<MenuLine>& lines, const MenuOptions& options = {});

// Whether they are dark, if that is how it is for the windows they belong to. High contrast has colors of
// its own for them.
[[nodiscard]] inline bool hasDarkMenus(const WindowsLook& look, bool isDark) noexcept { return isDark && !look.highContrast; }

// The menu before it opens. The pictures have to stay for as long as it does.
struct Menu {
    std::vector<Owned<HBITMAP, DeleteObject>> pictures;
    Owned<HMENU, DestroyMenu> menu;
};
[[nodiscard]] Menu makeMenu(const std::vector<MenuLine>& lines, UINT dpi);

// Windows takes one & in a menu for the letter to press, so a folder "R&D" needs two.
[[nodiscard]] std::wstring menuWords(const std::wstring& words);

}  // namespace snip::app

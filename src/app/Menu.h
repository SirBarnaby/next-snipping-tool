#pragma once

#include "core/Image.h"
#include "win/Handle.h"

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
            line.picture = item.picture;
        }
    }
    return lines;
}

// Windows' own menu. Returns which line was chosen, once it is closed. `owner` is a real window
// of ours, which comes to the front for it.
enum class Opens { Above, Below };
[[nodiscard]] std::optional<std::size_t> showMenu(HWND owner, POINT at, const std::vector<MenuLine>& lines,
                                                  Opens opens = Opens::Above);

// The menu before it opens. The pictures have to stay for as long as it does.
struct Menu {
    std::vector<Owned<HBITMAP, DeleteObject>> pictures;
    Owned<HMENU, DestroyMenu> menu;
};
[[nodiscard]] Menu makeMenu(const std::vector<MenuLine>& lines, UINT dpi);

// Windows takes one & in a menu for the letter to press, so a folder "R&D" needs two.
[[nodiscard]] std::wstring menuWords(const std::wstring& words);

}  // namespace snip::app

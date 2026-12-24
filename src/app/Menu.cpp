#include "app/Menu.h"

#include "theme/Look.h"
#include "ui/Sample.h"

#include <shellscalingapi.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace snip::app {

namespace {

UINT dpiAt(POINT at) {
    UINT dpi = USER_DEFAULT_SCREEN_DPI;
    UINT same = dpi;
    GetDpiForMonitor(MonitorFromPoint(at, MONITOR_DEFAULTTONEAREST), MDT_EFFECTIVE_DPI, &dpi, &same);
    return dpi;
}

// All of them take the same room, so that the words stand below each other.
Owned<HBITMAP, DeleteObject> menuPicture(const Image& picture, UINT dpi, ui::Fonts& fonts) {
    const auto scaled = [dpi](int size) { return MulDiv(size, static_cast<int>(dpi), USER_DEFAULT_SCREEN_DPI); };
    const ui::Size room{scaled(look::menu::PictureWidth), scaled(look::menu::PictureHeight)};
    const double fits = std::min({1.0, static_cast<double>(room.width) / picture.width(), static_cast<double>(room.height) / picture.height()});
    const ui::Size size{std::max(1, static_cast<int>(std::lround(picture.width() * fits))),
                    std::max(1, static_cast<int>(std::lround(picture.height() * fits)))};
    const Point corner{(room.width - size.width) / 2, (room.height - size.height) / 2};
    const Rect place{corner.x, corner.y, corner.x + size.width, corner.y + size.height};
    const Image drawn = ui::drawImage(room, fonts, [&](const ui::Canvas& canvas, ID2D1RenderTarget& target) {
        canvas.clear({0, 0, 0, 0});
        canvas.picture(place, ui::toBitmap(target, multipliedByAlpha(picture)).Get());
        // Most snips are as white as the menu.
        const int line = scaled(1);
        const Rect sides[] = {{place.left, place.top, place.right, place.top + line},
                              {place.left, place.bottom - line, place.right, place.bottom},
                              {place.left, place.top + line, place.left + line, place.bottom - line},
                              {place.right - line, place.top + line, place.right, place.bottom - line}};
        for (const Rect& side : sides) {
            canvas.fill(side, look::menu::PictureEdge);
        }
    });
    BITMAPINFO format{};
    format.bmiHeader = {sizeof(BITMAPINFOHEADER), room.width, -room.height, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    void* pixels = nullptr;
    Owned<HBITMAP, DeleteObject> bitmap(CreateDIBSection(nullptr, &format, DIB_RGB_COLORS, &pixels, nullptr, 0));
    if (bitmap) {
        std::memcpy(pixels, drawn.pixels().data(), drawn.pixels().size());
    }
    return bitmap;
}

}  // namespace

std::wstring menuWords(const std::wstring& words) {
    std::wstring result;
    for (const wchar_t letter : words) {
        result += letter;
        if (letter == L'&') {
            result += letter;
        }
    }
    return result;
}

Menu makeMenu(const std::vector<MenuLine>& lines, UINT dpi) {
    Menu made{.pictures = {}, .menu = Owned<HMENU, DestroyMenu>(CreatePopupMenu())};
    std::optional<ui::Fonts> fonts;
    HMENU inside = nullptr;  // belongs to the menu that opens it
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const MenuLine& line = lines[i];
        HMENU const into = line.isInside && inside ? inside : made.menu.get();
        if (line.startsGroup) {
            AppendMenuW(into, MF_SEPARATOR, 0, nullptr);
        }
        const std::wstring words = menuWords(line.words);
        if (!line.isInside && i + 1 < lines.size() && lines[i + 1].isInside) {
            inside = CreatePopupMenu();
            AppendMenuW(into, MF_POPUP | MF_STRING, reinterpret_cast<UINT_PTR>(inside), words.c_str());
            // Nothing in there is ever checked, so the pictures take the room for that. With none kept
            // at all, Windows leaves them out too.
            MENUINFO info{.cbSize = sizeof info, .fMask = MIM_STYLE, .dwStyle = MNS_CHECKORBMP};
            SetMenuInfo(inside, &info);
            continue;
        }
        // Numbers from 1, because 0 means that nothing was chosen.
        const UINT number = static_cast<UINT>(i) + 1;
        AppendMenuW(into, MF_STRING | (line.isChosen ? MF_CHECKED : 0), number, words.c_str());
        if (line.picture && !line.picture->empty()) {
            if (!fonts) {
                fonts.emplace();
            }
            MENUITEMINFOW item{};
            item.cbSize = sizeof item;
            item.fMask = MIIM_BITMAP;
            item.hbmpItem = made.pictures.emplace_back(menuPicture(*line.picture, dpi, *fonts)).get();
            SetMenuItemInfoW(into, number, FALSE, &item);
        }
    }
    return made;
}

std::optional<std::size_t> showMenu(HWND owner, POINT at, const std::vector<MenuLine>& lines, Opens opens) {
    const Menu made = makeMenu(lines, dpiAt(at));
    // Windows closes the menu on a click elsewhere only if we are in front. The empty message
    // afterwards is part of the same old rule.
    SetForegroundWindow(owner);
    const UINT side = GetSystemMetrics(SM_MENUDROPALIGNMENT) != 0 ? TPM_RIGHTALIGN : TPM_LEFTALIGN;
    const auto chosen = static_cast<std::size_t>(TrackPopupMenuEx(
        made.menu.get(), side | (opens == Opens::Above ? TPM_BOTTOMALIGN : TPM_TOPALIGN) | TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY, at.x, at.y, owner, nullptr));
    PostMessageW(owner, WM_NULL, 0, 0);
    return chosen > 0 && chosen <= lines.size() ? std::optional(chosen - 1) : std::nullopt;
}

}  // namespace snip::app

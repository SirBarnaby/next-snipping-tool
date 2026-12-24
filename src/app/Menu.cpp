#include "app/Menu.h"

#include "theme/AccentLine.h"
#include "theme/Look.h"
#include "ui/PreviewLayout.h"
#include "ui/Sample.h"
#include "win/Bitmap.h"
#include "win/Dpi.h"

#include <cstring>

namespace snip::app {

namespace {

struct Pencil {
    ui::Painter painter;
    ui::Fonts fonts;
};

// All of them take the same room, so that the words stand below each other.
Owned<HBITMAP, DeleteObject> menuPicture(const Image& picture, UINT dpi, Pencil& pencil) {
    const ui::Size room{look::scaled(look::menu::PictureWidth, dpi), look::scaled(look::menu::PictureHeight, dpi)};
    const Rect place = ui::fit({static_cast<int>(picture.width()), static_cast<int>(picture.height())}, {0, 0, room.width, room.height});
    const Image& drawn = pencil.painter.paint(room, pencil.fonts, [&](const ui::Canvas& canvas, ID2D1RenderTarget& target) {
        canvas.clear({0, 0, 0, 0});
        canvas.picture(place, ui::toBitmap(target, multipliedByAlpha(picture)).Get());
        // Most snips are as white as the menu.
        const int line = look::scaled(1, dpi);
        const Rect inside{place.left + line, place.top + line, place.right - line, place.bottom - line};
        for (const Rect& side : look::outlineAround(inside, line).line) {
            canvas.fill(side, look::menu::PictureEdge);
        }
    });
    Bitmap bitmap(room.width, room.height);
    if (bitmap.handle) {
        std::memcpy(bitmap.pixels, drawn.pixels().data(), drawn.pixels().size());
    }
    return std::move(bitmap.handle);
}

// As long as this lives, menus are dark. Windows draws its own like that but says nowhere how. File Explorer
// uses these two functions of uxtheme.dll, which have had the same numbers since version 1903. Without them
// a menu is light, as in most programs.
class DarkMenus {
public:
    explicit DarkMenus(bool isDark) : isOn_(isDark && all().choose && all().flush) {
        if (isOn_) {
            constexpr int Dark = 2;
            all().choose(Dark);
            all().flush();
        }
    }
    ~DarkMenus() {
        if (isOn_) {
            constexpr int AsUsual = 0;  // or windows such as the one for choosing a folder would be half dark
            all().choose(AsUsual);
            all().flush();
        }
    }
    DarkMenus(const DarkMenus&) = delete;
    DarkMenus& operator=(const DarkMenus&) = delete;

private:
    struct Functions {
        int(WINAPI* choose)(int shade) = nullptr;
        void(WINAPI* flush)() = nullptr;
    };
    static const Functions& all() {
        static const Functions found = [] {
            Functions functions;
            // In earlier versions the same number is another function.
            constexpr DWORD Version1903 = 18362;
            using GetVersion = LONG(WINAPI*)(OSVERSIONINFOW*);
            OSVERSIONINFOW version{};
            version.dwOSVersionInfoSize = sizeof version;
            const auto getVersion = reinterpret_cast<GetVersion>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion"));
            HMODULE const themes = LoadLibraryExW(L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
            if (themes && getVersion && getVersion(&version) == 0 && version.dwBuildNumber >= Version1903) {
                functions.choose = reinterpret_cast<int(WINAPI*)(int)>(GetProcAddress(themes, MAKEINTRESOURCEA(135)));
                functions.flush = reinterpret_cast<void(WINAPI*)()>(GetProcAddress(themes, MAKEINTRESOURCEA(136)));
            }
            return functions;
        }();
        return found;
    }

    bool isOn_;
};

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
    std::optional<Pencil> pencil;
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
            if (!pencil) {
                pencil.emplace();
            }
            MENUITEMINFOW item{};
            item.cbSize = sizeof item;
            item.fMask = MIIM_BITMAP;
            item.hbmpItem = made.pictures.emplace_back(menuPicture(*line.picture, dpi, *pencil)).get();
            SetMenuItemInfoW(into, number, FALSE, &item);
        }
    }
    return made;
}

std::optional<std::size_t> showMenu(HWND owner, POINT at, const std::vector<MenuLine>& lines, const MenuOptions& options) {
    const Menu made = makeMenu(lines, dpiOf(MonitorFromPoint(at, MONITOR_DEFAULTTONEAREST)));
    const DarkMenus dark(options.isDark);
    if (options.comesForward) {
        // Windows closes the menu on a click elsewhere only if we are in front. The empty message
        // afterwards is part of the same old rule.
        SetForegroundWindow(owner);
    }
    const UINT side = GetSystemMetrics(SM_MENUDROPALIGNMENT) != 0 ? TPM_RIGHTALIGN : TPM_LEFTALIGN;
    const auto chosen = static_cast<std::size_t>(
        TrackPopupMenuEx(made.menu.get(), side | (options.opensBelow ? TPM_TOPALIGN : TPM_BOTTOMALIGN) | TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY,
                         at.x, at.y, owner, nullptr));
    PostMessageW(owner, WM_NULL, 0, 0);
    return chosen > 0 && chosen <= lines.size() ? std::optional(chosen - 1) : std::nullopt;
}

}  // namespace snip::app

#include "app/Menu.h"

#include <memory>
#include <type_traits>

namespace snip::app {

namespace {

struct MenuDeleter {
    using pointer = HMENU;
    void operator()(HMENU menu) const noexcept { DestroyMenu(menu); }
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

std::optional<std::size_t> showMenu(HWND owner, POINT at, const std::vector<MenuLine>& lines) {
    const std::unique_ptr<HMENU, MenuDeleter> menu(CreatePopupMenu());
    for (std::size_t i = 0; i < lines.size(); ++i) {
        if (lines[i].startsGroup) {
            AppendMenuW(menu.get(), MF_SEPARATOR, 0, nullptr);
        }
        // Numbers from 1, because 0 means that nothing was chosen.
        AppendMenuW(menu.get(), MF_STRING | (lines[i].isChosen ? MF_CHECKED : 0), i + 1, menuWords(lines[i].words).c_str());
    }
    // Windows closes the menu on a click elsewhere only if we are in front. The empty message
    // afterwards is part of the same old rule.
    SetForegroundWindow(owner);
    const UINT side = GetSystemMetrics(SM_MENUDROPALIGNMENT) != 0 ? TPM_RIGHTALIGN : TPM_LEFTALIGN;
    const auto chosen = static_cast<std::size_t>(TrackPopupMenuEx(
        menu.get(), side | TPM_BOTTOMALIGN | TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY, at.x, at.y, owner, nullptr));
    PostMessageW(owner, WM_NULL, 0, 0);
    return chosen > 0 && chosen <= lines.size() ? std::optional(chosen - 1) : std::nullopt;
}

}  // namespace snip::app

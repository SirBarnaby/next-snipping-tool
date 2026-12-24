#include "app/TrayIcon.h"

#include "app/Menu.h"
#include "ui/Sample.h"
#include "win/HiddenWindow.h"

#include <shellapi.h>
#include <windowsx.h>

#include <algorithm>
#include <utility>

namespace snip::app {

namespace {

constexpr wchar_t WindowClass[] = L"SnippingTray";
constexpr UINT IconMessage = WM_APP;
constexpr UINT IconNumber = 1;

// Sent to all windows when the taskbar was made again. All icons are gone then.
UINT taskbarMade() noexcept {
    static const UINT message = RegisterWindowMessageW(L"TaskbarCreated");
    return message;
}

using Bitmap = Owned<HBITMAP, DeleteObject>;

}  // namespace

Icon drawTrayIcon(int size, const WindowsLook& look, bool hasMark) {
    ui::Fonts fonts;
    const Image drawn = ui::drawImage({size, size}, fonts, [&](const ui::Canvas& canvas, ID2D1RenderTarget&) {
        canvas.clear({0, 0, 0, 0});
        canvas.icon({0, 0, size, size}, look::icon::Rectangle, size, look.windows.text);
        if (hasMark) {
            const int mark = std::max(4, size * 3 / 8);
            canvas.fill({size - mark, size - mark, size, size}, look.accent);
        }
    });
    const Bitmap color(CreateBitmap(size, size, 1, 32, drawn.pixels().data()));
    // The alpha says it all, but an icon must have a mask.
    const auto side = static_cast<std::size_t>(size);
    const std::vector<BYTE> nothing((side + 15) / 16 * 2 * side);
    const Bitmap mask(CreateBitmap(size, size, 1, 1, nothing.data()));
    ICONINFO info{.fIcon = TRUE, .xHotspot = 0, .yHotspot = 0, .hbmMask = mask.get(), .hbmColor = color.get()};
    Icon icon(CreateIconIndirect(&info));
    if (!icon) {
        throwLastError("CreateIconIndirect");
    }
    return icon;
}

TrayIcon::TrayIcon(std::function<std::vector<TrayItem>()> ask, std::function<void(const TrayItem&)> chosen)
    : ask_(std::move(ask)),
      chosen_(std::move(chosen)),
      // A message-only window wouldn't hear that the taskbar was made again.
      window_(makeHiddenWindow(WindowClass, windowProcOf<TrayIcon, &TrayIcon::handle>, this, Hears::Broadcasts)) {}

TrayIcon::~TrayIcon() {
    hide();
    DestroyWindow(window_);
}

void TrayIcon::show(const WindowsLook& look, bool hasMark, const std::wstring& tip) {
    const Drawn next{.size = GetSystemMetricsForDpi(SM_CXSMICON, GetDpiForSystem()),
                     .ink = look.windows.text,
                     .accent = look.accent,
                     .hasMark = hasMark};
    const bool isSameIcon = icon_ && next == drawn_;
    if (isSameIcon && isShown_ && tip == tip_) {
        return;
    }
    isDark_ = hasDarkMenus(look, look.darkWindows);
    Icon old;  // stays until Windows is told
    if (!isSameIcon) {
        old = std::exchange(icon_, drawTrayIcon(next.size, look, hasMark));
        drawn_ = next;
    }
    tip_ = tip;
    tellWindows(std::exchange(isShown_, true) ? NIM_MODIFY : NIM_ADD);
}

void TrayIcon::hide() noexcept {
    if (std::exchange(isShown_, false)) {
        tellWindows(NIM_DELETE);
    }
}

void TrayIcon::tellWindows(DWORD what) noexcept {
    NOTIFYICONDATAW data{};
    data.cbSize = sizeof data;
    data.hWnd = window_;
    data.uID = IconNumber;
    data.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP;
    data.uCallbackMessage = IconMessage;
    data.hIcon = icon_.get();
    // Longer ones are cut, which leaves the name of the app and most of the folder.
    wcsncpy_s(data.szTip, tip_.c_str(), _TRUNCATE);
    Shell_NotifyIconW(what, &data);
    if (what == NIM_ADD) {
        data.uVersion = NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION, &data);
    }
}

void TrayIcon::openMenu(POINT at) {
    const std::vector<TrayItem> items = ask_();
    if (const auto chosen = showMenu(window_, at, linesOf(items), {.isDark = isDark_, .opensAbove = true})) {
        chosen_(items[*chosen]);
    }
}

LRESULT TrayIcon::handle(UINT message, WPARAM wide, LPARAM data) {
    if (message == taskbarMade() && isShown_) {
        tellWindows(NIM_ADD);
        return 0;
    }
    if (message == IconMessage) {
        const UINT event = LOWORD(data);
        // Both buttons open the menu, since the icon has nothing else to do.
        if (event == WM_CONTEXTMENU || event == NIN_SELECT || event == NIN_KEYSELECT) {
            openMenu({GET_X_LPARAM(wide), GET_Y_LPARAM(wide)});
        }
        return 0;
    }
    return DefWindowProcW(window_, message, wide, data);
}

}  // namespace snip::app

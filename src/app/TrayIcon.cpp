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
constexpr wchar_t Glyph = 0xF407;  // the rectangle with a plus, as on the toolbar

// Sent to all windows when the taskbar was made again. All icons are gone then.
UINT taskbarMade() noexcept {
    static const UINT message = RegisterWindowMessageW(L"TaskbarCreated");
    return message;
}

struct BitmapDeleter {
    using pointer = HBITMAP;
    void operator()(HBITMAP bitmap) const noexcept { DeleteObject(bitmap); }
};
using Bitmap = std::unique_ptr<HBITMAP, BitmapDeleter>;

}  // namespace

Icon drawTrayIcon(int size, const WindowsLook& look, bool hasMark) {
    ui::Fonts fonts;
    const Image drawn = ui::drawImage({size, size}, fonts, [&](const ui::Canvas& canvas, ID2D1RenderTarget&) {
        canvas.clear({0, 0, 0, 0});
        canvas.icon({0, 0, size, size}, Glyph, size, look.windows.text);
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
      window_(makeHiddenWindow(WindowClass, onMessage, this, Hears::Broadcasts)) {}

TrayIcon::~TrayIcon() {
    hide();
    DestroyWindow(window_);
}

void TrayIcon::show(const WindowsLook& look, bool hasMark, const std::wstring& tip) {
    Icon next = drawTrayIcon(GetSystemMetricsForDpi(SM_CXSMICON, GetDpiForSystem()), look, hasMark);
    std::swap(icon_, next);  // Windows is told before the old one goes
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
    if (const auto chosen = showMenu(window_, at, linesOf(items))) {
        chosen_(items[*chosen]);
    }
}

LRESULT CALLBACK TrayIcon::onMessage(HWND window, UINT message, WPARAM wide, LPARAM data) noexcept {
    auto* const self = reinterpret_cast<TrayIcon*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (!self) {
        return DefWindowProcW(window, message, wide, data);
    }
    try {
        if (message == taskbarMade() && self->isShown_) {
            self->tellWindows(NIM_ADD);
            return 0;
        }
        if (message == IconMessage) {
            const UINT event = LOWORD(data);
            const POINT at{GET_X_LPARAM(wide), GET_Y_LPARAM(wide)};
            // Both buttons open the menu, since the icon has nothing else to do.
            if (event == WM_CONTEXTMENU || event == NIN_SELECT || event == NIN_KEYSELECT) {
                self->openMenu(at);
            }
            return 0;
        }
    } catch (...) {
        return 0;  // the menu didn't open, and nothing may leave a window procedure
    }
    return DefWindowProcW(window, message, wide, data);
}

}  // namespace snip::app

#include "app/TrayIcon.h"

#include "ui/Canvas.h"
#include "win/Com.h"
#include "win/Handle.h"

#include <shellapi.h>
#include <wincodec.h>
#include <windowsx.h>

#include <algorithm>
#include <cstdint>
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

struct MenuDeleter {
    using pointer = HMENU;
    void operator()(HMENU menu) const noexcept { DestroyMenu(menu); }
};

}  // namespace

Icon drawTrayIcon(int size, const WindowsLook& look, bool hasMark) {
    ComPtr<IWICImagingFactory> pictures;
    require(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&pictures)), "WIC");
    const auto side = static_cast<UINT>(size);
    ComPtr<IWICBitmap> drawn;
    require(pictures->CreateBitmap(side, side, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &drawn), "a bitmap");
    ComPtr<ID2D1Factory> factory;
    require(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf()), "D2D1CreateFactory");
    ComPtr<ID2D1RenderTarget> target;
    require(factory->CreateWicBitmapRenderTarget(drawn.Get(), D2D1::RenderTargetProperties(), &target), "a target");
    // Smooth in shades of gray, because what is behind the icon isn't known.
    target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    ui::Fonts fonts;
    target->BeginDraw();
    {
        const ui::Canvas canvas(*target.Get(), fonts);
        canvas.clear({0, 0, 0, 0});
        canvas.icon({0, 0, size, size}, Glyph, size, look.windows.text);
        if (hasMark) {
            const int mark = std::max(4, size * 3 / 8);
            canvas.fill({size - mark, size - mark, size, size}, look.accent);
        }
    }
    require(target->EndDraw(), "drawing the icon");

    std::vector<std::uint32_t> pixels(std::size_t{side} * side);
    require(drawn->CopyPixels(nullptr, side * 4, static_cast<UINT>(pixels.size() * 4),
                              reinterpret_cast<BYTE*>(pixels.data())),
            "reading the icon");
    const Bitmap color(CreateBitmap(size, size, 1, 32, pixels.data()));
    // The alpha says it all, but an icon must have a mask.
    const std::vector<BYTE> nothing(((side + 15) / 16 * 2) * std::size_t{side});
    const Bitmap mask(CreateBitmap(size, size, 1, 1, nothing.data()));
    ICONINFO info{.fIcon = TRUE, .xHotspot = 0, .yHotspot = 0, .hbmMask = mask.get(), .hbmColor = color.get()};
    Icon icon(CreateIconIndirect(&info));
    if (!icon) {
        throwLastError("CreateIconIndirect");
    }
    return icon;
}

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

TrayIcon::TrayIcon(std::function<std::vector<TrayItem>()> ask, std::function<void(const TrayItem&)> chosen)
    : ask_(std::move(ask)), chosen_(std::move(chosen)) {
    WNDCLASSW description{};
    description.lpfnWndProc = onMessage;
    description.hInstance = GetModuleHandleW(nullptr);
    description.lpszClassName = WindowClass;
    if (!RegisterClassW(&description) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        throwLastError("RegisterClass");
    }
    // Never shown, but a real window: message-only ones don't hear that the taskbar was made
    // again, and can't come to the front for the menu.
    window_ = CreateWindowExW(WS_EX_TOOLWINDOW, WindowClass, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
                              description.hInstance, nullptr);
    if (!window_) {
        throwLastError("a window for the icon");
    }
    SetWindowLongPtrW(window_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
}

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
    const std::unique_ptr<HMENU, MenuDeleter> menu(CreatePopupMenu());
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (items[i].startsGroup) {
            AppendMenuW(menu.get(), MF_SEPARATOR, 0, nullptr);
        }
        // Numbers from 1, because 0 means that nothing was chosen.
        AppendMenuW(menu.get(), MF_STRING | (items[i].isChosen ? MF_CHECKED : 0), i + 1,
                    menuWords(items[i].words).c_str());
    }
    // Windows closes the menu on a click elsewhere only if we are in front. The empty message
    // afterwards is part of the same old rule.
    SetForegroundWindow(window_);
    const UINT side = GetSystemMetrics(SM_MENUDROPALIGNMENT) != 0 ? TPM_RIGHTALIGN : TPM_LEFTALIGN;
    const auto chosen = static_cast<std::size_t>(TrackPopupMenuEx(
        menu.get(), side | TPM_BOTTOMALIGN | TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY, at.x, at.y, window_, nullptr));
    PostMessageW(window_, WM_NULL, 0, 0);
    if (chosen > 0 && chosen <= items.size()) {
        chosen_(items[chosen - 1]);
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

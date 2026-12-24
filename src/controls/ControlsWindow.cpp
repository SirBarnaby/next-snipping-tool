#include "controls/ControlsWindow.h"

#include "controls/WindowClass.h"
#include "win/EvenIfItFails.h"
#include "win/Handle.h"

#include <dwmapi.h>
#include <windows.ui.xaml.hosting.desktopwindowxamlsource.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <thread>

namespace snip::controls {

namespace {

// Windows shows a busy pointer for a program that has just been started, until one of its threads waits for a
// message in this way. Otherwise that goes on for seconds. It needs a thread of its own: others may handle
// the messages of the window's thread too, such as a menu, and take the one that it would wait for.
void endBusyPointer() {
    std::thread([] {
        MSG message;
        PeekMessageW(&message, nullptr, 0, 0, PM_NOREMOVE);  // Windows only keeps messages for it after this
        if (PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0)) {
            GetMessageW(&message, nullptr, 0, 0);
        }
    }).join();
}

int scaledFor(HWND window, int size) {
    return look::scaled(size, GetDpiForWindow(window));
}

}  // namespace

Controls::Controls() {
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    manager_ = xaml::Hosting::WindowsXamlManager::InitializeForCurrentThread();
    // In high contrast Windows would put a box in the color of the window behind all words, also behind those
    // on something highlighted. Our colors are all Windows' own, which go together without it.
    if (const auto program = xaml::Application::Current()) {
        program.HighContrastAdjustment(xaml::ApplicationHighContrastAdjustment::None);
    }
}

Controls::~Controls() {
    evenIfItFails([this] { manager_.Close(); });
    // What is still on its way inside the controls gets done, or it would be done too late.
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
        DispatchMessageW(&message);
    }
}

void Controls::endProcess(int code) noexcept {
    std::fflush(nullptr);
    TerminateProcess(GetCurrentProcess(), static_cast<UINT>(code));
    std::abort();  // never gets here
}

ControlsWindow::ControlsWindow(const Options& options)
    : options_(options) {
    static const ATOM windowClass = [] {
        WNDCLASSW description{};
        description.lpfnWndProc = onMessage;
        description.hInstance = GetModuleHandleW(nullptr);
        description.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        description.hIcon = LoadIconW(description.hInstance, MAKEINTRESOURCEW(1));  // the program's own, if it has one
        description.lpszClassName = WindowClass;
        return RegisterClassW(&description);
    }();
    if (!windowClass || !CreateWindowExW(options.unseen ? WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE : 0, WindowClass,
                                         options.title.c_str(), WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                                         CW_USEDEFAULT, CW_USEDEFAULT, nullptr, nullptr, GetModuleHandleW(nullptr),
                                         this)) {
        throwLastError("a window for controls");
    }
    const BOOL yes = TRUE;
    if (options.unseen) {
        winrt::check_hresult(DwmSetWindowAttribute(window_, DWMWA_CLOAK, &yes, sizeof yes));
    }
    placeOnScreen();

    source_ = xaml::Hosting::DesktopWindowXamlSource();
    const auto native = source_.as<IDesktopWindowXamlSourceNative>();
    winrt::check_hresult(native->AttachToWindow(window_));
    winrt::check_hresult(native->get_WindowHandle(&island_));
    // Before there is anything in it. If it is only shown later, Windows draws the controls once
    // and never again, without their words and icons (measured on build 19045).
    fitContent();
    // Nothing comes before or after the controls in this window, so Tab goes round.
    source_.TakeFocusRequested([](const auto& source, const auto& arguments) {
        source.NavigateFocus(arguments.Request());
    });

    // Written as markup, because only then does the background follow light and dark.
    root_ = xaml::Markup::XamlReader::Load(
                LR"(<Grid xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
                          Background="{ThemeResource ApplicationPageBackgroundThemeBrush}"/>)")
                .as<xaml::Controls::Grid>();
    // Windows puts a scrolling area around all controls, which takes the focus after every click that
    // none of them wants. Its keys come from here then. It would use some for itself, so this is before.
    root_.PreviewKeyDown([this](const auto& root, const xaml::Input::KeyRoutedEventArgs& key) {
        if (keyPressed_ && key.OriginalSource() == root) {
            keyPressed_(key);
        }
    });
    applyLook();
    source_.Content(root_);
    fitContent();
}

ControlsWindow::~ControlsWindow() {
    // Whoever has made this window may be half gone by now, and closing the controls lets messages in.
    if (window_) {
        SetWindowLongPtrW(window_, GWLP_USERDATA, 0);
    }
    evenIfItFails([this] { source_.Close(); });
    if (window_) {
        DestroyWindow(window_);
    }
}

void ControlsWindow::setContent(const xaml::UIElement& content) {
    root_.Children().Clear();
    root_.Children().Append(content);
}

void ControlsWindow::setTitle(const std::wstring& title) const {
    SetWindowTextW(window_, title.c_str());
}

void ControlsWindow::setTip(const xaml::DependencyObject& control, const std::wstring& words) const {
    if (!options_.unseen) {
        xaml::Controls::ToolTipService::SetToolTip(control, winrt::box_value(words));
    }
}

void ControlsWindow::show() const {
    fitContent();
    ShowWindow(window_, options_.unseen ? SW_SHOWNOACTIVATE : SW_SHOW);
    endBusyPointer();
}

bool ControlsWindow::bringForward() const {
    if (!IsWindow(window_)) {
        return false;
    }
    if (!options_.unseen) {
        if (IsIconic(window_)) {
            ShowWindow(window_, SW_RESTORE);
        }
        SetForegroundWindow(window_);
    }
    return true;
}

void ControlsWindow::close() const {
    DestroyWindow(window_);
}

void ControlsWindow::run() {
    while (step(INFINITE)) {
    }
}

bool ControlsWindow::step(DWORD longestWaitMs) {
    const HANDLE events[] = {look_.changed(), event_};
    const DWORD got = window_ ? MsgWaitForMultipleObjectsEx(event_ ? 2 : 1, events, longestWaitMs, QS_ALLINPUT,
                                                            MWMO_INPUTAVAILABLE)
                              : WAIT_FAILED;
    if (got == WAIT_OBJECT_0) {
        lookAgain();
    } else if (event_ && got == WAIT_OBJECT_0 + 1) {
        eventHappened_();
    }
    MSG message;
    while (window_ && PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
        dispatch(message);
    }
    return window_ != nullptr;
}

void ControlsWindow::dispatch(MSG& message) const {
    // The controls would keep these from the window.
    if (message.message == WM_SYSKEYDOWN && (message.wParam == VK_F4 || message.wParam == VK_SPACE)) {
        PostMessageW(window_, WM_SYSCOMMAND, message.wParam == VK_F4 ? SC_CLOSE : SC_KEYMENU,
                     message.wParam == VK_F4 ? 0 : VK_SPACE);
        return;
    }
    BOOL handled = FALSE;
    winrt::check_hresult(source_.as<IDesktopWindowXamlSourceNative2>()->PreTranslateMessage(&message, &handled));
    if (!handled) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
}

LRESULT CALLBACK ControlsWindow::onMessage(HWND window, UINT message, WPARAM wide, LPARAM data) noexcept {
    if (message == WM_NCCREATE) {
        auto* const self = static_cast<ControlsWindow*>(reinterpret_cast<const CREATESTRUCTW*>(data)->lpCreateParams);
        self->window_ = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    auto* const self = reinterpret_cast<ControlsWindow*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    try {
        return self ? self->handle(message, wide, data) : DefWindowProcW(window, message, wide, data);
    } catch (...) {
        // Nothing may leave a window procedure. The window stays as it was.
        return DefWindowProcW(window, message, wide, data);
    }
}

LRESULT ControlsWindow::handle(UINT message, WPARAM wide, LPARAM data) {
    HWND window = window_;
    switch (message) {
        case WM_SIZE:
            closeOpenMenus();
            fitContent();
            return 0;
        case WM_MOVE:
            closeOpenMenus();
            break;
        case WM_SETFOCUS:
            SetFocus(island_);
            return 0;
        case WM_GETMINMAXINFO: {
            auto& limits = *reinterpret_cast<MINMAXINFO*>(data);
            limits.ptMinTrackSize = {scaledFor(window, options_.least.width), scaledFor(window, options_.least.height)};
            if (options_.unseen) {
                limits.ptMaxTrackSize = {SHRT_MAX, SHRT_MAX};
            }
            return 0;
        }
        case WM_DPICHANGED: {
            const RECT& place = *reinterpret_cast<const RECT*>(data);
            SetWindowPos(window, nullptr, place.left, place.top, place.right - place.left, place.bottom - place.top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            if (lookChanged_) {
                lookChanged_(look());
            }
            return 0;
        }
        case WM_QUERYENDSESSION: {
            // Nobody is asked when the battery is about to run out or the PC is too hot.
            const bool canWait = (static_cast<DWORD>(data) & ENDSESSION_CRITICAL) == 0;
            const std::wstring lost = wouldLose_ && canWait ? wouldLose_() : std::wstring{};
            if (lost.empty()) {
                return TRUE;
            }
            ShutdownBlockReasonCreate(window, lost.c_str());
            PostMessageW(window, WM_CLOSE, 0, 0);
            return FALSE;
        }
        case WM_ENDSESSION:
            if (!wide) {
                ShutdownBlockReasonDestroy(window);  // the person has decided to stay
            }
            return 0;
        case WM_CLOSE:
            if (!mayClose_ || mayClose_()) {
                DestroyWindow(window);
            }
            return 0;
        case WM_NCDESTROY:
            SetWindowLongPtrW(window, GWLP_USERDATA, 0);
            window_ = nullptr;
            break;
        default: break;
    }
    return DefWindowProcW(window, message, wide, data);
}

// As large as it wants to be, but whole on the screen, which is small if everything on it is large.
void ControlsWindow::placeOnScreen() const {
    MONITORINFO monitor{.cbSize = sizeof monitor};
    RECT place{};
    if (!GetMonitorInfoW(MonitorFromWindow(window_, MONITOR_DEFAULTTONEAREST), &monitor) || !GetWindowRect(window_, &place)) {
        return;
    }
    // What a test finds in its window must not depend on the screen that it isn't on.
    const RECT room = options_.unseen ? RECT{0, 0, SHRT_MAX, SHRT_MAX} : monitor.rcWork;
    const LONG width = std::min<LONG>(scaledFor(window_, options_.size.width), room.right - room.left);
    const LONG height = std::min<LONG>(scaledFor(window_, options_.size.height), room.bottom - room.top);
    SetWindowPos(window_, nullptr, std::clamp(place.left, room.left, room.right - width),
                 std::clamp(place.top, room.top, room.bottom - height), width, height, SWP_NOZORDER | SWP_NOACTIVATE);
}

void ControlsWindow::fitContent() const {
    if (island_) {
        RECT area{};
        GetClientRect(window_, &area);
        SetWindowPos(island_, nullptr, 0, 0, area.right, area.bottom, SWP_SHOWWINDOW | SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

void ControlsWindow::lookAgain() {
    if (look_.readAgain()) {
        applyLook();
        if (lookChanged_) {
            lookChanged_(look());
        }
    }
}

void ControlsWindow::applyLook() const {
    using xaml::ElementTheme;
    // High contrast is the one thing that the controls follow by themselves.
    setTheme(look().highContrast ? ElementTheme::Default : look().darkApps ? ElementTheme::Dark : ElementTheme::Light);
}

void ControlsWindow::setTheme(xaml::ElementTheme theme) const {
    const BOOL dark = theme == xaml::ElementTheme::Dark;
    // Tips, the menu of a text box and the list behind "..." lie over the window and go by the
    // program. Without this they stay light over a dark window.
    if (const auto program = xaml::Application::Current(); program && theme != xaml::ElementTheme::Default) {
        program.RequestedTheme(dark ? xaml::ApplicationTheme::Dark : xaml::ApplicationTheme::Light);
    }
    root_.RequestedTheme(theme);
    // Named only since Windows 11, but it works from Windows 10 2004 on. If it doesn't, the title
    // bar stays light.
    DwmSetWindowAttribute(window_, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof dark);
}

// Open menus and lists don't move with the window, so they close, as those of other windows do.
// A dialog stays.
void ControlsWindow::closeOpenMenus() const {
    if (root_ && root_.XamlRoot()) {
        for (const auto& popup : xaml::Media::VisualTreeHelper::GetOpenPopupsForXamlRoot(root_.XamlRoot())) {
            if (popup.IsLightDismissEnabled()) {
                popup.IsOpen(false);
            }
        }
    }
}

}  // namespace snip::controls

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

// The name of a mark on a window that is about to end.
constexpr wchar_t GivesUpPlace[] = L"SnippingGivesUpPlace";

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
    if (strip_) {
        root_.Children().Append(strip_->content());
    }
}

void ControlsWindow::setTitle(const std::wstring& title) const {
    SetWindowTextW(window_, title.c_str());
    if (strip_) {
        strip_->setTitle(title);
    }
}

void ControlsWindow::setTitleInContent(bool isInContent) {
    if (!strip_ && isInContent) {
        strip_ = std::make_unique<TitleStrip>(window_);
        std::wstring title(static_cast<std::size_t>(GetWindowTextLengthW(window_)) + 1, L'\0');
        title.resize(static_cast<std::size_t>(GetWindowTextW(window_, title.data(), static_cast<int>(title.size()))));
        strip_->setTitle(title);
        root_.Children().Append(strip_->content());
    }
    if (strip_) {
        strip_->show(isInContent);
        fitContent();
    }
}

void ControlsWindow::setLeast(ui::Size least) {
    options_.least = least;
    RECT place{};
    if (!IsZoomed(window_) && GetWindowRect(window_, &place)) {
        const ui::Size now = unscaled(place);
        if (now.width < least.width || now.height < least.height) {
            keepOnScreen({std::max(now.width, least.width), std::max(now.height, least.height)});
        }
    }
}

void ControlsWindow::setTip(const xaml::DependencyObject& control, const std::wstring& words) const {
    if (!options_.unseen) {
        xaml::Controls::ToolTipService::SetToolTip(control, winrt::box_value(words));
    }
}

void ControlsWindow::show() {
    fitContent();
    ShowWindow(window_, options_.unseen ? SW_SHOWNOACTIVATE : opensMaximized_ ? SW_SHOWMAXIMIZED : SW_SHOW);
    isUp_ = true;
    endBusyPointer();
}

bool ControlsWindow::bringForward() const {
    if (!IsWindow(window_)) {
        return false;
    }
    if (!IsWindowVisible(window_)) {
        ShowWindow(window_, options_.unseen ? SW_SHOWNA : SW_SHOW);
    }
    if (!options_.unseen) {
        if (IsIconic(window_)) {
            ShowWindow(window_, SW_RESTORE);
        }
        SetForegroundWindow(window_);
    }
    return true;
}

void ControlsWindow::hide() const { ShowWindow(window_, SW_HIDE); }

void ControlsWindow::giveUpPlace(bool gives) const {
    if (gives) {
        SetPropW(window_, GivesUpPlace, window_);
    } else {
        RemovePropW(window_, GivesUpPlace);
    }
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
    if (const auto result = strip_ ? strip_->handle(message, wide, data) : std::nullopt) {
        return *result;
    }
    switch (message) {
        case WM_SIZE:
            closeOpenMenus();
            fitContent();
            notePlace();
            return 0;
        case WM_MOVE:
            closeOpenMenus();
            notePlace();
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
            RemovePropW(window, GivesUpPlace);
            window_ = nullptr;
            break;
        default: break;
    }
    return DefWindowProcW(window, message, wide, data);
}

void ControlsWindow::placeOnScreen() {
    options_.place ? restorePlace(*options_.place) : keepOnScreen(options_.size);
    RECT area{};
    GetWindowRect(window_, &area);
    beforeZoom_ = {.corner = {area.left, area.top}, .size = unscaled(area)};
}

// Where the one before was, unless that screen has gone. A window that is still there would be hidden below this one, so
// this one stands a little beside it, as Windows places new windows.
void ControlsWindow::restorePlace(const Place& place) {
    POINT corner = place.corner;
    // The corner alone can lie beside the screen, see unseenEdge().
    const RECT whole{corner.x, corner.y, corner.x + place.size.width, corner.y + place.size.height};
    if (!MonitorFromRect(&whole, MONITOR_DEFAULTTONULL)) {
        keepOnScreen(place.size);
        return;
    }
    SetWindowPos(window_, nullptr, corner.x, corner.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);  // for its scaling
    const int step = scaledFor(window_, TitleStrip::Height);
    HWND other = nullptr;
    const auto stays = [this](HWND each) { return each != window_ && IsWindowVisible(each) && !IsIconic(each) && !GetPropW(each, GivesUpPlace); };
    while ((other = FindWindowExW(nullptr, other, WindowClass, nullptr)) != nullptr) {
        RECT area{};
        if (stays(other) && GetWindowRect(other, &area) && area.left == corner.x && area.top == corner.y) {
            corner = {corner.x + step, corner.y + step};
            other = nullptr;  // there may be one in that place too
        }
    }
    SetWindowPos(window_, nullptr, corner.x, corner.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    keepOnScreen(place.size);
    opensMaximized_ = place.isMaximized;
}

void ControlsWindow::notePlace() {
    RECT area{};
    if (!isUp_ || IsIconic(window_) || !GetWindowRect(window_, &area)) {
        return;
    }
    if (!IsZoomed(window_)) {
        beforeZoom_ = {.corner = {area.left, area.top}, .size = unscaled(area)};
    }
    place_ = placeNow();
}

ControlsWindow::Place ControlsWindow::placeNow() const {
    Place now = beforeZoom_;
    now.isMaximized = IsZoomed(window_) != 0;
    return now;
}

// At 100% scaling
ui::Size ControlsWindow::unscaled(const RECT& area) const {
    const auto dpi = static_cast<int>(GetDpiForWindow(window_));
    return {MulDiv(static_cast<int>(area.right - area.left), USER_DEFAULT_SCREEN_DPI, dpi),
            MulDiv(static_cast<int>(area.bottom - area.top), USER_DEFAULT_SCREEN_DPI, dpi)};
}

// At its sides and below it Windows counts an edge to the window that nobody sees. One that stands right at the left
// of the screen begins that much beside it.
int ControlsWindow::unseenEdge() const {
    const UINT dpi = GetDpiForWindow(window_);
    return GetSystemMetricsForDpi(SM_CXSIZEFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi) - 1;
}

// As large as this, but whole on the screen, which is small if everything on it is large.
void ControlsWindow::keepOnScreen(ui::Size size) const {
    MONITORINFO monitor{.cbSize = sizeof monitor};
    RECT place{};
    if (!GetMonitorInfoW(MonitorFromWindow(window_, MONITOR_DEFAULTTONEAREST), &monitor) || !GetWindowRect(window_, &place)) {
        return;
    }
    // What a test finds in its window must not depend on the screen that it isn't on.
    RECT room = options_.unseen ? RECT{0, 0, SHRT_MAX, SHRT_MAX} : monitor.rcWork;
    const int edge = unseenEdge();
    room = {room.left - edge, room.top, room.right + edge, room.bottom + edge};
    const LONG width = std::min<LONG>(scaledFor(window_, size.width), room.right - room.left);
    const LONG height = std::min<LONG>(scaledFor(window_, size.height), room.bottom - room.top);
    SetWindowPos(window_, nullptr, std::clamp(place.left, room.left, room.right - width),
                 std::clamp(place.top, room.top, room.bottom - height), width, height, SWP_NOZORDER | SWP_NOACTIVATE);
}

void ControlsWindow::fitContent() const {
    if (island_) {
        RECT area{};
        GetClientRect(window_, &area);
        const int top = strip_ ? strip_->edge() : 0;
        SetWindowPos(island_, nullptr, 0, top, area.right, area.bottom - top, SWP_SHOWWINDOW | SWP_NOZORDER | SWP_NOACTIVATE);
        if (strip_) {
            strip_->fit();
        }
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

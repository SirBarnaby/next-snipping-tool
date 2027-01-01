// Uses a real window with Windows' own controls that never reaches the screen.

#include "Check.h"
#include "KeysAndPresses.h"
#include "OnWindows.h"
#include "controls/ControlsWindow.h"
#include "theme/Look.h"
#include "win/Handle.h"

#include "../probes/Desktop.h"

#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.Xaml.Media.Imaging.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <utility>
#include <vector>

using namespace snip;
using namespace snip::controls;
using namespace std::chrono_literals;

namespace {

ControlsWindow::Options unseen() {
    return {.title = L"Test", .size = {900, 600}, .unseen = true};
}

template <typename Holds>
bool waitFor(ControlsWindow& window, Holds holds) {
    return test::waitFor(holds, [&] { return window.step(20); });
}

void holdsControls() {
    ControlsWindow window(unseen());
    xaml::Controls::ToggleSwitch toggle;
    int loaded = 0;
    toggle.Loaded([&](auto&&, auto&&) { ++loaded; });
    const auto start = std::chrono::steady_clock::now();
    window.setContent(toggle);
    window.show();
    CHECK(waitFor(window, [&] { return loaded > 0; }));
    std::printf("controls ready after %lld ms\n",
                static_cast<long long>((std::chrono::steady_clock::now() - start) / 1ms));
    CHECK(waitFor(window, [&] { return toggle.ActualWidth() > 0; }));

    const double dpi = GetDpiForWindow(window.window());
    RECT area{};
    GetClientRect(window.window(), &area);
    CHECK(waitFor(window, [&] { return std::abs(window.root().ActualWidth() - area.right * 96 / dpi) < 1; }));
    SetWindowPos(window.window(), nullptr, 0, 0, 640, 560, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    GetClientRect(window.window(), &area);
    CHECK(waitFor(window, [&] { return std::abs(window.root().ActualWidth() - area.right * 96 / dpi) < 1; }));

    const auto wanted = window.look().darkApps ? xaml::ElementTheme::Dark : xaml::ElementTheme::Light;
    CHECK(window.look().highContrast || toggle.ActualTheme() == wanted);
    CHECK(window.root().Background() != nullptr);
    CHECK(xaml::Application::Current().HighContrastAdjustment() == xaml::ApplicationHighContrastAdjustment::None);

    window.setContent(xaml::Controls::Button());  // takes the place of the first
    CHECK(window.root().Children().Size() == 1);
}

// As in Windows' own apps, where the title is a part of the content.
void hasTheTitleInItsContent() {
    ControlsWindow window(unseen());
    window.setContent(xaml::Controls::Button());
    window.setTitleInContent(true);
    window.setTitle(L"A title");
    window.show();
    const HWND itself = window.window();
    const HWND cover = FindWindowExW(itself, nullptr, L"SnippingTitle", nullptr);
    CHECK(cover != nullptr && GetTopWindow(itself) == cover);
    CHECK(window.root().Children().Size() == 2);
    const auto above = [&] {  // the content, in pixels
        RECT whole{};
        POINT corner{};
        CHECK(GetWindowRect(itself, &whole) && ClientToScreen(itself, &corner));
        return corner.y - whole.top;
    };
    const auto spot = [&](int fromRight, int down) {
        RECT area{};
        GetWindowRect(cover, &area);
        const auto scaled = [&](int size) { return look::scaled(size, GetDpiForWindow(itself)); };
        return SendMessageW(cover, WM_NCHITTEST, 0, MAKELPARAM(area.right - scaled(fromRight), area.top + scaled(down)));
    };
    CHECK(above() == 0);
    CHECK(spot(20, 16) == HTCLOSE && spot(60, 16) == HTMAXBUTTON && spot(110, 16) == HTMINBUTTON);
    CHECK(spot(200, 16) == HTCAPTION && spot(200, 2) == HTTOP);

    const auto click = [&](LRESULT down, LRESULT up) {
        SendMessageW(cover, WM_NCMOUSEMOVE, static_cast<WPARAM>(down), 0);
        SendMessageW(cover, WM_NCLBUTTONDOWN, static_cast<WPARAM>(down), 0);
        if (up != down) {
            SendMessageW(cover, WM_NCMOUSEMOVE, static_cast<WPARAM>(up), 0);
        }
        SendMessageW(cover, WM_NCLBUTTONUP, static_cast<WPARAM>(up), 0);
    };
    click(HTMAXBUTTON, HTMAXBUTTON);
    CHECK(waitFor(window, [&] { return IsZoomed(itself) != 0; }));
    CHECK(spot(200, 2) == HTCAPTION && window.place() && window.place()->isMaximized);
    click(HTMAXBUTTON, HTMAXBUTTON);
    CHECK(waitFor(window, [&] { return IsZoomed(itself) == 0; }));
    CHECK(!window.place()->isMaximized);

    int closed = 0;
    window.onClosing([&] {
        ++closed;
        return false;
    });
    click(HTCLOSE, HTMINBUTTON);  // let go beside it
    click(HTCLOSE, HTCLOSE);
    CHECK(waitFor(window, [&] { return closed > 0; }));
    CHECK(closed == 1 && !IsIconic(itself));

    window.setTitleInContent(false);
    CHECK(above() > 20 && !IsWindowVisible(cover));
}

void opensWhereTheLastOneWas() {
    ControlsWindow window(unseen());
    window.setContent(xaml::Controls::Button());
    window.show();
    CHECK(!window.place());  // nobody has moved it
    const UINT dpi = GetDpiForWindow(window.window());
    SetWindowPos(window.window(), nullptr, 40, 50, look::scaled(700, dpi), look::scaled(560, dpi), SWP_NOZORDER | SWP_NOACTIVATE);
    CHECK(window.place() && window.place()->corner.x == 40 && window.place()->corner.y == 50);
    CHECK(window.place()->size.width == 700 && window.place()->size.height == 560 && !window.place()->isMaximized);
    window.setLeast({800, 300});
    CHECK(window.place()->size.width == 800 && window.place()->size.height == 560);
    window.setLeast({300, 300});
    CHECK(window.place()->size.width == 800);

    // Right at the left of the screen, where the corner itself is beside it, and with that screen gone.
    for (const auto& [corner, isThere] : {std::pair(POINT{-7, 43}, true), std::pair(POINT{-30'000, 43}, false)}) {
        ControlsWindow::Options options = unseen();
        options.place = ControlsWindow::Place{.corner = corner, .size = {710, 570}};
        const ControlsWindow next(options);
        RECT area{};
        CHECK(GetWindowRect(next.window(), &area) && (area.left == corner.x && area.top == corner.y) == isThere && area.left >= -look::scaled(7, dpi));
        CHECK(std::abs(area.right - area.left - look::scaled(710, dpi)) <= 1 && std::abs(area.bottom - area.top - look::scaled(570, dpi)) <= 1);
    }
}

// Windows lets another program's message in while the window comes up, and whoever hears that may handle all
// messages of this thread for a while, as a menu does.
void comesUpWhileSomebodyTakesItsMessages() {
    constexpr UINT TakeAll = WM_APP + 1;
    static int taken = 0;
    const Owned<HWND, DestroyWindow> taker(CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr));
    SetWindowLongPtrW(taker.get(), GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(static_cast<WNDPROC>([](HWND window, UINT message, WPARAM wide, LPARAM data) -> LRESULT {
        for (MSG next; message == TakeAll && PeekMessageW(&next, nullptr, 0, 0, PM_REMOVE);) {
            ++taken;
            DispatchMessageW(&next);
        }
        return DefWindowProcW(window, message, wide, data);
    })));
    ControlsWindow window(unseen());
    window.setContent(xaml::Controls::Button());
    std::atomic<bool> isShown = false;
    std::atomic<bool> wasStuck = false;
    const std::jthread sender([&] {
        while (!isShown) {
            DWORD_PTR none = 0;
            SendMessageTimeoutW(taker.get(), TakeAll, 0, 0, SMTO_NORMAL, 1000, &none);
        }
    });
    const std::jthread rescuer([&, thread = GetCurrentThreadId()] {
        const auto end = std::chrono::steady_clock::now() + 10s;
        while (!isShown) {
            if (std::chrono::steady_clock::now() > end) {
                wasStuck = true;
                PostThreadMessageW(thread, WM_APP, 0, 0);  // what it once waited for, or this would never end
            }
            Sleep(10);
        }
    });
    window.show();
    isShown = true;
    CHECK(!wasStuck && IsWindowVisible(window.window()));
    std::printf("somebody took %d messages while a window came up\n", taken);
}

// After a click on nothing, no control has the keyboard, and the window hears of the keys itself.
void hearsKeysThatNoControlGets() {
    ControlsWindow window(unseen());
    xaml::Controls::Button button;
    int forButton = 0;
    std::vector<winrt::Windows::System::VirtualKey> forWindow;
    button.KeyDown([&](const auto&, const auto&) { ++forButton; });
    window.onKey([&](const xaml::Input::KeyRoutedEventArgs& key) {
        forWindow.push_back(key.Key());
        key.Handled(true);
    });
    window.setContent(button);
    window.show();
    SetFocus(window.window());
    CHECK(waitFor(window, [&] { return button.Focus(xaml::FocusState::Keyboard) && button.FocusState() == xaml::FocusState::Keyboard; }));
    test::pressKey(window.window(), VK_RIGHT);
    CHECK(waitFor(window, [&] { return forButton == 1; }));
    CHECK(forWindow.empty());

    test::clickOnNothing(button);
    for (const int key : {VK_RIGHT, VK_DELETE, VK_SPACE}) {
        test::pressKey(window.window(), static_cast<WORD>(key));
    }
    CHECK(waitFor(window, [&] { return forWindow.size() == 3; }));
    using enum winrt::Windows::System::VirtualKey;
    CHECK((forWindow == std::vector{Right, Delete, Space}) && forButton == 1);
}

// Whether Windows goes on drawing after its first try. It once stopped there, and every window had
// neither words nor icons on the real screen, while all tests passed.
void keepsDrawing() {
    try {
        probe::requireVisibleDesktop();
    } catch (const std::exception&) {
        std::puts("the controls can only be seen drawing while the PC is unlocked with its display on");
        return;
    }
    ControlsWindow window(unseen());
    xaml::Controls::TextBlock words;
    words.Text(L"Words");
    words.FontSize(60);
    window.setContent(words);
    window.show();
    const auto darkPixels = [&] {
        const xaml::Media::Imaging::RenderTargetBitmap bitmap;
        const auto drawing = bitmap.RenderAsync(window.root());
        if (!waitFor(window, [&] { return drawing.Status() == winrt::Windows::Foundation::AsyncStatus::Completed; })) {
            return std::ptrdiff_t{-1};
        }
        const auto reading = bitmap.GetPixelsAsync();
        CHECK(waitFor(window, [&] { return reading.Status() == winrt::Windows::Foundation::AsyncStatus::Completed; }));
        const auto pixels = reading.GetResults();
        return std::count_if(pixels.data(), pixels.data() + pixels.Length(), [](std::uint8_t part) { return part < 0x80; });
    };
    window.root().RequestedTheme(xaml::ElementTheme::Light);
    const auto first = darkPixels();
    CHECK(first > 500);
    words.Text(L"Words and more words");
    CHECK(darkPixels() > first);
}

void asksBeforeClosing() {
    ControlsWindow window(unseen());
    window.setContent(xaml::Controls::Button());
    window.show();
    int asked = 0;
    bool answer = false;
    window.onClosing([&] {
        ++asked;
        return answer;
    });
    PostMessageW(window.window(), WM_CLOSE, 0, 0);
    CHECK(waitFor(window, [&] { return asked == 1; }));
    CHECK(window.window() != nullptr);
    answer = true;
    PostMessageW(window.window(), WM_CLOSE, 0, 0);
    window.run();  // comes back, because the window is closed
    CHECK(asked == 2 && window.window() == nullptr);
}

void letsWindowsWait() {
    ControlsWindow window(unseen());
    window.setContent(xaml::Controls::Button());
    window.show();
    const auto mayWindowsEnd = [&](LPARAM why = 0) { return SendMessageW(window.window(), WM_QUERYENDSESSION, 0, why) != 0; };
    CHECK(mayWindowsEnd());  // there is nothing to lose
    std::wstring lost;
    int asked = 0;
    window.onWindowsEnds([&] { return lost; });
    window.onClosing([&] {
        ++asked;
        return false;
    });
    CHECK(mayWindowsEnd());
    lost = L"Your drawing isn't saved yet.";
    CHECK(mayWindowsEnd(static_cast<LPARAM>(ENDSESSION_CRITICAL)));
    CHECK(!mayWindowsEnd());
    wchar_t shown[64]{};
    DWORD size = 64;
    CHECK(ShutdownBlockReasonQuery(window.window(), shown, &size) && shown == lost);
    CHECK(waitFor(window, [&] { return asked == 1; }));  // and the person is asked, as when closing it
    SendMessageW(window.window(), WM_ENDSESSION, FALSE, 0);
    CHECK(!ShutdownBlockReasonQuery(window.window(), nullptr, &size));
}

void closesInUse() {
    // As when the PC shuts down, or after the editor has asked its own question.
    ControlsWindow window(unseen());
    window.setContent(xaml::Controls::NavigationView());
    window.show();
    CHECK(window.step(50) && window.bringForward());
    window.close();
    // Somebody asks for it once more while the process is just ending. That one has to start another.
    CHECK(!window.bringForward());
    CHECK(!window.step(0));
}

}  // namespace

int main() {
    try {
        const Controls controls;
        holdsControls();
        hasTheTitleInItsContent();
        opensWhereTheLastOneWas();
        comesUpWhileSomebodyTakesItsMessages();
        hearsKeysThatNoControlGets();
        keepsDrawing();
        asksBeforeClosing();
        letsWindowsWait();
        closesInUse();
        Controls::endProcess(snip::test::checkResult());
    } catch (const winrt::hresult_error& error) {
        std::fprintf(stderr, "0x%08X %ls\n", static_cast<unsigned>(error.code().value), error.message().c_str());
        return 1;
    }
}

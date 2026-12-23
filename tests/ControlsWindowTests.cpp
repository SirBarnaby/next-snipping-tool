// Uses a real window with Windows' own controls that never reaches the screen.

#include "Check.h"
#include "controls/ControlsWindow.h"

#include <chrono>
#include <cstdio>

using namespace snip;
using namespace snip::controls;
using namespace std::chrono_literals;

namespace {

ControlsWindow::Options unseen() {
    return {.title = L"Test", .size = {900, 600}, .unseen = true};
}

// Handles messages until something holds. False if it doesn't in time.
bool waitFor(ControlsWindow& window, const std::function<bool()>& holds) {
    const auto end = std::chrono::steady_clock::now() + 10s;
    while (!holds()) {
        if (std::chrono::steady_clock::now() > end || !window.step(20)) {
            return holds();
        }
    }
    return true;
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

    window.setContent(xaml::Controls::Button());  // takes the place of the first
    CHECK(window.root().Children().Size() == 1);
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

void closesInUse() {
    // As when the PC shuts down, or after the editor has asked its own question.
    ControlsWindow window(unseen());
    window.setContent(xaml::Controls::NavigationView());
    window.show();
    CHECK(window.step(50));
    window.close();
    CHECK(!window.step(0));
}

}  // namespace

int main() {
    try {
        const Controls controls;
        holdsControls();
        asksBeforeClosing();
        closesInUse();
    } catch (const winrt::hresult_error& error) {
        std::fprintf(stderr, "0x%08X %ls\n", static_cast<unsigned>(error.code().value), error.message().c_str());
        return 1;
    }
    return snip::test::checkResult();
}

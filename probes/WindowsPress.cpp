// How Windows' own notification and snipping bar answer the mouse: under the pointer, held down in several
// places and let go. Keeps a picture of every change with its time, to read angles and lengths from them.
// Presses real buttons, so it refuses to start where somebody works.
//
//   WindowsPress <folder>

#include "Desktop.h"
#include "Eyes.h"
#include "Film.h"
#include "Hands.h"

#include <windows.h>

#include <dwmapi.h>
#include <shobjidl.h>

#include <winrt/Windows.Data.Xml.Dom.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.UI.Notifications.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <format>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace probe;
using snip::Image;
namespace toasts = winrt::Windows::UI::Notifications;

constexpr wchar_t ProgramId[] = L"Snipping.Probe.WindowsPress";

void pump(int ms) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    while (std::chrono::steady_clock::now() < end) {
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            DispatchMessageW(&message);
        }
        sleepFor(5);
    }
}

// What in this part of the screen is neither paper nor a shadow on it
Rect seenOnPaper(const Rect& part) {
    const Image all = pictureOfTheScreen();
    Rect seen{part.right, part.bottom, part.left, part.top};
    for (int y = part.top; y < part.bottom; ++y) {
        const auto row = all.row(static_cast<std::uint32_t>(y));
        for (int x = part.left; x < part.right; ++x) {
            const auto* const pixel = &row[static_cast<std::size_t>(x) * Image::BytesPerPixel];
            if (std::to_integer<int>(pixel[0]) > 12 || std::to_integer<int>(pixel[2]) > 12) {
                seen = {std::min(seen.left, x), std::min(seen.top, y), std::max(seen.right, x + 1), std::max(seen.bottom, y + 1)};
            }
        }
    }
    return seen.left < seen.right ? seen : Rect{};
}

class Notifications {
public:
    explicit Notifications(const std::filesystem::path& folder) : picture_(folder / "checkers.png") {
        HKEY key = nullptr;
        const std::wstring place = std::wstring(L"Software\\Classes\\AppUserModelId\\") + ProgramId;
        RegCreateKeyExW(HKEY_CURRENT_USER, place.c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &key, nullptr);
        constexpr wchar_t Name[] = L"A program";
        RegSetValueExW(key, L"DisplayName", 0, REG_SZ, reinterpret_cast<const BYTE*>(Name), sizeof Name);
        RegCloseKey(key);
        SetCurrentProcessExplicitAppUserModelID(ProgramId);
        save(checkers(364, 180, 26), picture_);
        notifier_ = toasts::ToastNotificationManager::CreateToastNotifier(ProgramId);
        try {
            say(std::format("notifications allowed: {} (0 is yes)", static_cast<int>(notifier_.Setting())));
        } catch (const winrt::hresult_error& error) {
            say("whether notifications are allowed isn't known: " + winrt::to_string(error.message()));  // before the first one
        }
    }
    ~Notifications() { RegDeleteTreeW(HKEY_CURRENT_USER, (std::wstring(L"Software\\Classes\\AppUserModelId\\") + ProgramId).c_str()); }
    Notifications(const Notifications&) = delete;
    Notifications& operator=(const Notifications&) = delete;

    void show(bool hasButtons) {
        winrt::Windows::Data::Xml::Dom::XmlDocument words;
        words.LoadXml(L"<toast duration=\"long\"><visual><binding template=\"ToastGeneric\"><text>Copied</text><image src=\"" +
                      std::wstring(L"file:///") + picture_.generic_wstring() + L"\"/></binding></visual><audio silent=\"true\"/>" +
                      (hasButtons ? L"<actions><action content=\"One\" arguments=\"1\"/><action content=\"Two\" arguments=\"2\"/></actions>" : L"") +
                      L"</toast>");
        toast_ = toasts::ToastNotification(words);
        toast_.Failed([](const auto&, const toasts::ToastFailedEventArgs& why) {
            say(std::format("  failed: {:08x}", static_cast<unsigned>(why.ErrorCode().value)));
        });
        toast_.Dismissed([](const auto&, const toasts::ToastDismissedEventArgs& why) {
            say(std::format("  dismissed: {}", static_cast<int>(why.Reason())));
        });
        toast_.Activated([](const auto&, const auto&) { say("  activated"); });
        notifier_.Show(toast_);
    }
    void hide() {
        if (toast_) {
            notifier_.Hide(toast_);
        }
    }

private:
    std::filesystem::path picture_;
    toasts::ToastNotifier notifier_{nullptr};
    toasts::ToastNotification toast_{nullptr};
};

void listWindows() {
    EnumWindows([](HWND window, LPARAM) -> BOOL {
        wchar_t kind[128]{};
        wchar_t title[128]{};
        DWORD cloaked = 0;
        GetClassNameW(window, kind, 128);
        GetWindowTextW(window, title, 128);
        DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
        if (IsWindowVisible(window)) {
            const Rect place = placeOf(window);
            say(std::format("  window {} \"{}\" at {},{} {}x{} cloaked {}", winrt::to_string(kind), winrt::to_string(title), place.left, place.top,
                            place.width(), place.height(), cloaked));
        }
        return TRUE;
    }, 0);
}

void filmNotification(const std::filesystem::path& folder) {
    const Rect work = workArea();
    const Rect part{work.right - 460, work.bottom - 460, work.right, work.bottom};
    const PaperWindow paper(part);
    Notifications notifications(folder);
    const Point away{work.left + 200, work.top + 200};

    struct Place {
        const char* name;
        double right;
        double down;
    };
    // On the picture and the words, never on the cross
    constexpr Place Places[] = {{"middle", 0.5, 0.5},      {"left", 0.04, 0.5},         {"right", 0.96, 0.5},      {"top", 0.5, 0.04},
                                {"bottom", 0.5, 0.96},     {"upper left", 0.04, 0.04},  {"lower left", 0.04, 0.96}, {"lower right", 0.96, 0.96},
                                {"quarter", 0.25, 0.5}};
    // How it comes, and goes by itself
    glideTo(away);
    film(folder, "comes and goes", part, {{"shown", 2500, [&] { notifications.show(false); }}, {"taken back", 1800, [&] { notifications.hide(); }}});
    pump(500);
    const auto comes = [&](bool hasButtons) {
        glideTo(away);
        notifications.show(hasButtons);
        Rect seen;
        Rect before;
        for (int i = 0; i < 40; ++i) {
            pump(200);
            seen = seenOnPaper(part);
            if (!seen.empty() && seen == before) {
                return seen;
            }
            before = seen;
        }
        return Rect{};
    };
    bool isFirst = true;
    for (const Place& place : Places) {
        const Rect seen = comes(false);
        if (seen.empty()) {
            say(std::string("no notification for ") + place.name);
            listWindows();
            save(pictureOfTheScreen(), folder / "screen without notification.png");
            return;
        }
        if (std::exchange(isFirst, false)) {
            listWindows();
            save(pictureOfTheScreen(), folder / "screen.png");
        }
        const Point at{seen.left + static_cast<int>(seen.width() * place.right), seen.top + static_cast<int>(seen.height() * place.down)};
        say(std::format("notification at {},{} {}x{}, pressed at {},{}", seen.left - part.left, seen.top - part.top, seen.width(), seen.height(),
                        at.x - part.left, at.y - part.top));
        film(folder, std::string("press ") + place.name, part,
             {{"pointer comes", 500, [&] { moveTo(at); }},
              {"down", 700, [] { sendMouse(MOUSEEVENTF_LEFTDOWN); }},
              {"up", 900, [] { sendMouse(MOUSEEVENTF_LEFTUP); }}});
        notifications.hide();
        pump(1000);
    }
    // Whether it follows the pointer while it is held, and how it gives way to being pushed
    if (const Rect seen = comes(false); !seen.empty()) {
        const Point at = middleOf(seen);
        film(folder, "push right", part,
             {{"pointer comes", 500, [&] { moveTo(at); }},
              {"down", 400, [] { sendMouse(MOUSEEVENTF_LEFTDOWN); }},
              {"to the right", 200, [&] { glideTo({at.x + 60, at.y}, 400); }},
              {"up", 900, [] { sendMouse(MOUSEEVENTF_LEFTUP); }}});
        notifications.hide();
        pump(1000);
    }
    if (const Rect seen = comes(false); !seen.empty()) {
        const Point at = middleOf(seen);
        film(folder, "push left", part,
             {{"pointer comes", 500, [&] { moveTo(at); }},
              {"down", 400, [] { sendMouse(MOUSEEVENTF_LEFTDOWN); }},
              {"to the left", 200, [&] { glideTo({at.x - 100, at.y}, 400); }},
              {"up", 900, [] { sendMouse(MOUSEEVENTF_LEFTUP); }}});
        notifications.hide();
        pump(1000);
    }
    if (const Rect seen = comes(true); !seen.empty()) {
        const Point first{seen.left + seen.width() / 8, seen.bottom - 28};
        const Point second{seen.left + seen.width() * 3 / 4, seen.bottom - 28};
        film(folder, "button", part,
             {{"on the first", 500, [&] { moveTo(first); }},
              {"on the second", 500, [&] { moveTo(second); }},
              {"down", 700, [] { sendMouse(MOUSEEVENTF_LEFTDOWN); }},
              {"up", 900, [] { sendMouse(MOUSEEVENTF_LEFTUP); }}});
        notifications.hide();
        pump(500);
    }
}

void filmBar(const std::filesystem::path& folder) {
    const Reader reader;
    const int middle = GetSystemMetrics(SM_CXSCREEN) / 2;
    const Rect part{middle - 180, 0, middle + 180, 80};
    glideTo({middle, 400});
    film(folder, "bar comes", part, {{"Win+Shift+S", 3500, [] { tapWith({VK_LWIN, VK_LSHIFT}, 'S'); }}});
    HWND bar = nullptr;
    waitUntil([&] { return (bar = FindWindowW(nullptr, L"Screen Snipping")) != nullptr; });
    sleepFor(300);
    if (!bar) {
        say("no snipping bar");
        listWindows();
        return;
    }
    const auto buttons = reader.all(bar, UIA_ButtonControlTypeId);
    std::vector<Rect> places;
    for (const auto& button : buttons) {
        say(std::format("  button {} at {},{} {}x{}", winrt::to_string(button.name), button.place.left, button.place.top, button.place.width(),
                        button.place.height()));
        places.push_back(button.place);
    }
    for (const auto& button : reader.all(bar, UIA_RadioButtonControlTypeId)) {
        say(std::format("  choice {} at {},{} {}x{}", winrt::to_string(button.name), button.place.left, button.place.top, button.place.width(),
                        button.place.height()));
        places.push_back(button.place);
    }
    // The second and the third of five, 48 pixels each
    const Point second{middle - 48, 25};
    const Point third{middle, 25};
    film(folder, "bar", part,
         {{"on the second", 500, [&] { moveTo(second); }},
          {"on the third", 500, [&] { moveTo(third); }},
          {"down", 600, [] { sendMouse(MOUSEEVENTF_LEFTDOWN); }},
          {"up", 600, [] { sendMouse(MOUSEEVENTF_LEFTUP); }},
          {"away", 500, [&] { moveTo({middle, 300}); }}});
    film(folder, "bar goes", part, {{"Esc", 1200, [] { tap(VK_ESCAPE); }}});
}

// What draws notifications starts again by itself, and finds that things may move now.
void letNotificationsMove() {
    letWindowsMove();
    (void)_wsystem(L"taskkill /f /im ShellExperienceHost.exe");
    sleepFor(1500);
}

}  // namespace

int wmain(int count, wchar_t** words) {
    if (count < 2 || !mayPlayAPerson()) {
        std::puts("Only for a machine on which nobody works.");
        return 2;
    }
    try {
        winrt::init_apartment();
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        const std::filesystem::path folder = std::filesystem::absolute(words[1]);
        std::filesystem::create_directories(folder);
        report.open(folder / "report.txt");
        sayWhichScreen();
        letNotificationsMove();
        const auto tryTo = [](const std::function<void()>& work) {
            try {
                work();
                return true;
            } catch (const winrt::hresult_error& error) {
                say("stopped: " + winrt::to_string(error.message()));
            } catch (const std::exception& error) {
                say(std::string("stopped: ") + error.what());
            }
            return false;
        };
        const bool isBarDone = tryTo([&] { filmBar(folder); });
        return tryTo([&] { filmNotification(folder); }) && isBarDone ? 0 : 1;
    } catch (const std::exception& error) {
        std::puts(error.what());
        return 1;
    }
}

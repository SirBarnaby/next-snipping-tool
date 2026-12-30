// How Windows' own notification and snipping bar answer the mouse: under the pointer, held down in several
// places and let go. Keeps a picture of every change with its time, to read angles and lengths from them.
// Presses real buttons, so it refuses to start where somebody works.
//
//   WindowsPress <folder>

#include "Desktop.h"
#include "Eyes.h"
#include "Hands.h"

#include "files/Png.h"
#include "win/Clock.h"

#include <windows.h>

#include <dwmapi.h>
#include <shobjidl.h>

#include <winrt/Windows.Data.Xml.Dom.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.UI.Notifications.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <string>
#include <thread>
#include <vector>

namespace {

using namespace probe;
using snip::Image;
namespace toasts = winrt::Windows::UI::Notifications;

constexpr wchar_t ProgramId[] = L"Snipping.Probe.WindowsPress";
constexpr COLORREF Paper = RGB(0, 255, 0);  // nothing of Windows' own has this color

std::ofstream report;

void say(const std::string& line) {
    std::puts(line.c_str());
    std::fflush(stdout);
    report << line << '\n' << std::flush;
}

void save(const Image& image, const std::filesystem::path& file) {
    const auto bytes = snip::files::toPng(image);
    std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

// Squares whose corners can be found again in a turned picture
Image checkers(std::uint32_t width, std::uint32_t height, std::uint32_t side) {
    Image image(width, height);
    for (std::uint32_t y = 0; y < height; ++y) {
        for (std::uint32_t x = 0; x < width; ++x) {
            const bool isWhite = (x / side + y / side) % 2 == 0;
            const std::uint32_t pixel = isWhite ? 0xFFFFFFFF : 0xFF2040C0;
            std::memcpy(&image.row(y)[x * Image::BytesPerPixel], &pixel, sizeof pixel);
        }
    }
    return image;
}

// A part of the screen each time that Windows changes it. Only what differs is kept.
class Film {
public:
    struct Shot {
        snip::Time at;
        Image picture;
    };

    explicit Film(const Rect& part) : part_(part), thread_([this](const std::stop_token& stop) { run(stop); }) {}

    [[nodiscard]] std::vector<Shot> end() {
        thread_.request_stop();
        thread_.join();
        if (!failure_.empty()) {
            say("  the film stopped: " + failure_);
        }
        return std::move(shots_);
    }
    [[nodiscard]] int looks() const { return looks_; }

private:
    void run(const std::stop_token& stop) {
        try {
            const Screen screen = openScreen(true);
            const auto duplication = duplicate(screen);
            D3D11_TEXTURE2D_DESC description{};
            description.Width = static_cast<UINT>(part_.width());
            description.Height = static_cast<UINT>(part_.height());
            description.MipLevels = 1;
            description.ArraySize = 1;
            description.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            description.SampleDesc.Count = 1;
            description.Usage = D3D11_USAGE_STAGING;
            description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            ComPtr<ID3D11Texture2D> readable;
            require(screen.device->CreateTexture2D(&description, nullptr, &readable), "a texture to read");
            const D3D11_BOX box{static_cast<UINT>(part_.left), static_cast<UINT>(part_.top), 0, static_cast<UINT>(part_.right),
                                static_cast<UINT>(part_.bottom), 1};
            while (!stop.stop_requested()) {
                const Frame frame(duplication.Get(), 50);
                if (!frame.hasNewPicture()) {
                    continue;
                }
                ++looks_;
                screen.context->CopySubresourceRegion(readable.Get(), 0, 0, 0, 0, frame.texture(), 0, &box);
                D3D11_MAPPED_SUBRESOURCE mapped{};
                require(screen.context->Map(readable.Get(), 0, D3D11_MAP_READ, 0, &mapped), "reading the texture");
                Image picture = Image::fromRows(description.Width, description.Height,
                                                {static_cast<const std::byte*>(mapped.pData), std::size_t{mapped.RowPitch} * description.Height},
                                                mapped.RowPitch);
                screen.context->Unmap(readable.Get(), 0);
                if (shots_.empty() || !std::ranges::equal(shots_.back().picture.pixels(), picture.pixels())) {
                    shots_.push_back({snip::fromTicks(frame.presentedAt()), std::move(picture)});
                }
            }
        } catch (const std::exception& error) {
            failure_ = error.what();
        }
    }

    Rect part_;
    std::atomic<int> looks_ = 0;
    std::string failure_;
    std::vector<Shot> shots_;
    std::jthread thread_;
};

struct Step {
    const char* name;
    int ms;  // how long to look afterwards
    std::function<void()> act;
};

// Does one step after the other and says when each was, and when each picture.
void film(const std::filesystem::path& folder, const std::string& name, const Rect& part, const std::vector<Step>& steps) {
    Film film(part);
    sleepFor(300);  // until it looks
    std::vector<std::pair<snip::Time, std::string>> events;
    for (const Step& step : steps) {
        events.emplace_back(snip::now(), step.name);
        step.act();
        sleepFor(step.ms);
    }
    const int looks = film.looks();
    const auto shots = film.end();
    const auto ms = [&](snip::Time at) { return std::chrono::duration<double, std::milli>(at - events.front().first).count(); };
    say(std::format("{}: {} pictures of {} looks", name, shots.size(), looks));
    for (const auto& [at, what] : events) {
        say(std::format("  {:8.1f} ms  {}", ms(at), what));
    }
    std::ofstream times(folder / (name + ".txt"));
    for (const auto& [at, what] : events) {
        times << "event " << ms(at) << ' ' << what << '\n';
    }
    for (std::size_t i = 0; i < shots.size(); ++i) {
        const std::string file = std::format("{} {:03}.png", name, i);
        save(shots[i].picture, folder / file);
        times << "shot " << ms(shots[i].at) << ' ' << file << '\n';
    }
}

// Something of one color behind the notification. Not over the whole screen, since Windows holds notifications
// back while a program fills it.
class PaperWindow {
public:
    explicit PaperWindow(const Rect& place) {
        WNDCLASSW description{};
        description.lpfnWndProc = DefWindowProcW;
        description.hInstance = GetModuleHandleW(nullptr);
        description.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        description.hbrBackground = CreateSolidBrush(Paper);
        description.lpszClassName = L"SnippingProbePaper";
        RegisterClassW(&description);
        window_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST, description.lpszClassName, L"", WS_POPUP, place.left,
                                  place.top, place.width(), place.height(), nullptr, nullptr, description.hInstance, nullptr);
        ShowWindow(window_, SW_SHOWNOACTIVATE);
        UpdateWindow(window_);
    }
    ~PaperWindow() { DestroyWindow(window_); }
    PaperWindow(const PaperWindow&) = delete;
    PaperWindow& operator=(const PaperWindow&) = delete;

private:
    HWND window_ = nullptr;
};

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

// Windows Server moves nothing at first. What draws notifications starts again by itself, and finds it changed.
void letWindowsMove() {
    BOOL before = FALSE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &before, 0);
    SystemParametersInfoW(SPI_SETCLIENTAREAANIMATION, 0, reinterpret_cast<void*>(TRUE), SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
    ANIMATIONINFO windows{.cbSize = sizeof windows, .iMinAnimate = TRUE};
    SystemParametersInfoW(SPI_SETANIMATION, sizeof windows, &windows, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
    say(std::format("animations were {}", before ? "on" : "off"));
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
        DEVMODEW mode{.dmSize = sizeof mode};
        EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &mode);
        say(std::format("screen {}x{} at {} Hz, {} dpi", mode.dmPelsWidth, mode.dmPelsHeight, mode.dmDisplayFrequency, GetDpiForSystem()));
        letWindowsMove();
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

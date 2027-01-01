// When is the top of Easy mode see-through, as in Windows' own snip window? Windows decides that by itself, and
// in a desktop window it seems to miss that the window is in front until that changes once. This tries what could
// make it notice.
//
//   SeeThrough <folder> easy|pro none|focus|active|front|message|island|core|accent
//
// `easy` opens in Easy mode, `pro` changes to it once the window is there. The last word is what is tried then.
// Prints the colors along the top and in the menu of New, before and after it. They differ from left to right if the
// ground behind shows. Keeps a picture of the window after it.
//
// Starts only if nobody has touched the PC for three minutes. The ground is a plain one of its own, so nothing that
// is open can be seen. Presses no keys, moves no mouse, and leaves settings and the clipboard alone.

#include "Desktop.h"
#include "Picture.h"
#include "PlainGround.h"

#include "controls/Parts.h"
#include "draw/DrawWindow.h"
#include "ui/Sample.h"

#include <winrt/Windows.UI.Core.h>

#include <corewindow.h>

#include <cstdio>
#include <filesystem>
#include <string>
#include <thread>

using namespace snip;
namespace xaml = controls::xaml;

namespace {

constexpr wchar_t Registry[] = L"Software\\SnippingSeeThrough";

draw::DrawWindow::Setup sample(draw::Mode mode) {
    return {.picture = ui::samplePage(900, 500),
            .snip = 1,
            .saved = {L"C:\\Client work\\Screenshot 2026-12-23 051500.png", 1},
            .mode = mode,
            .registry = std::wstring(Registry) + L"\\Drawing",
            .write = [](const Image&) { return std::wstring(L"x"); },
            .remove = [](const std::wstring&) {},
            .isAppThere = [] { return true; },
            .send = [](const link::Message&) { return true; },
            .startApp = [] {},
            .openSettings = [] {}};
}

void pass(draw::DrawWindow& window, DWORD ms) {
    for (const ULONGLONG end = GetTickCount64() + ms; GetTickCount64() < end;) {
        window.window().step(20);
    }
}

void printColors(const char* name, const RECT& area, int y, std::initializer_list<int> places) {
    const HDC screen = GetDC(nullptr);
    std::printf("  %-22s", name);
    for (const int x : places) {
        const COLORREF color = GetPixel(screen, area.left + x, area.top + y);
        std::printf(" %02X%02X%02X", GetRValue(color), GetGValue(color), GetBValue(color));
    }
    std::puts("");
    ReleaseDC(nullptr, screen);
}

void look(draw::DrawWindow& window, const char* when) {
    const HWND handle = window.window().window();
    RECT area{};
    GetWindowRect(handle, &area);
    std::printf("%s, %s\n", when, GetForegroundWindow() == handle ? "in front" : "not in front");
    printColors("top", area, 50, {400, 480, 820, 900});
    const auto menu = controls::part<xaml::Controls::SplitButton>(window.face().content(), L"New");
    menu.Flyout().ShowAt(menu);
    pass(window, 500);
    printColors("menu of New, its edge", area, 110, {12, 14, 150});
    menu.Flyout().Hide();
    pass(window, 400);
}

// Another window of this process that is in front for a moment.
void letOtherBeFirst(draw::DrawWindow& window, bool onThisThread) {
    const HWND handle = window.window().window();
    const auto make = [] {
        return CreateWindowExW(WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    };
    if (onThisThread) {
        const HWND other = make();
        SetActiveWindow(other);
        SetActiveWindow(handle);
        DestroyWindow(other);
        return;
    }
    std::jthread([&] {
        const HWND other = make();
        ShowWindow(other, SW_SHOWNA);
        SetForegroundWindow(other);
        MSG message;
        for (const ULONGLONG end = GetTickCount64() + 200; GetTickCount64() < end; Sleep(5)) {
            while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
                DispatchMessageW(&message);
            }
        }
        SetForegroundWindow(handle);
        DestroyWindow(other);
    }).detach();
    pass(window, 400);
}

void sayItAgain(HWND window) {
    SendMessageW(window, WM_ACTIVATE, WA_INACTIVE, 0);
    SendMessageW(window, WM_ACTIVATE, WA_ACTIVE, 0);
}

// Windows has a function for what lies behind a window, but tells nobody about it.
void askForGround(HWND window) {
    struct Accent {
        int state;
        DWORD flags;
        DWORD color;
        DWORD animation;
    };
    struct Attribute {
        DWORD which;
        void* data;
        SIZE_T size;
    };
    using Set = BOOL(WINAPI*)(HWND, Attribute*);
    Accent accent{.state = 5, .flags = 0, .color = 0, .animation = 0};
    Attribute attribute{.which = 19, .data = &accent, .size = sizeof accent};
    const auto set = reinterpret_cast<Set>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetWindowCompositionAttribute")));
    std::printf("  Windows says %d\n", set && set(window, &attribute) ? 1 : 0);
}

void tryIt(draw::DrawWindow& window, const std::wstring& what) {
    const HWND handle = window.window().window();
    const HWND island = FindWindowExW(handle, nullptr, L"Windows.UI.Composition.DesktopWindowContentBridge", nullptr);
    if (what == L"focus") {
        SetFocus(handle);  // it gives it on to the controls
        SetFocus(nullptr);
        SetFocus(island);
    } else if (what == L"active") {
        letOtherBeFirst(window, true);
    } else if (what == L"front") {
        letOtherBeFirst(window, false);
    } else if (what == L"message") {
        sayItAgain(handle);
    } else if (what == L"island") {
        sayItAgain(island);
    } else if (what == L"core") {
        HWND core = nullptr;
        const auto inside = winrt::Windows::UI::Core::CoreWindow::GetForCurrentThread();
        if (inside && SUCCEEDED(inside.as<ICoreWindowInterop>()->get_WindowHandle(&core))) {
            sayItAgain(core);
        } else {
            std::puts("  there is none");
        }
    } else if (what == L"accent") {
        askForGround(handle);
    }
    pass(window, 800);
}

void show(const std::filesystem::path& folder, const std::wstring& start, const std::wstring& what) {
    const HWND before = GetForegroundWindow();
    draw::DrawWindow window(sample(start == L"easy" ? draw::Mode::Easy : draw::Mode::Pro));
    const HWND handle = window.window().window();
    SetWindowPos(handle, nullptr, 200, 100, 1214, 807, SWP_NOZORDER | SWP_NOACTIVATE);
    const probe::PlainGround ground({150, 60, 1480, 980});
    window.window().show();
    SetWindowPos(handle, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    pass(window, 800);
    if (start != L"easy") {
        window.run(draw::Command::EasyMode);
        pass(window, 800);
    }
    look(window, "as it comes");
    tryIt(window, what);
    look(window, "after it");
    RECT area{};
    GetWindowRect(handle, &area);
    InflateRect(&area, -9, -9);
    probe::saveScreenArea(area, (folder / (L"see-through " + start + L" " + what + L".png")).c_str());
    SetForegroundWindow(before);
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc != 4) {
        std::fputs("SeeThrough <folder> easy|pro none|focus|active|front|message|island|core|accent\n", stderr);
        return 2;
    }
    LASTINPUTINFO info{.cbSize = sizeof info, .dwTime = 0};
    GetLastInputInfo(&info);
    if (GetTickCount() - info.dwTime < 180'000) {
        std::puts("someone is using the PC, so nothing is shown");
        return 3;
    }
    int code = 0;
    const controls::Controls controls;
    try {
        probe::requireVisibleDesktop();
        std::printf("%ls %ls\n", argv[2], argv[3]);
        show(argv[1], argv[2], argv[3]);
    } catch (const winrt::hresult_error& error) {
        std::printf("0x%08X %ls\n", static_cast<unsigned>(error.code().value), error.message().c_str());
        code = 1;
    } catch (const std::exception& error) {
        std::printf("%s\n", error.what());
        code = 1;
    }
    RegDeleteTreeW(HKEY_CURRENT_USER, Registry);
    controls::Controls::endProcess(code);
}

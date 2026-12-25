// Which kinds of pin windows Windows shows on every desktop, and which only on theirs.
#define NOMINMAX
#include <windows.h>
#include <dwmapi.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <wrl/client.h>
#include <cstdio>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace {

struct Pin {
    const char* what;
    HWND window;
};

void rest(DWORD ms) {
    const ULONGLONG end = GetTickCount64() + ms;
    for (MSG m; GetTickCount64() < end; Sleep(5)) {
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
            DispatchMessageW(&m);
        }
    }
}

void press(std::vector<WORD> keys) {
    for (const WORD key : keys) {
        keybd_event(static_cast<BYTE>(key), 0, 0, 0);
    }
    for (auto key = keys.rbegin(); key != keys.rend(); ++key) {
        keybd_event(static_cast<BYTE>(*key), 0, KEYEVENTF_KEYUP, 0);
    }
}

HWND make(DWORD more, HWND owner, int place) {
    const HWND window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOREDIRECTIONBITMAP | more, L"Pin", L"Pin", WS_POPUP, 100 + 60 * place, 300, 50, 50, owner, nullptr, GetModuleHandleW(nullptr), nullptr);
    ShowWindow(window, SW_SHOWNOACTIVATE);
    return window;
}

void setTool(HWND window, bool tool) {
    const LONG_PTR style = GetWindowLongPtrW(window, GWL_EXSTYLE);
    ShowWindow(window, SW_HIDE);
    SetWindowLongPtrW(window, GWL_EXSTYLE, tool ? style | WS_EX_TOOLWINDOW : style & ~static_cast<LONG_PTR>(WS_EX_TOOLWINDOW));
    ShowWindow(window, SW_SHOWNOACTIVATE);
}

void say(const char* where, const std::vector<Pin>& pins, IVirtualDesktopManager* desktops) {
    std::printf("---- %s\n", where);
    for (const Pin& pin : pins) {
        DWORD cloaked = 0;
        DwmGetWindowAttribute(pin.window, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
        BOOL here = -1;
        const HRESULT asked = desktops->IsWindowOnCurrentVirtualDesktop(pin.window, &here);
        GUID id{};
        const HRESULT known = desktops->GetWindowDesktopId(pin.window, &id);
        std::printf("  %-62s %s  is on this desktop: %d (%08lX), desktop %08lX-%04X (%08lX)\n", pin.what, cloaked ? "hidden" : "SHOWN ", here,
                    static_cast<unsigned long>(asked), id.Data1, id.Data2, static_cast<unsigned long>(known));
    }
}

}  // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    (void)CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ComPtr<IVirtualDesktopManager> desktops;
    if (FAILED(CoCreateInstance(CLSID_VirtualDesktopManager, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&desktops)))) {
        std::printf("no IVirtualDesktopManager\n");
        return 1;
    }
    WNDCLASSW kind{};
    kind.lpfnWndProc = DefWindowProcW;
    kind.hInstance = GetModuleHandleW(nullptr);
    kind.lpszClassName = L"Pin";
    RegisterClassW(&kind);
    const auto hidden = [] { return CreateWindowExW(0, L"Pin", L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr); };
    ShellExecuteW(nullptr, L"open", L"C:\\Windows\\Web", nullptr, nullptr, SW_SHOWNORMAL);
    rest(5000);
    const HWND folder = FindWindowW(L"CabinetWClass", nullptr);

    std::vector<Pin> pins{{"a folder, for comparison", folder}};
    int place = 0;
    const auto add = [&](const char* what, HWND window) { pins.push_back({what, window}); };
    add("1 tool window with a hidden owner (every desktop)", make(WS_EX_TOOLWINDOW, hidden(), place++));
    add("2 no tool window, with a hidden owner", make(0, hidden(), place++));
    const HWND switched = make(WS_EX_TOOLWINDOW, hidden(), place++);
    rest(500);
    setTool(switched, false);
    add("3 tool window made into 2 (what the switch does)", switched);
    add("4 no tool window, no owner", make(0, nullptr, place++));
    add("5 no tool window, no owner, not to be activated", make(WS_EX_NOACTIVATE, nullptr, place++));
    const HWND freed = make(WS_EX_TOOLWINDOW, hidden(), place++);
    rest(500);
    ShowWindow(freed, SW_HIDE);
    SetWindowLongPtrW(freed, GWLP_HWNDPARENT, 0);
    setTool(freed, false);
    add("6 tool window made into 4", freed);
    const HWND moved = make(0, hidden(), place++);
    const HWND movedTool = make(WS_EX_TOOLWINDOW, hidden(), place++);
    const HWND movedFree = make(WS_EX_TOOLWINDOW, nullptr, place++);
    rest(1000);
    GUID here{};
    desktops->GetWindowDesktopId(folder, &here);
    std::printf("moved to this desktop: like 2 %08lX, like 1 %08lX, a tool window without an owner %08lX\n",
                static_cast<unsigned long>(desktops->MoveWindowToDesktop(moved, here)), static_cast<unsigned long>(desktops->MoveWindowToDesktop(movedTool, here)),
                static_cast<unsigned long>(desktops->MoveWindowToDesktop(movedFree, here)));
    add("7 like 2, moved to this desktop by IVirtualDesktopManager", moved);
    add("8 like 1, moved to this desktop by IVirtualDesktopManager", movedTool);
    add("9 tool window, no owner, moved likewise", movedFree);
    const HWND owner = CreateWindowExW(WS_EX_NOACTIVATE, L"Pin", L"", WS_POPUP, -100, -100, 1, 1, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    ShowWindow(owner, SW_SHOWNOACTIVATE);
    add("10 no tool window, its owner shows, one pixel off the screen", make(0, owner, place++));
    // For topmost ones by themselves
    const HWND low = make(0, hidden(), place++);
    SetWindowPos(low, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    add("11 like 2, not topmost", low);
    // As the app has it: the hidden owner is a tool window itself.
    const auto hiddenTool = [] { return CreateWindowExW(WS_EX_TOOLWINDOW, L"Pin", L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr); };
    add("12 no tool window, with a hidden owner that is one", make(0, hiddenTool(), place++));
    const HWND asApp = make(WS_EX_TOOLWINDOW, hiddenTool(), place++);
    const HWND ownerToo = hiddenTool();
    const HWND both = make(WS_EX_TOOLWINDOW, ownerToo, place++);
    rest(500);
    setTool(asApp, false);
    add("13 made from a tool window into 12", asApp);
    SetWindowLongPtrW(ownerToo, GWL_EXSTYLE, 0);
    setTool(both, false);
    add("14 like 13, and the owner is none any more either", both);
    rest(1000);
    say("the first desktop", pins, desktops.Get());
    press({VK_LWIN, VK_LCONTROL, 'D'});
    rest(3000);
    say("another desktop", pins, desktops.Get());
    setTool(pins[1].window, false);
    setTool(pins[1].window, true);
    press({VK_LWIN, VK_LCONTROL, VK_F4});
    rest(3000);
    say("the first desktop again", pins, desktops.Get());
    PostMessageW(folder, WM_CLOSE, 0, 0);
    return 0;
}

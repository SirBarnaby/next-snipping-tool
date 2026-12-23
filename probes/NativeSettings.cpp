// Can the settings window use Windows' own Windows 10 controls (XAML Islands)
// in a plain C++ program, and what do they cost?
//
// Opens a sample settings window for a few seconds without taking focus, times
// it, reads the memory it uses and closes it again.
//
//   NativeSettings [picture.png] [light|dark]

#include <windows.h>
#include <dwmapi.h>
#include <psapi.h>
#include <unknwn.h>

#undef GetCurrentTime  // a macro in windows.h, a method in Windows.UI.Xaml

#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.UI.Text.h>
#include <winrt/Windows.UI.Xaml.Controls.Primitives.h>
#include <winrt/Windows.UI.Xaml.Controls.h>
#include <winrt/Windows.UI.Xaml.Hosting.h>
#include <winrt/Windows.UI.Xaml.Media.h>
#include <winrt/Windows.UI.Xaml.h>

#include <windows.ui.xaml.hosting.desktopwindowxamlsource.h>

#include "Picture.h"

#include <cwchar>

namespace xaml = winrt::Windows::UI::Xaml;
namespace controls = winrt::Windows::UI::Xaml::Controls;
using probe::ticks;
using probe::toMs;

namespace {

double processAgeMs() {
    FILETIME created{};
    FILETIME unused{};
    GetProcessTimes(GetCurrentProcess(), &created, &unused, &unused, &unused);
    FILETIME now{};
    GetSystemTimePreciseAsFileTime(&now);
    const auto value = [](FILETIME time) {
        return static_cast<std::int64_t>(static_cast<std::uint64_t>(time.dwHighDateTime) << 32 | time.dwLowDateTime);
    };
    return static_cast<double>(value(now) - value(created)) / 10000.0;
}

double privateMb() {
    PROCESS_MEMORY_COUNTERS_EX counters{};
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof counters);
    return static_cast<double>(counters.PrivateUsage) / (1024.0 * 1024.0);
}

controls::NavigationViewItem page(const wchar_t* name, wchar_t glyph) {
    controls::NavigationViewItem item;
    controls::FontIcon icon;
    icon.FontFamily(xaml::Media::FontFamily(L"Segoe MDL2 Assets"));
    icon.Glyph(winrt::hstring(&glyph, 1));
    item.Icon(icon);
    item.Content(winrt::box_value(name));
    return item;
}

controls::TextBlock text(const wchar_t* words, double size, bool light = false) {
    controls::TextBlock block;
    block.Text(words);
    block.FontSize(size);
    if (light) {
        block.FontWeight(winrt::Windows::UI::Text::FontWeights::Light());
    }
    return block;
}

controls::ToggleSwitch toggle(const wchar_t* name, bool on) {
    controls::ToggleSwitch result;
    result.Header(winrt::box_value(name));
    result.IsOn(on);
    return result;
}

xaml::UIElement sample() {
    controls::StackPanel panel;
    panel.Margin({24, 19, 24, 24});
    panel.Spacing(16);
    panel.Children().Append(text(L"General", 28, true));
    panel.Children().Append(toggle(L"Start when I sign in", true));
    panel.Children().Append(text(L"Look", 20));
    for (const wchar_t* name : {L"Like Windows", L"With extras", L"Custom"}) {
        controls::RadioButton choice;
        choice.Content(winrt::box_value(name));
        choice.GroupName(L"Look");
        choice.IsChecked(std::wcscmp(name, L"With extras") == 0);
        panel.Children().Append(choice);
    }
    panel.Children().Append(text(L"Toolbar buttons", 20));
    panel.Children().Append(toggle(L"Delay", true));
    panel.Children().Append(toggle(L"Record a GIF", false));
    controls::ComboBox time;
    time.Header(winrt::box_value(L"Show preview for"));
    for (const wchar_t* name : {L"5 seconds", L"10 seconds", L"30 seconds"}) {
        time.Items().Append(winrt::box_value(name));
    }
    time.SelectedIndex(1);
    time.MinWidth(200);
    panel.Children().Append(time);

    controls::NavigationView view;
    view.PaneDisplayMode(controls::NavigationViewPaneDisplayMode::Left);
    view.IsBackButtonVisible(controls::NavigationViewBackButtonVisible::Collapsed);
    view.IsPaneToggleButtonVisible(false);
    view.IsSettingsVisible(false);
    view.OpenPaneLength(280);
    view.MenuItems().Append(page(L"General", L'\xE713'));
    view.MenuItems().Append(page(L"Folders", L'\xE8B7'));
    view.MenuItems().Append(page(L"Crosshair panel", L'\xE7C9'));
    view.MenuItems().Append(page(L"Preview", L'\xE8A7'));
    view.MenuItems().Append(page(L"Pins", L'\xE718'));
    view.MenuItems().Append(page(L"GIF", L'\xF4A9'));
    view.MenuItems().Append(page(L"Shortcuts", L'\xE765'));
    view.MenuItems().Append(page(L"About", L'\xE946'));
    view.SelectedItem(view.MenuItems().GetAt(0));
    controls::ScrollViewer scroll;
    scroll.Content(panel);
    view.Content(scroll);
    return view;
}

HWND createFrame() {
    WNDCLASSW description{};
    description.lpfnWndProc = DefWindowProcW;
    description.hInstance = GetModuleHandleW(nullptr);
    description.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    description.lpszClassName = L"ProbeNativeSettings";
    RegisterClassW(&description);
    HWND window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, description.lpszClassName, L"Snipping settings",
                                  WS_OVERLAPPEDWINDOW, 200, 120, 1120, 740, nullptr, nullptr, description.hInstance,
                                  nullptr);
    if (!window) {
        throw std::runtime_error("CreateWindowEx failed");
    }
    return window;
}

void run(const wchar_t* picture, xaml::ElementTheme theme) {
    std::printf("process start to main: %.0f ms, private memory %.1f MB\n", processAgeMs(), privateMb());
    const auto start = ticks();
    const auto manager = xaml::Hosting::WindowsXamlManager::InitializeForCurrentThread();
    std::printf("controls ready: %.0f ms\n", toMs(ticks() - start));

    HWND frame = createFrame();
    {
        xaml::Hosting::DesktopWindowXamlSource source;
        const auto native = source.as<IDesktopWindowXamlSourceNative2>();
        winrt::check_hresult(native->AttachToWindow(frame));
        HWND island = nullptr;
        winrt::check_hresult(native->get_WindowHandle(&island));
        RECT client{};
        GetClientRect(frame, &client);
        SetWindowPos(island, nullptr, 0, 0, client.right, client.bottom, SWP_SHOWWINDOW | SWP_NOZORDER | SWP_NOACTIVATE);

        const auto content = sample().as<xaml::FrameworkElement>();
        content.RequestedTheme(theme);
        double loaded = 0;
        content.Loaded([&](auto&&, auto&&) { loaded = toMs(ticks() - start); });
        source.Content(content);
        ShowWindow(frame, SW_SHOWNOACTIVATE);

        bool pictured = false;
        MSG message;
        while (toMs(ticks() - start) < 4000) {
            while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
                BOOL handled = FALSE;
                winrt::check_hresult(native->PreTranslateMessage(&message, &handled));
                if (!handled) {
                    TranslateMessage(&message);
                    DispatchMessageW(&message);
                }
            }
            if (!pictured && picture && toMs(ticks() - start) > 2500) {
                RECT bounds{};
                DwmGetWindowAttribute(frame, DWMWA_EXTENDED_FRAME_BOUNDS, &bounds, sizeof bounds);
                probe::saveScreenArea(bounds, picture);
                pictured = true;
            }
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 20, QS_ALLINPUT);
        }
        std::printf("first page on screen: %.0f ms after main (0 means never)\n", loaded);
        std::printf("follows the choice for apps: %s\n",
                    content.ActualTheme() == xaml::ElementTheme::Dark ? "dark" : "light");
        std::printf("private memory while open: %.1f MB\n", privateMb());
        source.Close();
    }
    DestroyWindow(frame);
    MSG message;
    for (const auto closed = ticks(); toMs(ticks() - closed) < 500;) {
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            DispatchMessageW(&message);
        }
        Sleep(10);
    }
    std::printf("private memory once closed: %.1f MB\n", privateMb());
    manager.Close();
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    try {
        winrt::init_apartment(winrt::apartment_type::single_threaded);
        const bool dark = argc > 2 && std::wcscmp(argv[2], L"dark") == 0;
        const bool light = argc > 2 && std::wcscmp(argv[2], L"light") == 0;
        run(argc > 1 ? argv[1] : nullptr, dark    ? xaml::ElementTheme::Dark
                                          : light ? xaml::ElementTheme::Light
                                                  : xaml::ElementTheme::Default);
    } catch (const winrt::hresult_error& error) {
        std::fprintf(stderr, "0x%08X %ls\n", static_cast<unsigned>(error.code().value), error.message().c_str());
        return 1;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    std::puts("closed cleanly");
    return 0;
}

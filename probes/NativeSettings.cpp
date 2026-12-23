// A sample settings page in the window that settings and the GIF editor share: how long it
// takes, how much memory it needs and what it looks like.
//
//   NativeSettings <picture.png> [dark] [seen]
//
// Normally nothing reaches the screen and the controls draw themselves into the picture. With
// "seen" the window shows for four seconds and the picture is taken from the screen, with its
// frame and whatever shines through.

#include "controls/ControlsWindow.h"

#include "Picture.h"

#include <dwmapi.h>
#include <psapi.h>

#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.UI.Xaml.Media.Imaging.h>

#include <algorithm>
#include <cstring>
#include <cwchar>

using namespace snip::controls;
using probe::ticks;
using probe::toMs;

namespace {

double privateMb() {
    PROCESS_MEMORY_COUNTERS_EX counters{};
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof counters);
    return static_cast<double>(counters.PrivateUsage) / (1024.0 * 1024.0);
}

xaml::Controls::NavigationViewItem page(const wchar_t* name, wchar_t glyph) {
    xaml::Controls::NavigationViewItem item;
    xaml::Controls::FontIcon icon;
    icon.FontFamily(xaml::Media::FontFamily(L"Segoe MDL2 Assets"));
    icon.Glyph(winrt::hstring(&glyph, 1));
    item.Icon(icon);
    item.Content(winrt::box_value(name));
    return item;
}

xaml::Controls::TextBlock text(const wchar_t* words, double size, bool light = false) {
    xaml::Controls::TextBlock block;
    block.Text(words);
    block.FontSize(size);
    if (light) {
        block.FontWeight(winrt::Windows::UI::Text::FontWeights::Light());
    }
    return block;
}

xaml::Controls::ToggleSwitch toggle(const wchar_t* name, bool on) {
    xaml::Controls::ToggleSwitch result;
    result.Header(winrt::box_value(name));
    result.IsOn(on);
    return result;
}

xaml::UIElement sample() {
    xaml::Controls::StackPanel panel;
    panel.Margin({24, 19, 24, 24});
    panel.Spacing(16);
    panel.Children().Append(text(L"General", 28, true));
    panel.Children().Append(toggle(L"Start when I sign in", true));
    panel.Children().Append(text(L"Look", 20));
    for (const wchar_t* name : {L"Like Windows", L"With extras", L"Custom"}) {
        xaml::Controls::RadioButton choice;
        choice.Content(winrt::box_value(name));
        choice.GroupName(L"Look");
        choice.IsChecked(std::wcscmp(name, L"With extras") == 0);
        panel.Children().Append(choice);
    }
    panel.Children().Append(text(L"Toolbar buttons", 20));
    panel.Children().Append(toggle(L"Delay", true));
    panel.Children().Append(toggle(L"Record a GIF", false));
    xaml::Controls::ComboBox time;
    time.Header(winrt::box_value(L"Show preview for"));
    for (const wchar_t* name : {L"5 seconds", L"10 seconds", L"30 seconds"}) {
        time.Items().Append(winrt::box_value(name));
    }
    time.SelectedIndex(1);
    time.MinWidth(200);
    panel.Children().Append(time);

    xaml::Controls::NavigationView view;
    view.PaneDisplayMode(xaml::Controls::NavigationViewPaneDisplayMode::Left);
    view.IsBackButtonVisible(xaml::Controls::NavigationViewBackButtonVisible::Collapsed);
    view.IsPaneToggleButtonVisible(false);
    view.IsSettingsVisible(false);
    view.OpenPaneLength(280);
    view.MenuItems().Append(page(L"General", L'\xE713'));
    view.MenuItems().Append(page(L"Folders", L'\xF12B'));
    view.MenuItems().Append(page(L"Crosshair panel", L'\xE7C9'));
    view.MenuItems().Append(page(L"Preview", L'\xE8A7'));
    view.MenuItems().Append(page(L"Pins", L'\xE718'));
    view.MenuItems().Append(page(L"GIF", L'\xF4A9'));
    view.MenuItems().Append(page(L"Shortcuts", L'\xE765'));
    view.MenuItems().Append(page(L"About", L'\xE946'));
    view.SelectedItem(view.MenuItems().GetAt(0));
    xaml::Controls::ScrollViewer scroll;
    scroll.Content(panel);
    view.Content(scroll);
    return view;
}

// The window has to go on meanwhile, because the controls do their work on this thread.
template <typename Operation>
void waitFor(ControlsWindow& window, const Operation& operation) {
    const auto start = ticks();
    while (operation.Status() == winrt::Windows::Foundation::AsyncStatus::Started && window.step(20)) {
        if (toMs(ticks() - start) > 5000) {
            throw std::runtime_error("the controls don't draw themselves, as when the display is off");
        }
    }
}

void savePicture(ControlsWindow& window, const wchar_t* path) {
    xaml::Media::Imaging::RenderTargetBitmap bitmap;
    const auto drawing = bitmap.RenderAsync(window.root());
    waitFor(window, drawing);
    drawing.GetResults();
    const auto reading = bitmap.GetPixelsAsync();
    waitFor(window, reading);
    const auto pixels = reading.GetResults();
    const auto width = static_cast<UINT>(bitmap.PixelWidth());
    const auto height = static_cast<UINT>(bitmap.PixelHeight());
    std::printf("picture: %u x %u\n", width, height);
    const auto factory = probe::pictureFactory();
    probe::ComPtr<IWICBitmap> picture;
    probe::require(factory->CreateBitmapFromMemory(width, height, GUID_WICPixelFormat32bppPBGRA, width * 4,
                                                   pixels.Length(), pixels.data(), &picture),
                   "WIC bitmap");
    probe::savePng(*factory.Get(), *picture.Get(), path);
}

void run(const wchar_t* path, bool dark, bool seen) {
    const auto start = ticks();
    const Controls windowsControls;
    ControlsWindow window({.title = L"Snipping settings", .unseen = !seen});
    const auto content = sample().as<xaml::FrameworkElement>();
    double loaded = -1;
    content.Loaded([&](auto&&, auto&&) { loaded = toMs(ticks() - start); });
    window.setContent(content);
    if (dark) {
        window.root().RequestedTheme(xaml::ElementTheme::Dark);
    }
    window.show();
    while (toMs(ticks() - start) < (seen ? 4000 : 1500) && window.step(20)) {
    }
    std::printf("first page: %.0f ms, private memory: %.1f MB\n", loaded, privateMb());
    if (seen) {
        RECT bounds{};
        DwmGetWindowAttribute(window.window(), DWMWA_EXTENDED_FRAME_BOUNDS, &bounds, sizeof bounds);
        probe::saveScreenArea(bounds, path);
    } else {
        savePicture(window, path);
    }
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) {
        std::fputs("NativeSettings <picture.png> [dark] [seen]\n", stderr);
        return 2;
    }
    const auto isGiven = [&](const wchar_t* word) {
        return std::any_of(argv + 2, argv + argc, [&](const wchar_t* given) { return std::wcscmp(given, word) == 0; });
    };
    try {
        run(argv[1], isGiven(L"dark"), isGiven(L"seen"));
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

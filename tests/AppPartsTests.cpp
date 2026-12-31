// The parts of the main program that need Windows but show nothing.

#include "Check.h"
#include "OnWindows.h"
#include "Printed.h"
#include "app/Inbox.h"
#include "app/Menu.h"
#include "app/Shell.h"
#include "app/Shortcuts.h"
#include "app/SmallPictures.h"
#include "app/TrayIcon.h"
#include "keys/HotKey.h"

#include <objbase.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <optional>
#include <string>
#include <stdexcept>
#include <thread>
#include <vector>

using namespace snip;
using namespace snip::app;

namespace {

template <typename Holds>
bool waitFor(Holds holds) {
    return test::waitFor(holds, test::handleMessages);
}

void doesWorkInOrder() {
    Inbox inbox;
    const DWORD here = GetCurrentThreadId();
    std::vector<int> done;
    bool alwaysHere = true;
    std::thread other([&] {
        for (int i = 0; i < 500; ++i) {
            inbox.add([&, i] {
                alwaysHere = alwaysHere && GetCurrentThreadId() == here;
                done.push_back(i);
                if (i == 100) {
                    throw std::runtime_error("one that fails");
                }
                if (i == 200) {
                    inbox.add([&] { done.push_back(1000); });  // work may bring more work
                }
            });
        }
    });
    CHECK(waitFor([&] { return done.size() == 501; }));
    other.join();
    CHECK(alwaysHere);
    std::erase(done, 1000);
    CHECK(done.size() == 500 && std::ranges::is_sorted(done));
}

std::vector<std::uint32_t> pixelsOf(HICON icon, int size) {
    ICONINFO info{};
    CHECK(GetIconInfo(icon, &info));
    std::vector<std::uint32_t> pixels(static_cast<std::size_t>(size) * static_cast<std::size_t>(size));
    BITMAPINFO format{};
    format.bmiHeader = {sizeof(BITMAPINFOHEADER), size, -size, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    HDC memory = CreateCompatibleDC(nullptr);
    CHECK(GetDIBits(memory, info.hbmColor, 0, static_cast<UINT>(size), pixels.data(), &format, DIB_RGB_COLORS) == size);
    DeleteDC(memory);
    DeleteObject(info.hbmColor);
    DeleteObject(info.hbmMask);
    return pixels;
}

void drawsTheIcon() {
    WindowsLook look;
    look.windows = look::Dark;
    look.accent = look::rgb(0x0078D7);
    for (const int size : {16, 20, 24, 32, 48}) {
        const auto plain = pixelsOf(drawTrayIcon(size, look, false).get(), size);
        const auto marked = pixelsOf(drawTrayIcon(size, look, true).get(), size);
        const auto seen = std::ranges::count_if(plain, [](std::uint32_t pixel) { return pixel >> 24 > 128; });
        CHECK(seen > size);                                        // there is something
        CHECK(seen < static_cast<std::ptrdiff_t>(plain.size()) / 2);  // and it is lines, not a block
        CHECK(marked.back() == 0xFF0078D7u && plain.back() != marked.back());
        CHECK(plain.front() >> 24 == marked.front() >> 24);
    }
    look.windows = look::Light;
    const auto onLight = pixelsOf(drawTrayIcon(32, look, false).get(), 32);
    CHECK(std::ranges::any_of(onLight, [](std::uint32_t pixel) { return pixel == 0xFF000000u; }));
}

void keepsTheAmpersand() {
    CHECK(menuWords(L"R&D") == L"R&&D");
    CHECK(menuWords(L"Client work") == L"Client work");
}

void hearsAShortcut() {
    // Only one program on the PC can have it, so tests that run at the same time take turns.
    const Handle turn(CreateMutexW(nullptr, FALSE, L"Local\\SnippingTestHotKey"));
    WaitForSingleObject(turn.get(), 20000);
    // A key that no keyboard has, so nobody misses it while this runs.
    constexpr Shortcut Keys{.key = key::F24, .ctrl = true, .alt = true, .shift = true};
    int pressed = 0;
    {
        const keys::HotKey first(Keys, [&] { ++pressed; });
        CHECK(first.isOurs());
        SendMessageW(first.window(), WM_HOTKEY, 1, 0);
        CHECK(pressed == 1);
        const keys::HotKey second(Keys, [&] { pressed += 100; });
        CHECK(!second.isOurs());  // as if another app had it
    }
    CHECK(keys::HotKey(Keys, [] {}).isOurs());  // given back
    CHECK(pressed == 1);

    // The app's own ones follow the settings.
    const test::OwnKey registry(L"Shortcuts");
    const SettingsStore store(registry.name());
    app::Shortcuts shortcuts({{&Settings::pinKeys, [&] { ++pressed; }}}, registry.name());
    Settings settings;
    settings.pinKeys = Keys;
    shortcuts.use(settings);
    CHECK(!keys::isFree(Keys) && !store.isTaken(&Settings::pinKeys));
    settings.pinKeys.isOn = false;
    shortcuts.use(settings);
    CHECK(keys::isFree(Keys));
    {
        const keys::HotKey another(Keys, [] {});
        settings.pinKeys.isOn = true;
        shortcuts.use(settings);
        CHECK(store.isTaken(&Settings::pinKeys));  // the settings window says so
    }
    shortcuts.use(settings);  // for example after unlocking the PC
    CHECK(!keys::isFree(Keys) && !store.isTaken(&Settings::pinKeys));
    ReleaseMutex(turn.get());
}

void opensAMenuInAMenu() {
    const auto white = [](std::uint32_t width, std::uint32_t height) {
        Image image(width, height);
        std::ranges::fill(image.pixels(), std::byte{0xFF});
        return std::make_shared<const Image>(std::move(image));
    };
    const std::vector<MenuLine> lines{{.words = L"New snip"},
                                      {.words = L"Recent snips", .startsGroup = true},
                                      {.words = L"9:15 PM", .isInside = true, .picture = white(128, 80)},
                                      {.words = L"9:02 PM", .isInside = true, .picture = white(20, 80)},
                                      {.words = L"9:01 PM", .isInside = true},
                                      {.words = L"Settings", .isChosen = true}};
    for (const UINT dpi : {96u, 144u}) {
        const Menu made = makeMenu(lines, dpi);
        HMENU const menu = made.menu.get();
        CHECK(GetMenuItemCount(menu) == 4);  // with the line between them
        HMENU const inside = GetSubMenu(menu, 2);
        CHECK(inside && GetMenuItemCount(inside) == 3 && GetMenuItemID(inside, 0) == 3 && GetMenuItemID(inside, 2) == 5);
        CHECK(GetMenuItemID(menu, 0) == 1 && GetMenuItemID(menu, 3) == 6 && (GetMenuState(menu, 6, MF_BYCOMMAND) & MF_CHECKED) != 0);
        CHECK(made.pictures.size() == 2);
        MENUITEMINFOW item{};
        item.cbSize = sizeof item;
        item.fMask = MIIM_BITMAP;
        CHECK(GetMenuItemInfoW(inside, 4, FALSE, &item) && item.hbmpItem == made.pictures[1].get());
        DIBSECTION picture{};
        CHECK(GetObjectW(item.hbmpItem, sizeof picture, &picture) == sizeof picture);
        const int width = MulDiv(64, static_cast<int>(dpi), 96);
        const int height = MulDiv(40, static_cast<int>(dpi), 96);
        CHECK(picture.dsBm.bmWidth == width && picture.dsBm.bmHeight == height);
        const auto at = [&](int x, int y) { return static_cast<const std::uint32_t*>(picture.dsBm.bmBits)[y * width + x]; };
        CHECK(at(0, height / 2) == 0 && at(width - 1, height / 2) == 0);  // it is narrow, and stands in the middle
        CHECK(at(width / 2, height / 2) == 0xFFFFFFFFu);
        CHECK((at(width / 2, 0) & 0xFF) < 0xE0);  // its edge can be seen on a white menu
    }
}

// On a desktop of its own that nobody ever sees. No window is in front there, as when the program below
// the snip view has the keyboard.
void choosesFromAMenuWithoutBeingInFront() {
    const std::vector<MenuLine> lines{{.words = L"Snip in 3 seconds"}, {.words = L"Snip in 5 seconds"}, {.words = L"Snip in 10 seconds"}};
    std::thread([&] {
        HDESK const desk = CreateDesktopW((L"SnippingTest" + std::to_wstring(GetCurrentProcessId())).c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
        if (!desk || !SetThreadDesktop(desk)) {
            CHECK(false);
            return;
        }
        HWND const owner = CreateWindowExW(WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP | WS_VISIBLE, 0, 0, 800, 600, nullptr, nullptr, nullptr, nullptr);
        const auto shades = [&](bool isDark, std::initializer_list<WPARAM> keys, std::optional<std::size_t> wanted) {
            int brightness = -1;
            std::thread person([&] {
                SetThreadDesktop(desk);
                HWND menu = nullptr;
                // Windows keeps one more of them that is hidden.
                const auto isOpen = [&] {
                    while ((menu = FindWindowExW(nullptr, menu, L"#32768", nullptr)) != nullptr && !IsWindowVisible(menu)) {
                    }
                    return menu != nullptr;
                };
                CHECK(test::waitFor(isOpen, test::sleepBriefly));
                Sleep(100);
                const Image picture = test::printed(menu);
                brightness = static_cast<int>(test::pixelOf(picture, static_cast<int>(picture.width()) - 8, static_cast<int>(picture.height()) / 2) & 0xFF);
                for (const WPARAM key : keys) {
                    PostMessageW(owner, WM_KEYDOWN, key, 1);
                    Sleep(50);
                }
                if (!test::waitFor([&] { return !IsWindowVisible(menu); }, test::sleepBriefly, 5000)) {
                    PostMessageW(owner, WM_CANCELMODE, 0, 0);  // they were no use, and it would stay for good
                }
            });
            const auto chosen = showMenu(owner, {100, 100}, lines, {.isDark = isDark, .comesForward = false});
            person.join();
            CHECK(chosen == wanted);
            return brightness;
        };
        const int light = shades(false, {VK_DOWN, VK_DOWN, VK_RETURN}, 1);
        const int dark = shades(true, {VK_DOWN, VK_RETURN}, 0);
        const int again = shades(false, {VK_DOWN, VK_ESCAPE}, std::nullopt);
        std::printf("a light menu has the brightness %d, a dark one %d, and then a light one %d\n", light, dark, again);
        CHECK(readWindowsLook().highContrast || (light > 200 && dark < 80));
        CHECK(again == light);  // the next one is as it always was
        DestroyWindow(owner);
    }).join();
}

void makesSmallPictures() {
    Image wide(2560, 1440);
    std::ranges::fill(wide.pixels(), std::byte{0x80});
    const Image reduced = smallPicture(wide);
    CHECK(reduced.width() == 128 && reduced.height() == 72 && reduced.row(30)[40] == std::byte{0x80});
    CHECK(smallPicture(Image(3000, 2)).height() == 1 && smallPicture(Image(100, 60)).width() == 100);

    // A freeform snip keeps its shape: gray on the left, nothing on the right, and in between half of both.
    for (std::uint32_t y = 0; y < wide.height(); ++y) {
        const auto row = wide.row(y);
        for (std::size_t x = 0; x < wide.width(); ++x) {
            row[x * Image::BytesPerPixel + 3] = std::byte{0xFF};
        }
        std::ranges::fill(row.subspan(std::size_t{1290} * Image::BytesPerPixel), std::byte{0});
    }
    const Image shaped = smallPicture(wide);
    const auto at = [&](std::size_t x) { return shaped.row(30).subspan(x * Image::BytesPerPixel, Image::BytesPerPixel); };
    CHECK(shaped.width() == 128 && at(20)[0] == std::byte{0x80} && at(20)[3] == std::byte{0xFF} && at(100)[0] == std::byte{0} && at(100)[3] == std::byte{0});
    const int edge = std::to_integer<int>(at(64)[3]);
    CHECK(edge > 100 && edge < 160 && std::abs(std::to_integer<int>(at(64)[0]) - 0x80) <= 1);  // as light as the rest of it

    SmallPictures all;
    CHECK(!all.has(1) && !all.find(1));
    all.wait(std::chrono::milliseconds(0));
    for (SnipNumber snip = 1; snip <= 60; ++snip) {
        all.make(snip, [] { return std::make_shared<const Image>(200, 100); });
    }
    all.make(60, [] { return std::make_shared<const Image>(100, 200); });  // it was cropped
    all.make(61, []() -> std::shared_ptr<const Image> { return nullptr; });  // its file is no picture
    all.make(62, []() -> std::shared_ptr<const Image> { throw std::runtime_error("one that fails"); });
    all.wait(std::chrono::seconds(20));
    CHECK(all.find(59) && all.find(59)->width() == 128 && all.find(60) && all.find(60)->height() == 80);
    CHECK(all.has(61) && !all.find(61) && all.has(62) && !all.find(62));
    all.make(63, [] { return std::make_shared<const Image>(200, 100); });
    CHECK(!all.has(1) && all.has(60));  // a long series doesn't fill the memory
}

void closesWindowsOfWindows() {
    // As empty as one can be. It has no loop of its own, because Windows would show it then.
    struct {
        DLGTEMPLATE about{.style = WS_POPUP | WS_CAPTION | WS_SYSMENU, .dwExtendedStyle = 0, .cdit = 0, .x = 0, .y = 0, .cx = 10, .cy = 10};
        WORD menuClassAndTitle[3]{};
    } empty;
    const auto handle = [](HWND dialog, UINT message, WPARAM wide, LPARAM) -> INT_PTR {
        if (message == WM_COMMAND && LOWORD(wide) == IDCANCEL) {
            DestroyWindow(dialog);
        }
        return message == WM_COMMAND ? TRUE : FALSE;
    };
    HWND const dialog = CreateDialogIndirectParamW(GetModuleHandleW(nullptr), &empty.about, nullptr, handle, 0);
    CHECK(dialog && !IsWindowVisible(dialog));
    std::thread(cancelDialogs).join();
    CHECK(waitFor([&] { return !IsWindow(dialog); }));
}

}  // namespace

int main() {
    hearsAShortcut();
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) {
        return 1;
    }
    doesWorkInOrder();
    drawsTheIcon();
    keepsTheAmpersand();
    opensAMenuInAMenu();
    choosesFromAMenuWithoutBeingInFront();
    makesSmallPictures();
    closesWindowsOfWindows();
    return snip::test::checkResult();
}

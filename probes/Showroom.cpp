// Shows the app's own windows on the real screen, one after the other, and keeps a picture of each
// to judge them by eye. The pictures are of these windows alone, never of what else is open.
//
//   Showroom <folder> settings|draw|preview|pin|view [dark] [unseen] [large]
//
// One window with Windows' own controls for each process, as in the app.
//
// Starts only if nobody has touched the PC for three minutes, and takes everything away as soon as
// someone does. Presses no keys, moves no mouse, and leaves settings and the clipboard alone.
//
// `view` is the dimmed screen for choosing an area, over a made-up picture that fills the whole
// screen, so nothing of what is open can be seen or kept.
//
// Unseen, which works for settings, draw and view, nothing reaches the screen, and it can run while the PC
// is used. The windows then draw themselves into the pictures, without the title bar.

#include "ControlsPicture.h"
#include "Desktop.h"
#include "LargeText.h"
#include "Picture.h"

#include "controls/Parts.h"
#include "core/Saving.h"
#include "core/Settings.h"
#include "draw/DrawWindow.h"
#include "draw/ProFace.h"
#include "files/Png.h"
#include "settings/SettingsWindow.h"
#include "ui/PinWindow.h"
#include "ui/PreviewWindow.h"
#include "ui/Sample.h"
#include "view/SnipView.h"

#include <dwmapi.h>

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <optional>
#include <set>
#include <string>
#include <vector>

using namespace snip;
using controls::xaml::ElementTheme;

namespace {

constexpr wchar_t Registry[] = L"Software\\SnippingShowroom";

DWORD lastInput() {
    LASTINPUTINFO info{.cbSize = sizeof info, .dwTime = 0};
    GetLastInputInfo(&info);
    return info.dwTime;
}

struct SomeoneCame {};

class Alone {
public:
    explicit Alone(bool isUnseen) : isUnseen_(isUnseen), since_(lastInput()) {
        constexpr DWORD LongEnoughMs = 180'000;
        if (!isUnseen && GetTickCount() - since_ < LongEnoughMs) {
            throw SomeoneCame{};
        }
    }
    void check() const {
        if (!isUnseen_ && lastInput() != since_) {
            throw SomeoneCame{};
        }
    }

    [[nodiscard]] bool isUnseen() const { return isUnseen_; }

private:
    bool isUnseen_;
    DWORD since_;
};

void handleMessages() {
    MsgWaitForMultipleObjects(0, nullptr, FALSE, 20, QS_ALLINPUT);
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
}

template <typename Step>
void wait(const Alone& alone, DWORD ms, Step step) {
    for (const ULONGLONG end = GetTickCount64() + ms; GetTickCount64() < end;) {
        alone.check();
        step();
    }
}
void wait(const Alone& alone, DWORD ms) {
    wait(alone, ms, handleMessages);
}

// Whether nothing but this window and its menus is to be seen in that area.
bool isAllOurs(HWND window, const RECT& area) {
    DWORD affinity = WDA_NONE;
    GetWindowDisplayAffinity(window, &affinity);
    if (affinity != WDA_NONE) {
        return false;  // a picture would show what is behind it
    }
    for (LONG x = 0; x <= 8; ++x) {
        for (LONG y = 0; y <= 8; ++y) {
            const POINT at{area.left + (area.right - area.left - 1) * x / 8, area.top + (area.bottom - area.top - 1) * y / 8};
            DWORD process = 0;
            GetWindowThreadProcessId(WindowFromPoint(at), &process);
            if (process != GetCurrentProcessId()) {
                return false;
            }
        }
    }
    return true;
}

// A plain window behind ours, for one that is see-through: nothing of what is open can show through it.
// It goes from blue to sand, so that it can be told whether the window in front lets it through.
class PlainGround {
public:
    explicit PlainGround(const RECT& area) {
        const WNDCLASSW description{.lpfnWndProc = handle, .hInstance = GetModuleHandleW(nullptr), .lpszClassName = L"SnippingPlainGround"};
        RegisterClassW(&description);
        window_ = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, description.lpszClassName, L"", WS_POPUP, area.left,
                                  area.top, area.right - area.left, area.bottom - area.top, nullptr, nullptr, description.hInstance, nullptr);
        ShowWindow(window_, SW_SHOWNOACTIVATE);
        UpdateWindow(window_);
    }
    ~PlainGround() { DestroyWindow(window_); }
    PlainGround(const PlainGround&) = delete;
    PlainGround& operator=(const PlainGround&) = delete;
    PlainGround(PlainGround&&) = delete;
    PlainGround& operator=(PlainGround&&) = delete;

private:
    static LRESULT CALLBACK handle(HWND window, UINT message, WPARAM first, LPARAM second) {
        if (message == WM_ERASEBKGND) {
            constexpr int Bands = 64;
            RECT room{};
            GetClientRect(window, &room);
            for (int i = 0; i < Bands; ++i) {
                const auto between = [&](int from, int to) { return from + (to - from) * i / (Bands - 1); };
                const RECT band{room.right * i / Bands, 0, room.right * (i + 1) / Bands, room.bottom};
                const HBRUSH color = CreateSolidBrush(RGB(between(0, 240), between(90, 200), between(180, 120)));
                FillRect(reinterpret_cast<HDC>(first), &band, color);
                DeleteObject(color);
            }
            return 1;
        }
        return DefWindowProcW(window, message, first, second);
    }

    HWND window_ = nullptr;
};

// The window as it is on the screen. It is brought to the top first, so that nobody else's window
// can be in the picture.
void keep(HWND window, const std::filesystem::path& file) {
    SetWindowPos(window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    Sleep(60);
    RECT area{};
    if (FAILED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &area, sizeof area)) || !isAllOurs(window, area)) {
        std::printf("not kept, because something else would be in it: %ls\n", file.filename().c_str());
        return;
    }
    InflateRect(&area, -1, -1);  // the outermost line lets through a little of what is behind
    probe::saveScreenArea(area, file.c_str());
    std::printf("kept %ls\n", file.filename().c_str());
}

void keep(const Alone& alone, controls::ControlsWindow& window, const std::filesystem::path& file) {
    if (alone.isUnseen()) {
        probe::saveControls(window, file.wstring());
    } else {
        keep(window.window(), file);
    }
}

void showSettings(const Alone& alone, const std::filesystem::path& folder, bool dark, bool large) {
    SettingsStore store(Registry);
    FolderSettings folders;
    folders.numbered[0] = L"C:\\Windows";
    folders.numbered[1] = L"C:\\Client work that was moved";
    folders.chosen = L"C:\\Windows";
    store.saveFolders(folders, {});
    SettingsWindow window({.pickFolder = [] { return std::nullopt; },
                           .startsAtSignIn = [] { return true; },
                           .startAtSignIn = [](bool) {},
                           .copyDetails = [](const std::wstring&) {},
                           .listenForKeys = [](SettingsWindow::Doors::Pressed) { return std::shared_ptr<void>(); },
                           .isFree = [](const Shortcut&) { return true; },
                           .gifPage = {}},
                          Registry, {.unseen = alone.isUnseen()});
    if (dark) {
        window.window().setTheme(ElementTheme::Dark);
    }
    SetWindowPos(window.window().window(), nullptr, 200, 100, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    window.window().show();
    for (std::size_t i = 0; i < SettingsPages; ++i) {
        window.showPage(static_cast<SettingsPage>(i));
        wait(alone, i == 0 ? 2500 : 1500, [&] { window.window().step(20); });
        if (large) {
            probe::LargeText(225).enlarge(window.window().root());
            wait(alone, 400, [&] { window.window().step(20); });
        }
        keep(alone, window.window(), folder / (std::wstring(L"settings-") + (dark ? L"dark-" : L"") + (large ? L"large-" : L"") + std::to_wstring(i) + L".png"));
    }
}

void showPreview(const Alone& alone, const std::filesystem::path& folder) {
    ui::PreviewWindow window({.pressed = [](Card::Button) {}, .clicked = [] {}, .draggedOut = [] {}, .menuWanted = [](POINT) {}, .closed = [] {}, .playWanted = [] {}}, {});
    // It stays out of pictures, and this is one.
    SetWindowDisplayAffinity(window.window(), WDA_NONE);
    const auto page = std::make_shared<const Image>(ui::samplePage(1200, 700));
    const Rect snipped{200, 200, 1400, 900};
    Saving saving(folderAt(L"C:\\Client work"));
    const auto show = [&](const wchar_t* name, Look look) {
        Settings settings;
        applyLook(settings, look);
        window.setLook(readWindowsLook(), look == Look::LikeWindows);
        Card card = saving.card().value();
        keepWantedButtons(card, settings);
        window.show(card, page, snipped);
        wait(alone, 600);
        keep(window.window(), folder / name);
        window.hide();
    };
    (void)saving.snipTaken(1);
    show(L"preview-copied.png", Look::WithExtras);
    show(L"preview-like-windows.png", Look::LikeWindows);
    saving.choose(folderAt(L"C:\\Client work"));
    for (SnipNumber snip = 2; snip < 9; ++snip) {
        (void)saving.snipTaken(snip);
        saving.saved(snip);
    }
    show(L"preview-series.png", Look::WithExtras);
    (void)saving.snipTaken(9);
    saving.failed(9, SaveFailure::FolderGone);
    show(L"preview-failed.png", Look::WithExtras);
}

void showPin(const Alone& alone, const std::filesystem::path& folder) {
    ui::PinPainter painter;
    ui::PinWindow pin(painter, {.closed = [] {}, .menuWanted = [](POINT) {}, .keyWithCtrl = [](std::uint8_t, bool) { return false; }, .clicked = [] {}},
                      std::make_shared<const Image>(ui::samplePage(600, 400)), {300, 250, 900, 650}, readWindowsLook(),
                      {.name = L"Pin"});
    wait(alone, 600);
    keep(pin.window(), folder / L"pin.png");
    SendMessageW(pin.window(), WM_MOUSEWHEEL, MAKEWPARAM(0, static_cast<WORD>(-5 * WHEEL_DELTA)), MAKELPARAM(300, 250));
    wait(alone, 400);
    keep(pin.window(), folder / L"pin-smaller.png");
}

// A snip with something of each kind on it, in both modes.
void showDrawing(const Alone& alone, const std::filesystem::path& folder, bool dark, bool large) {
    using draw::Setting;
    using draw::Tool;
    draw::DrawWindow window({.picture = ui::samplePage(900, 500),
                             .snip = 1,
                             .saved = {L"C:\\Client work\\Screenshot 2026-12-23 051500.png", 1},
                             .mode = draw::Mode::Pro,
                             .registry = std::wstring(Registry) + L"\\Drawing",
                             .isUnseen = alone.isUnseen(),
                             .write = [](const Image&) { return std::wstring(L"x"); },
                             .remove = [](const std::wstring&) {},
                             .isAppThere = [] { return true; },
                             .send = [](const link::Message&) { return true; },
                             .startApp = [] {},
                             .openSettings = [] {}});
    if (dark) {
        window.window().setTheme(ElementTheme::Dark);
    }
    const HWND handle = window.window().window();
    SetWindowPos(handle, nullptr, 200, 100, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    const HWND before = GetForegroundWindow();
    std::optional<PlainGround> ground;
    if (!alone.isUnseen()) {
        ground.emplace(RECT{150, 60, 1480, 980});
    }
    window.window().show();
    if (ground) {
        SetWindowPos(handle, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
    const probe::LargeText text(large ? 150 : 100);
    const auto pass = [&](DWORD ms) {
        wait(alone, ms, [&] {
            window.window().step(20);
            text.enlarge(window.window().root());
        });
    };
    pass(2500);
    draw::DrawModel& model = window.model();
    const auto pro = [&]() -> draw::ProFace& { return dynamic_cast<draw::ProFace&>(window.face()); };
    const std::wstring ending = std::wstring(dark ? L"-dark" : L"") + (large ? L"-large" : L"") + L".png";
    const auto save = [&](const wchar_t* name) {
        pass(700);
        keep(alone, window.window(), folder / (name + ending));
    };
    const auto drag = [&](Tool tool, float x, float y, float toX, float toY) {
        pro().toolOptions().choose(tool);
        window.change([&] { model.pressMarks({.x = x, .y = y}, 1, 6, false); });
        window.change([&] { model.hand().move({.x = toX, .y = toY}, false); });
        window.change([&] { model.hand().release(true); });
    };
    const auto wave = [&](Tool tool, float y) {
        pro().toolOptions().choose(tool);
        std::vector<marks::InkSpot> spots;
        for (int i = 0; i <= 40; ++i) {
            const auto step = static_cast<float>(i);
            spots.push_back({.x = 60 + 15 * step, .y = y + 25 * std::sin(step / 4)});
        }
        const marks::Tool pen = *editing::handTool(tool);
        const marks::Style style = model.hand().style(pen);
        window.change([&] { model.addLines({{.style = style, .what = marks::inkOf(std::move(spots), marks::penOf(pen, style.width))}}); });
    };
    save(L"draw-pro-pen");
    wave(Tool::Highlighter, 230);
    wave(Tool::Pen, 120);
    drag(Tool::Arrow, 520, 420, 330, 330);
    drag(Tool::Words, 530, 425, 530, 425);
    pro().picture().layer().type(L"This one is new");
    save(L"draw-pro-writing");
    drag(Tool::Blur, 60, 60, 420, 105);
    drag(Tool::Box, 560, 290, 850, 450);
    pro().toolOptions().choose(Tool::Select);
    save(L"draw-pro-chosen");
    SetWindowPos(handle, nullptr, 0, 0, 800, 600, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    save(L"draw-pro-narrow");
    window.change([&] { model.hand().letGo(); });
    save(L"draw-pro-picture");
    window.change([&] { model.set(Setting::BorderWidth, 6); });
    pro().toolOptions().choose(Tool::Crop);
    window.change([&] { model.dragCrop(model.cropFrame(), CropGrip::TopLeft, 150, 80); });
    save(L"draw-pro-crop");
    const auto png = files::toPng(window.result());
    std::ofstream(folder / (L"draw-result" + ending), std::ios::binary).write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
    window.run(draw::Command::CancelCrop);
    window.run(draw::Command::EasyMode);
    const auto size = [&](int width, int height) { SetWindowPos(handle, nullptr, 0, 0, width, height, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE); };
    size(516, 329);
    save(L"draw-easy-smallest");
    size(1214, 807);  // 1200 x 800 of it can be seen
    save(L"draw-easy");
    if (!alone.isUnseen()) {
        window.bringForward();  // only the one in front is see-through at the top
        save(L"draw-easy-front");
        std::printf("Easy mode is %s\n", GetForegroundWindow() == handle ? "in front" : "not in front, so its top is plain");
        // A menu is a window of its own, with a shadow.
        namespace xaml = controls::xaml;
        const auto& content = window.face().content();
        const auto menu = controls::part<xaml::Controls::SplitButton>(content, L"New");
        menu.Flyout().ShowAt(menu);
        save(L"draw-easy-new");
        menu.Flyout().Hide();
        const auto more = controls::part<xaml::Controls::CommandBar>(content, L"Results");
        more.IsOpen(true);
        save(L"draw-easy-more");
        more.IsOpen(false);
        SetForegroundWindow(before);
    }
    window.change([&] { model.choose(Tool::Crop); });
    save(L"draw-easy-crop");
}

// The real view on the real screen, but its pictures are made up. It hears no keys here and the
// mouse is left alone: what a person would do comes as messages to its windows.
void showView(const Alone& alone, const std::filesystem::path& folder) {
    using Kind = KeyAction::Kind;
    capture::Screens screens;
    const auto real = view::sightsOf(screens.look());
    std::vector<std::shared_ptr<const capture::ScreenPicture>> pages;
    for (const view::Sight& sight : real) {
        const Image page = ui::samplePage(static_cast<std::uint32_t>(sight.area.width()), static_cast<std::uint32_t>(sight.area.height()));
        auto picture = std::make_shared<capture::ScreenPicture>();
        picture->texture = graphics::makeTexture(sight.device, page.width(), page.height(), false);
        sight.device.context->UpdateSubresource(picture->texture.Get(), 0, nullptr, page.pixels().data(), static_cast<UINT>(page.stride()), 0);
        picture->screen = sight.area;
        pages.push_back(std::move(picture));
    }
    const auto madeUp = [&] {
        std::vector<view::Sight> sights = real;
        for (std::size_t i = 0; i < sights.size(); ++i) {
            sights[i].follow = [page = pages[i]](capture::Follower& follower) -> std::shared_ptr<void> {
                const capture::Pointer none{};
                follower.take({.picture = page, .pictureChanged = true, .changed = {}, .pointer = none});
                return nullptr;
            };
        }
        return sights;
    };
    const Rect screen = real.front().area;
    const auto at = [&](int x, int y) { return Point{screen.left + x, screen.top + y}; };
    for (const Look look : {Look::WithExtras, Look::LikeWindows}) {
        Settings settings;
        applyLook(settings, look);
        const std::wstring name = look == Look::LikeWindows ? L"view-like-windows" : L"view";
        view::SnipView view(madeUp,
                            {.ready = [](bool) {}, .open = [](bool) {}, .hears = [](bool) {}, .taken = [](view::SnipView::Snip) {},
                             .recordingComes = [] {}, .record = [](const Rect&) {}, .wished = [](const view::SnipScene::Wish&) {},
                             .ask = [](const view::SnipScene::Wish&, HWND) {}, .movePointer = [](Point) {}},
                            {.settings = settings, .folder = look == Look::WithExtras ? std::optional<std::wstring>(L"Client work") : std::nullopt,
                             .look = readWindowsLook()},
                            alone.isUnseen());
        HWND const window = view.windows().front();
        const auto mouse = [&](UINT message, Point to) {
            SendMessageW(window, message, 0, MAKELPARAM(to.x - screen.left, to.y - screen.top));
        };
        const auto shoot = [&](const std::wstring& what) {
            wait(alone, 500);
            const std::filesystem::path file = folder / (name + what + L".png");
            if (alone.isUnseen()) {
                probe::saveWindow(window, file.c_str());
            } else {
                // It stays out of pictures, and this is one.
                SetWindowDisplayAffinity(window, WDA_NONE);
                probe::saveScreenArea({screen.left, screen.top, screen.right, screen.bottom}, file.c_str());
            }
            std::printf("kept %ls\n", file.filename().c_str());
        };
        view.hear({.kind = Kind::Snip});
        wait(alone, 300);  // before that the mouse means nothing to it
        mouse(WM_MOUSEMOVE, at(700, 420));
        shoot(L"");
        mouse(WM_MOUSEMOVE, at(500, 300));
        mouse(WM_LBUTTONDOWN, at(500, 300));
        mouse(WM_MOUSEMOVE, at(1200, 700));
        shoot(L"-area");
        view.close();
        wait(alone, 200);
    }
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) {
        std::fputs("Showroom <folder> settings|draw|preview|pin|view [dark] [unseen] [large]\n", stderr);
        return 2;
    }
    const std::filesystem::path folder(argv[1]);
    const std::set<std::wstring> wanted(argv + 2, argv + argc);
    const auto shows = [&](const wchar_t* what) { return wanted.contains(what); };
    int code = 0;
    const controls::Controls controls;
    try {
        const Alone alone(wanted.contains(L"unseen"));
        if (!alone.isUnseen()) {  // otherwise nothing is shown, so the screen doesn't matter
            probe::requireVisibleDesktop();
        }
        if (shows(L"settings")) {
            showSettings(alone, folder, wanted.contains(L"dark"), wanted.contains(L"large"));
        }
        if (shows(L"preview") && !alone.isUnseen()) {
            showPreview(alone, folder);
        }
        if (shows(L"pin") && !alone.isUnseen()) {
            showPin(alone, folder);
        }
        if (shows(L"view")) {
            showView(alone, folder);
        }
        if (shows(L"draw")) {
            showDrawing(alone, folder, wanted.contains(L"dark"), wanted.contains(L"large"));
        }
    } catch (const SomeoneCame&) {
        std::puts("someone is using the PC, so nothing more is shown");
        code = 3;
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

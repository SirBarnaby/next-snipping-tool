#pragma once

#include "Eyes.h"
#include "Hands.h"
#include "Report.h"

#include "core/StartOrder.h"
#include "files/Disk.h"
#include "files/Png.h"
#include "link/Link.h"
#include "win/Clock.h"

#include <windows.h>

#include <objbase.h>
#include <shellapi.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <future>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

// What the journeys with real keys, a real mouse and the real program have in common. Only for a
// machine on which nobody works, see mayPlayAPerson().
//
// A journey gets a folder for its results. In there is journey.txt with a line for each check. It ends
// with the number of checks that failed. A step that fails doesn't stop the ones after it.
namespace probe {

using snip::Image;
using snip::Time;
using snip::link::Link;
using snip::link::Role;
namespace fs = std::filesystem;

// ---- A sheet of paper over all screens, on which each pixel says where it is ----

inline std::uint32_t colorAt(int x, int y) {
    // Bright everywhere, so that a dimmed place can be told from one that isn't.
    return 0xFF000000 | static_cast<std::uint32_t>(0x80 | (x >> 4 & 0x7F)) << 16 | static_cast<std::uint32_t>(0x80 | (y >> 4 & 0x7F)) << 8 |
           0x80 | static_cast<std::uint32_t>((x & 7) | (y & 15) << 3);
}

inline Rect allScreens() {
    const Point corner{GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN)};
    return {corner.x, corner.y, corner.x + GetSystemMetrics(SM_CXVIRTUALSCREEN), corner.y + GetSystemMetrics(SM_CYVIRTUALSCREEN)};
}

class Paper {
public:
    // Over all screens, or a sheet of its own on top of that.
    explicit Paper(const Rect& place = allScreens()) {
        std::promise<void> ready;
        thread_ = std::thread([this, place, &ready] {
            WNDCLASSW description{};
            description.lpfnWndProc = [](HWND window, UINT message, WPARAM wide, LPARAM data) -> LRESULT {
                auto* const self = reinterpret_cast<Paper*>(GetWindowLongPtrW(window, GWLP_USERDATA));
                if (message == WM_PAINT && self) {
                    self->paint(window);
                    return 0;
                }
                if (message == WM_KEYDOWN && self) {
                    ++self->keys_;
                }
                if (message == WM_WINDOWPOSCHANGED) {
                    InvalidateRect(window, nullptr, FALSE);  // each pixel says something else now
                }
                return DefWindowProcW(window, message, wide, data);
            };
            description.hInstance = GetModuleHandleW(nullptr);
            description.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            description.lpszClassName = L"ProbePaper";
            RegisterClassW(&description);
            // Above everything that this machine has open. What we show comes after it, and lies above it.
            window_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, description.lpszClassName, L"Paper", WS_POPUP, place.left, place.top, place.width(),
                                      place.height(), nullptr,
                                      nullptr, description.hInstance, nullptr);
            SetWindowPos(window_, nullptr, place.left, place.top, place.width(), place.height(), SWP_NOZORDER);  // larger than one screen
            SetWindowLongPtrW(window_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
            ShowWindow(window_, SW_SHOW);
            SetForegroundWindow(window_);
            UpdateWindow(window_);
            ready.set_value();
            MSG message;
            while (GetMessageW(&message, nullptr, 0, 0) > 0) {
                DispatchMessageW(&message);
            }
            DestroyWindow(window_);
        });
        ready.get_future().wait();
        sleepFor(500);
    }
    ~Paper() {
        PostThreadMessageW(GetThreadId(thread_.native_handle()), WM_QUIT, 0, 0);
        thread_.join();
    }
    Paper(const Paper&) = delete;
    Paper& operator=(const Paper&) = delete;

    // How many keys have reached it so far. It is the program underneath, for whoever uses the keyboard.
    [[nodiscard]] int keys() const noexcept { return keys_; }
    // After a screen has come or gone, when Windows may have moved it.
    void coverAll() const {
        const Rect place = allScreens();
        // It stays below whatever lies above it, such as a pin.
        SetWindowPos(window_, nullptr, place.left, place.top, place.width(), place.height(), SWP_NOACTIVATE | SWP_NOZORDER);
        sleepFor(1000);
    }

private:
    void paint(HWND window) {
        const Rect place = placeOf(window);
        if (place != painted_) {
            painted_ = place;
            image_ = Image(static_cast<std::uint32_t>(place.width()), static_cast<std::uint32_t>(place.height()));
            for (int y = 0; y < place.height(); ++y) {
                for (int x = 0; x < place.width(); ++x) {
                    const std::uint32_t color = colorAt(place.left + x, place.top + y);
                    std::memcpy(image_.row(static_cast<std::uint32_t>(y)).data() + static_cast<std::size_t>(x) * 4, &color, sizeof color);
                }
            }
        }
        PAINTSTRUCT about{};
        HDC const device = BeginPaint(window, &about);
        BITMAPINFO format{};
        format.bmiHeader = {sizeof(BITMAPINFOHEADER), static_cast<LONG>(image_.width()), -static_cast<LONG>(image_.height()), 1, 32, BI_RGB, 0, 0, 0, 0, 0};
        SetDIBitsToDevice(device, 0, 0, image_.width(), image_.height(), 0, 0, 0, image_.height(), image_.pixels().data(), &format, DIB_RGB_COLORS);
        EndPaint(window, &about);
    }

    std::atomic<int> keys_ = 0;
    Image image_;
    Rect painted_;
    HWND window_ = nullptr;
    std::thread thread_;
};

// The paper is always on top, so it would lie over any ordinary window. It is away as long as this lives.
class WithoutPaper {
public:
    WithoutPaper() { ShowWindow(paper_, SW_HIDE); }
    ~WithoutPaper() {
        ShowWindow(paper_, SW_SHOWNA);
        sleepFor(500);
    }
    WithoutPaper(const WithoutPaper&) = delete;
    WithoutPaper& operator=(const WithoutPaper&) = delete;

private:
    HWND paper_ = FindWindowW(L"ProbePaper", nullptr);
};

inline std::uint32_t pixelOf(const Image& image, int x, int y) {
    std::uint32_t color = 0;
    std::memcpy(&color, image.row(static_cast<std::uint32_t>(y)).data() + static_cast<std::size_t>(x) * 4, sizeof color);
    return color & 0xFFFFFF;
}

// Whether a snip has the right size and in each place the right color. If not, says where and which.
inline bool isLike(const Image& snip, const Rect& area, const char* what, const std::function<std::uint32_t(int x, int y)>& wanted) {
    if (static_cast<int>(snip.width()) != area.width() || static_cast<int>(snip.height()) != area.height()) {
        say("        it is %u x %u, and not %d x %d\n", snip.width(), snip.height(), area.width(), area.height());
        return false;
    }
    int wrong = 0;
    Rect where{area.right, area.bottom, area.left, area.top};
    for (int y = 0; y < area.height(); ++y) {
        for (int x = 0; x < area.width(); ++x) {
            const std::uint32_t found = pixelOf(snip, x, y);
            const std::uint32_t right = wanted(area.left + x, area.top + y) & 0xFFFFFF;
            if (found == right) {
                continue;
            }
            const Point at{area.left + x, area.top + y};
            if (wrong % 10007 == 0 && wrong < 50000) {
                say("        at %d, %d %s has %06X, and the snip has %06X\n", at.x, at.y, what, right, found);
            }
            where = {std::min(where.left, at.x), std::min(where.top, at.y), std::max(where.right, at.x + 1), std::max(where.bottom, at.y + 1)};
            ++wrong;
        }
    }
    if (wrong > 0) {
        say("        %d of %d pixels are not as in %s, all within %d, %d to %d, %d\n", wrong, area.width() * area.height(), what, where.left,
            where.top, where.right, where.bottom);
    }
    return wrong == 0;
}
// The paper says where each pixel comes from. The pointer isn't in a snip, nor anything of ours.
inline bool isCutFrom(const Image& snip, const Rect& area) { return isLike(snip, area, "the paper", colorAt); }
// The screen as Windows itself gave it out right before. This knows nothing about the paper.
inline bool isAsItWas(const Image& snip, const Rect& area, const Image& screen) {
    return isLike(snip, area, "the screen", [&](int x, int y) { return pixelOf(screen, x, y); });
}

class Journey {
public:
    Journey(const fs::path& its, fs::path program, const Paper& under)
        : results(its), saved(its / L"Client work"), elsewhere(its / L"Elsewhere"), paper(under), program_(std::move(program)) {
        fs::create_directories(saved);
        fs::create_directories(elsewhere);
    }

    void start(const std::wstring& words = snip::QuietWord) const {
        ShellExecuteW(nullptr, L"open", program_.c_str(), words.c_str(), nullptr, SW_SHOWNORMAL);
    }
    // As from the menu of File Explorer.
    void saveInto(const fs::path& folder) const {
        start(std::wstring(snip::FolderWord) + L" \"" + folder.wstring() + L"\"");
        sleepFor(1000);
    }
    [[nodiscard]] HWND window(const wchar_t* kind, const char* what, int longestMs = 8000) const {
        HWND found = nullptr;
        if (!waitUntil([&] { return (found = seenWindow(kind)) != nullptr; }, longestMs)) {
            throw Missing(what);
        }
        return found;
    }
    // Win+Shift+S and an area.
    void take(const Rect& area, int ms = 300) const {
        tapWith({VK_LWIN, VK_LSHIFT}, 'S');
        (void)window(L"SnippingView", "the view doesn't come");
        drag({area.left, area.top}, {area.right, area.bottom}, ms);
    }
    // Until the pointer is on the card it is only a picture with a label.
    static void pointAtTheCard() {
        if (HWND const card = seenWindow(L"SnippingPreview")) {
            glideTo(middleOf(placeOf(card)));
            sleepFor(200);
        }
    }
    void click(HWND where, const wchar_t* button) const {
        if (where && where == seenWindow(L"SnippingPreview")) {
            pointAtTheCard();
        }
        const auto part = reader.find(where, UIA_ButtonControlTypeId, button);
        if (!part) {
            say("        there is no button \"%ls\"\n", button);
            throw Missing("a button is missing");
        }
        clickAt(middleOf(part->place));
    }
    // The "..." of a window for drawing. In Easy mode it's Windows' own, which has another name.
    [[nodiscard]] std::optional<Reader::Part> moreIn(HWND drawing) const {
        std::optional<Reader::Part> found;
        waitUntil([&] {
            for (const wchar_t* const name : {L"More", L"See more"}) {
                for (const auto& each : reader.all(drawing, UIA_ButtonControlTypeId, name)) {
                    if (!found || each.place.left > found->place.left) {
                        found = each;
                    }
                }
            }
            return found.has_value();
        }, 8000);
        return found;
    }
    // In a window for drawing: "Easy mode" or "Pro mode", whichever it isn't in.
    void changeMode(HWND drawing, const wchar_t* mode) const {
        const auto more = moreIn(drawing);
        if (!more) {
            throw Missing("there is no button for more");
        }
        clickAt(middleOf(more->place));
        // In Easy mode it's the menu of a bar, and its lines are buttons.
        const auto line = atRest([&] { return inAnyList(reader, drawing, mode, {UIA_MenuItemControlTypeId, UIA_ButtonControlTypeId}); });
        if (!line) {
            std::vector<HWND> windows{drawing};
            for (HWND list = nullptr; (list = FindWindowExW(nullptr, list, L"Xaml_WindowedPopupClass", nullptr)) != nullptr;) {
                windows.push_back(list);
            }
            for (HWND const each : windows) {
                for (CONTROLTYPEID kind = 50000; kind <= 50040; ++kind) {
                    for (const auto& part : reader.all(each, kind, {}, true)) {
                        say("        %ld \"%ls\" at %d, %d%s\n", kind, part.name.c_str(), part.place.left, part.place.top, part.isAway ? " away" : "");
                    }
                }
            }
            throw Missing("the menu doesn't offer the other mode");
        }
        clickAt(middleOf(line->place));
        sleepFor(1500);
    }
    [[nodiscard]] std::vector<fs::path> filesIn(const fs::path& folder) const {
        std::vector<fs::path> files;
        std::error_code none;
        for (const auto& each : fs::directory_iterator(folder, none)) {
            if (each.path().extension() == L".png") {
                files.push_back(each.path());
            }
        }
        std::ranges::sort(files);
        return files;
    }
    [[nodiscard]] std::optional<Image> pictureIn(const fs::path& file) const {
        const auto bytes = snip::files::readWhole(file.wstring());
        return bytes ? snip::files::fromPng(*bytes) : std::nullopt;
    }
    [[nodiscard]] std::size_t waitForFiles(std::size_t count, const fs::path& folder, int longestMs = 15000) const {
        waitUntil([&] { return filesIn(folder).size() >= count; }, longestMs);
        sleepFor(300);
        return filesIn(folder).size();
    }

    [[nodiscard]] const fs::path& program() const noexcept { return program_; }

    fs::path results;
    fs::path saved;
    fs::path elsewhere;
    const Paper& paper;
    Reader reader;

private:
    fs::path program_;
};

// As a program would paste it.
inline std::optional<Image> pictureOnTheClipboard() {
    for (int i = 0; i < 50 && !OpenClipboard(nullptr); ++i) {
        sleepFor(20);
    }
    std::optional<Image> picture;
    if (const HANDLE data = GetClipboardData(CF_DIB)) {
        if (const auto* const about = static_cast<const BITMAPINFO*>(GlobalLock(data))) {
            const int width = about->bmiHeader.biWidth;
            const int height = std::abs(about->bmiHeader.biHeight);
            Image image(static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height));
            BITMAPINFO wanted{};
            wanted.bmiHeader = {sizeof(BITMAPINFOHEADER), width, -height, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
            HDC const screen = GetDC(nullptr);
            HDC const memory = CreateCompatibleDC(screen);
            const auto* bits = reinterpret_cast<const std::byte*>(about) + about->bmiHeader.biSize +
                               (about->bmiHeader.biCompression == BI_BITFIELDS && about->bmiHeader.biSize == sizeof(BITMAPINFOHEADER) ? 12 : 0);
            HBITMAP const bitmap = CreateDIBitmap(screen, &about->bmiHeader, CBM_INIT, bits, about, DIB_RGB_COLORS);
            GetDIBits(memory, bitmap, 0, static_cast<UINT>(height), image.pixels().data(), &wanted, DIB_RGB_COLORS);
            for (std::size_t i = 3; i < image.pixels().size(); i += 4) {
                image.pixels()[i] = std::byte{0xFF};
            }
            DeleteObject(bitmap);
            DeleteDC(memory);
            ReleaseDC(nullptr, screen);
            GlobalUnlock(data);
            picture = std::move(image);
        }
    }
    CloseClipboard();
    return picture;
}

inline std::wstring wordsOnClipboard() {
    std::wstring words;
    if (OpenClipboard(nullptr)) {
        if (HANDLE const data = GetClipboardData(CF_UNICODETEXT)) {
            words = static_cast<const wchar_t*>(GlobalLock(data));
            GlobalUnlock(data);
        }
        CloseClipboard();
    }
    return words;
}

// A menu opens where the pointer is. Pictures of the screen have it, though not our view behind it.
inline Reader::Part lineIn(const Journey& journey, const wchar_t* begins) {
    std::optional<Reader::Part> line;
    waitUntil([&] {
        for (HWND menu = nullptr; (menu = FindWindowExW(nullptr, menu, L"#32768", nullptr)) != nullptr;) {
            if (const auto all = journey.reader.all(menu, UIA_MenuItemControlTypeId, begins); IsWindowVisible(menu) && !all.empty()) {
                line = all.front();
                return true;
            }
        }
        return false;
    }, 4000);
    if (!line) {
        throw Missing("a line of a menu is missing");
    }
    return *line;
}

// Which pointer Windows shows right now
inline HCURSOR shownPointer() {
    CURSORINFO pointer{};
    pointer.cbSize = sizeof pointer;
    GetCursorInfo(&pointer);
    return pointer.hCursor;
}
// Our own cross has colors and points with its middle. Windows' own has none.
inline bool isOwnCross() {
    ICONINFO about{};
    if (!GetIconInfo(shownPointer(), &about)) {
        return false;
    }
    BITMAP size{};
    GetObjectW(about.hbmMask, sizeof size, &size);
    const bool isOurs = about.hbmColor && static_cast<LONG>(about.xHotspot) == size.bmWidth / 2 && about.yHotspot == about.xHotspot;
    DeleteObject(about.hbmMask);
    DeleteObject(about.hbmColor);
    return isOurs;
}

// The view has a window on each screen, and the toolbar is in one of them.
inline std::optional<Reader::Part> onTheToolbar(const Journey& journey, const wchar_t* button, int longestMs = 4000) {
    std::optional<Reader::Part> result;
    waitUntil([&] {
        for (HWND window = nullptr; (window = FindWindowExW(nullptr, window, L"SnippingView", nullptr)) != nullptr;) {
            if (const auto parts = journey.reader.all(window, UIA_ButtonControlTypeId, button); !parts.empty()) {
                result = parts.front();
                return true;
            }
        }
        return false;
    }, longestMs);
    return result;
}

inline void clickOnTheToolbar(const Journey& journey, const wchar_t* button) {
    const auto part = onTheToolbar(journey, button);
    if (!part) {
        say("        there is no button \"%ls\"\n", button);
        throw Missing("a button of the toolbar is missing");
    }
    clickAt(middleOf(part->place));
}

// The button is called "Where snips go" only while a folder is chosen.
inline void openTheFolders(const Journey& journey) {
    clickOnTheToolbar(journey, onTheToolbar(journey, L"Where snips go", 1000) ? L"Where snips go" : L"Clipboard only");
}

inline void useAUsualScreen() {
    DEVMODEW mode{};
    mode.dmSize = sizeof mode;
    mode.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT;
    mode.dmPelsWidth = 1920;
    mode.dmPelsHeight = 1080;
    if (const LONG result = ChangeDisplaySettingsW(&mode, 0); result != DISP_CHANGE_SUCCESSFUL) {
        say("Windows doesn't change the screen: %ld\n", result);
    }
    sleepFor(2000);
}

// ---- The whole of it ----

using Step = std::pair<const char*, std::function<void(const Journey& journey)>>;

// For main(). Returns how many checks failed.
inline int play(int argc, wchar_t** argv, const std::vector<Step>& steps, std::size_t leastFiles) {
    if (argc != 3) {
        std::fputs("<folder for the results> <Snipping.exe>\n", stderr);
        return 2;
    }
    if (!mayPlayAPerson()) {
        std::fputs("This presses keys and moves the mouse, so it runs only in Windows Sandbox or on a machine of GitHub's.\n", stderr);
        return 2;
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) {
        return 2;
    }
    const fs::path folder = fs::absolute(argv[1]);
    fs::create_directories(folder);
    fopen_s(&report, (folder / L"journey.txt").string().c_str(), "w");
    useAUsualScreen();
    {
        const Paper paper;
        const Journey journey(folder, fs::absolute(argv[2]), paper);
        say("the screen has %d x %d\n", GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
        journey.start();
        expect(waitUntil([] { return Link::find(Role::App) != nullptr; }, 20000), "the program starts");
        sleepFor(2000);
        char names[512]{};  // of steps, with | between them
        const bool only = GetEnvironmentVariableA("SNIP_ONLY", names, 512) != 0;
        const std::string chosen = '|' + std::string(names) + '|';
        for (const auto& [name, step] : steps) {
            if (only && chosen.find('|' + std::string(name) + '|') == std::string::npos) {
                continue;
            }
            say("%s\n", name);
            try {
                step(journey);
            } catch (const std::exception& error) {
                expect(false, error.what());
                tap(VK_ESCAPE, 2);
                sleepFor(1000);
            }
        }
        expect(Link::find(Role::App) != nullptr, "the program is still there at the end");
        // As setup does it before the program is removed. What comes after this starts afresh.
        journey.start(snip::EndWord);
        expect(waitUntil([] { return Link::find(Role::App) == nullptr; }, 20000), "it ends when setup asks for it");
        sleepFor(1000);
        journey.start(std::wstring(snip::CleanUpWord) + L" " + snip::QuietWord);
        sleepFor(2000);
        expect(journey.filesIn(journey.saved).size() >= (only ? 0 : leastFiles), "and all snips are still there after it has cleaned up");
    }
    say("%d failed\ndone\n", failures);
    CoUninitialize();
    return failures;
}

}  // namespace probe

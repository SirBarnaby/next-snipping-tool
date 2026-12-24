// Snips from the first key press to the file in the folder, as a person takes them: with real keys, a
// real mouse and the real program on a real screen. At the end it times the program beside Windows'
// own tool.
//
//   SnipJourney <folder> <Snipping.exe>
//
// It presses keys, moves the mouse and uses the clipboard, so it runs only in Windows Sandbox or on a
// machine of GitHub's that is thrown away afterwards. Anywhere else it refuses to start.
//
// The folder gets journey.txt with a line for each check. It ends with the number of checks that
// failed. A step that fails doesn't stop the ones after it.

#include "Eyes.h"
#include "Hands.h"

#include "core/StartOrder.h"
#include "files/Disk.h"
#include "files/Png.h"
#include "link/Link.h"
#include "settings/SettingsStore.h"
#include "win/Handle.h"

#include <windows.h>

#include <objbase.h>
#include <shellapi.h>

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <future>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using namespace probe;
using snip::Image;
using snip::Settings;
using snip::Time;
using snip::link::Link;
using snip::link::Role;
namespace fs = std::filesystem;

namespace {

std::FILE* report = nullptr;
int failures = 0;

void say(const char* format, ...) {
    for (std::FILE* file : {stdout, report}) {
        if (file) {
            va_list arguments;
            va_start(arguments, format);
            std::vfprintf(file, format, arguments);
            va_end(arguments);
            std::fflush(file);
        }
    }
}
bool expect(bool passed, const char* what) {
    failures += passed ? 0 : 1;
    say("  %s  %s\n", passed ? "pass" : "FAIL", what);
    return passed;
}
struct Missing : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// ---- A sheet of paper over the whole screen, on which each pixel says where it is ----

std::uint32_t colorAt(int x, int y) {
    // Bright everywhere, so that a dimmed place can be told from one that isn't.
    return 0xFF000000 | static_cast<std::uint32_t>(0x80 | (x >> 4 & 0x7F)) << 16 | static_cast<std::uint32_t>(0x80 | (y >> 4 & 0x7F)) << 8 |
           0x80 | static_cast<std::uint32_t>((x & 7) | (y & 15) << 3);
}

class Paper {
public:
    Paper() {
        std::promise<void> ready;
        thread_ = std::thread([this, &ready] {
            const int width = GetSystemMetrics(SM_CXSCREEN);
            const int height = GetSystemMetrics(SM_CYSCREEN);
            image_ = Image(static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height));
            for (int y = 0; y < height; ++y) {
                for (int x = 0; x < width; ++x) {
                    const std::uint32_t color = colorAt(x, y);
                    std::memcpy(image_.row(static_cast<std::uint32_t>(y)).data() + static_cast<std::size_t>(x) * 4, &color, sizeof color);
                }
            }
            WNDCLASSW description{};
            description.lpfnWndProc = [](HWND window, UINT message, WPARAM wide, LPARAM data) -> LRESULT {
                auto* const self = reinterpret_cast<Paper*>(GetWindowLongPtrW(window, GWLP_USERDATA));
                if (message == WM_PAINT && self) {
                    self->paint(window);
                    return 0;
                }
                return DefWindowProcW(window, message, wide, data);
            };
            description.hInstance = GetModuleHandleW(nullptr);
            description.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            description.lpszClassName = L"ProbePaper";
            RegisterClassW(&description);
            // Above everything that this machine has open. What we show comes after it, and lies above it.
            window_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, description.lpszClassName, L"Paper", WS_POPUP, 0, 0, width, height, nullptr,
                                      nullptr, description.hInstance, nullptr);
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

private:
    void paint(HWND window) const {
        PAINTSTRUCT about{};
        HDC const device = BeginPaint(window, &about);
        BITMAPINFO format{};
        format.bmiHeader = {sizeof(BITMAPINFOHEADER), static_cast<LONG>(image_.width()), -static_cast<LONG>(image_.height()), 1, 32, BI_RGB, 0, 0, 0, 0, 0};
        SetDIBitsToDevice(device, 0, 0, image_.width(), image_.height(), 0, 0, 0, image_.height(), image_.pixels().data(), &format, DIB_RGB_COLORS);
        EndPaint(window, &about);
    }

    Image image_;
    HWND window_ = nullptr;
    std::thread thread_;
};

std::uint32_t pixelOf(const Image& image, int x, int y) {
    std::uint32_t color = 0;
    std::memcpy(&color, image.row(static_cast<std::uint32_t>(y)).data() + static_cast<std::size_t>(x) * 4, sizeof color);
    return color & 0xFFFFFF;
}

// Whether a snip has the right size and in each place the right color. If not, says where and which.
bool isLike(const Image& snip, const Rect& area, const char* what, const std::function<std::uint32_t(int x, int y)>& wanted) {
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
bool isCutFrom(const Image& snip, const Rect& area) { return isLike(snip, area, "the paper", colorAt); }
// The screen as Windows itself gave it out right before. This knows nothing about the paper.
bool isAsItWas(const Image& snip, const Rect& area, const Image& screen) {
    return isLike(snip, area, "the screen", [&](int x, int y) { return pixelOf(screen, x, y); });
}

// ---- The journey ----

class Journey {
public:
    Journey(const fs::path& its, fs::path program)
        : results(its), saved(its / L"Client work"), elsewhere(its / L"Elsewhere"), program_(std::move(program)) {
        fs::create_directories(saved);
        fs::create_directories(elsewhere);
    }

    void start(const std::wstring& words = snip::QuietWord) const {
        ShellExecuteW(nullptr, L"open", program_.c_str(), words.c_str(), nullptr, SW_SHOWNORMAL);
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
    void click(HWND where, const wchar_t* button) const {
        const auto part = reader.find(where, UIA_ButtonControlTypeId, button);
        if (!part) {
            say("        there is no button \"%ls\"\n", button);
            throw Missing("a button is missing");
        }
        clickAt(middleOf(part->place));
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

    fs::path results;
    fs::path saved;
    fs::path elsewhere;
    Reader reader;

private:
    fs::path program_;
};

// As a program would paste it.
std::optional<Image> pictureOnTheClipboard() {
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

void takesOne(const Journey& journey) {
    const Rect area{300, 300, 700, 520};
    glideTo({100, 100});  // Windows' picture of the screen has the pointer in it, and a snip hasn't
    const Image screen = pictureOfTheScreen();
    bool isCovered = true;
    for (const Point at : {Point{20, 20}, Point{500, 400}, Point{960, 540}, Point{1500, 300}, Point{1900, 900}}) {
        isCovered = isCovered && pixelOf(screen, at.x, at.y) == (colorAt(at.x, at.y) & 0xFFFFFF);
    }
    expect(isCovered, "the paper covers the screen");
    journey.take(area);
    expect(waitUntil([] { return seenWindow(L"SnippingPreview") != nullptr; }, 3000), "the preview comes");
    sleepFor(500);
    const auto pasted = pictureOnTheClipboard();
    expect(pasted && isAsItWas(*pasted, area, screen), "the snip on the clipboard has the colors that were on the screen");
    expect(pasted && isCutFrom(*pasted, area), "and each pixel comes from its place");
    expect(journey.filesIn(journey.saved).empty(), "and in no folder, because none was chosen");
}

void savesASeries(const Journey& journey) {
    // As from the menu of File Explorer.
    journey.start(std::wstring(snip::FolderWord) + L" \"" + journey.saved.wstring() + L"\"");
    sleepFor(1000);
    std::vector<Rect> areas;
    for (int i = 0; i < 20; ++i) {
        areas.push_back({200 + 40 * i, 200 + 15 * i, 420 + 45 * i, 340 + 18 * i});
    }
    const Time began = snip::now();
    for (const Rect& area : areas) {
        journey.take(area, 60);
    }
    say("        20 snips in %.1f s\n", std::chrono::duration<double>(snip::now() - began).count());
    const std::size_t count = journey.waitForFiles(areas.size(), journey.saved);
    say("        %zu files\n", count);
    if (expect(count == areas.size(), "each of 20 quick snips is in the folder")) {
        const auto files = journey.filesIn(journey.saved);
        bool isInOrder = true;
        for (std::size_t i = 0; i < files.size(); ++i) {
            const auto picture = journey.pictureIn(files[i]);
            isInOrder = isInOrder && picture && isCutFrom(*picture, areas[i]);
        }
        expect(isInOrder, "in the order in which they were taken, pixel by pixel");
    }
    // 0 while choosing stops it, and nothing else changes.
    tapWith({VK_LWIN, VK_LSHIFT}, 'S');
    (void)journey.window(L"SnippingView", "the view doesn't come");
    tap('0');
    drag({300, 300}, {500, 400});
    sleepFor(1500);
    expect(journey.filesIn(journey.saved).size() == count, "0 stops saving");
}

void takesAllOfIt(const Journey& journey) {
    journey.start(std::wstring(snip::FolderWord) + L" \"" + journey.saved.wstring() + L"\"");
    sleepFor(1000);
    const auto before = journey.filesIn(journey.saved).size();
    glideTo({900, 600});
    tapWith({VK_LWIN, VK_LSHIFT}, 'S');
    journey.click(journey.window(L"SnippingView", "the view doesn't come"), L"Full screen snip");
    if (expect(journey.waitForFiles(before + 1, journey.saved) == before + 1, "the whole screen is saved")) {
        const auto picture = journey.pictureIn(journey.filesIn(journey.saved).back());
        const Rect whole{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
        // The taskbar lies above the paper.
        RECT work{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        const auto wanted = [&](int x, int y) { return snip::capture::toRect(work).contains({x, y}) ? colorAt(x, y) : pixelOf(*picture, x, y); };
        expect(picture && isLike(*picture, whole, "the paper", wanted), "without the toolbar, the preview or the pointer in it");
    }
    // Esc takes nothing.
    tapWith({VK_LWIN, VK_LSHIFT}, 'S');
    (void)journey.window(L"SnippingView", "the view doesn't come");
    tap(VK_ESCAPE);
    expect(waitUntil([] { return seenWindow(L"SnippingView") == nullptr; }, 3000), "Esc closes the view");
    sleepFor(700);
    expect(journey.filesIn(journey.saved).size() == before + 1, "and takes nothing");
}

void pinsOne(const Journey& journey) {
    const Rect area{400, 350, 800, 600};
    journey.take(area);
    sleepFor(1000);
    tapWith({VK_LWIN, VK_LSHIFT}, 'D');
    HWND const pin = journey.window(L"SnippingPin", "the pin doesn't come");
    const Rect place = placeOf(pin);
    const int edge = (place.width() - area.width()) / 2;
    expect(place.left + edge == area.left && place.top + edge == area.top, "the pin lies exactly where it was snipped");
    const Point middle = middleOf(area);
    drag(middle, {middle.x + 200, middle.y + 100});
    const Rect moved = placeOf(pin);
    expect(moved.left == place.left + 200 && moved.top == place.top + 100, "it can be dragged");
    // It is part of the screen, so it is in the next snip.
    const auto before = journey.filesIn(journey.saved).size();
    const Rect around{area.left + 250, area.top + 150, area.left + 450, area.top + 250};
    journey.take(around);
    if (journey.waitForFiles(before + 1, journey.saved) == before + 1) {
        const auto picture = journey.pictureIn(journey.filesIn(journey.saved).back());
        const Rect shows = around.moved(-200, -100);
        expect(picture && isCutFrom(*picture, shows), "and is in the next snip");
    } else {
        expect(false, "a snip over a pin is saved");
    }
    // Where neither the preview nor anything else lies over it
    glideTo({moved.left + 30, moved.top + 30});
    for (int i = 0; i < 2; ++i) {
        sendMouse(MOUSEEVENTF_LEFTDOWN);
        sendMouse(MOUSEEVENTF_LEFTUP);
        sleepFor(60);
    }
    expect(waitUntil([] { return seenWindow(L"SnippingPin") == nullptr; }, 3000), "a double click closes it");
}

void dragsOutOfThePreview(const Journey& journey) {
    ShellExecuteW(nullptr, L"open", journey.elsewhere.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    HWND const explorer = journey.window(L"CabinetWClass", "File Explorer doesn't open", 20000);
    SetWindowPos(explorer, HWND_TOPMOST, 100, 100, 900, 600, SWP_SHOWWINDOW);  // above the paper
    sleepFor(1500);
    journey.take({1100, 200, 1400, 400});
    HWND const card = journey.window(L"SnippingPreview", "the preview doesn't come");
    sleepFor(1500);  // until it is saved
    const Rect place = placeOf(card);
    // The picture is in the lower half of the card, above the buttons.
    const auto buttons = journey.reader.all(card, UIA_ButtonControlTypeId, L"Pin");
    const int above = buttons.empty() ? place.bottom - 60 : buttons.front().place.top - 40;
    const Rect inside = placeOf(explorer);
    drag({middleOf(place).x, above}, {inside.left + inside.width() * 2 / 3, inside.top + inside.height() * 2 / 3}, 900);
    expect(journey.waitForFiles(1, journey.elsewhere, 5000) == 1, "a snip can be dragged from the preview into File Explorer");
    PostMessageW(explorer, WM_CLOSE, 0, 0);
    sleepFor(1000);
}

// ---- Beside Windows' own tool ----

// From S to a window that can be seen, and to a screen that is dimmed.
struct Speed {
    double window = 0;
    double dimmed = 0;
};
// `isSeen` if pictures of the screen show it. Ours is missing from them, so that it is never in a snip.
// It comes with the screen dimmed already, so that is there with the next picture Windows shows.
Speed timeOne(const std::function<bool()>& isThere, bool isSeen) {
    HDC const screen = GetDC(nullptr);
    const Point place{150, 600};  // nothing of either tool ever lies there
    const auto brightness = [&] { return GetGValue(GetPixel(screen, place.x, place.y)); };
    const int bright = brightness();
    key(VK_LWIN, true);
    key(VK_LSHIFT, true);
    sleepFor(100);
    INPUT input{};
    input.type = INPUT_KEYBOARD;
    input.ki.wVk = 'S';
    input.ki.wScan = static_cast<WORD>(MapVirtualKeyW('S', MAPVK_VK_TO_VSC));
    const Time began = snip::now();
    const auto since = [&] { return std::chrono::duration<double, std::milli>(snip::now() - began).count(); };
    SendInput(1, &input, sizeof input);
    Speed speed;
    while (since() < 5000 && (speed.window == 0 || speed.dimmed == 0)) {
        if (speed.window == 0 && isThere()) {
            speed.window = since();
        }
        if (!isSeen && speed.window != 0) {
            DwmFlush();
            speed.dimmed = since();
        }
        if (speed.dimmed == 0 && brightness() < bright * 6 / 10) {
            speed.dimmed = since();
        }
    }
    key('S', false);
    key(VK_LSHIFT, false);
    key(VK_LWIN, false);
    ReleaseDC(nullptr, screen);
    sleepFor(600);
    tap(VK_ESCAPE);
    sleepFor(1200);
    return speed;
}

// A menu opens where the pointer is. Pictures of the screen have it, though not our view behind it.
Reader::Part lineIn(const Journey& journey, const wchar_t* begins) {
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

void bringsOneBack(const Journey& journey) {
    const auto before = journey.filesIn(journey.saved).size();
    tapWith({VK_LWIN, VK_LSHIFT}, 'S');
    const auto button = journey.reader.find(journey.window(L"SnippingView", "the view doesn't come"), UIA_ButtonControlTypeId, L"Full screen snip");
    if (!button) {
        throw Missing("the toolbar isn't there");
    }
    glideTo(middleOf(button->place));
    sendMouse(MOUSEEVENTF_RIGHTDOWN);
    sendMouse(MOUSEEVENTF_RIGHTUP);
    glideTo(middleOf(lineIn(journey, L"Recent snips").place));
    // The newest one. Every time has a colon or a point in it, so any line of that menu is one of them.
    Rect list;
    const bool hasOpened = waitUntil([&] {
        for (HWND menu = nullptr; (menu = FindWindowExW(nullptr, menu, L"#32768", nullptr)) != nullptr;) {
            const auto all = journey.reader.all(menu, UIA_MenuItemControlTypeId);
            if (IsWindowVisible(menu) && !all.empty() && all.front().name != L"Recent snips") {
                list = placeOf(menu);
                say("        %zu lines, the first \"%ls\"\n", all.size(), all.front().name.c_str());
                expect(all.size() == 10, "the list has the newest ten");
                return true;
            }
        }
        return false;
    }, 4000);
    if (!expect(hasOpened, "the list opens")) {
        tap(VK_ESCAPE, 4);
        return;
    }
    sleepFor(500);
    const auto picture = snip::files::toPng(pictureOfTheScreen());
    (void)snip::files::writeNew((journey.results / L"recent snips.png").wstring(), picture);
    glideTo({(list.left + list.right) / 2, list.top + 20});
    clickAt({(list.left + list.right) / 2, list.top + 20});
    expect(waitUntil([] { return seenWindow(L"SnippingView") == nullptr; }), "choosing one closes the view");
    HWND const card = journey.window(L"SnippingPreview", "its card doesn't come back");
    expect(journey.reader.find(card, UIA_TextControlTypeId, L"Copied", false).has_value(), "its card comes back and says that it is copied");
    expect(journey.filesIn(journey.saved).size() == before, "and nothing new is saved");
}

// R takes the last area again, and C copies the color under the pointer.
void pressesItsKeys(const Journey& journey) {
    const Rect area{420, 330, 640, 470};
    auto before = journey.filesIn(journey.saved).size();
    journey.take(area);
    (void)journey.waitForFiles(before + 1, journey.saved);
    before = journey.filesIn(journey.saved).size();
    glideTo({1200, 800});
    tapWith({VK_LWIN, VK_LSHIFT}, 'S');
    (void)journey.window(L"SnippingView", "the view doesn't come");
    tap('R');
    if (expect(journey.waitForFiles(before + 1, journey.saved) == before + 1, "R takes the last area again")) {
        const auto picture = journey.pictureIn(journey.filesIn(journey.saved).back());
        expect(picture && isCutFrom(*picture, area), "exactly that one");
    }
    const Point at{777, 555};
    tapWith({VK_LWIN, VK_LSHIFT}, 'S');
    (void)journey.window(L"SnippingView", "the view doesn't come");
    glideTo(at);
    sleepFor(300);  // until the panel shows it
    const Point here = pointerNow();
    tap('C');
    expect(waitUntil([] { return seenWindow(L"SnippingView") == nullptr; }, 3000), "C closes the view");
    sleepFor(300);
    std::wstring words;
    if (OpenClipboard(nullptr)) {
        if (HANDLE const data = GetClipboardData(CF_UNICODETEXT)) {
            words = static_cast<const wchar_t*>(GlobalLock(data));
            GlobalUnlock(data);
        }
        CloseClipboard();
    }
    wchar_t wanted[8]{};
    std::swprintf(wanted, std::size(wanted), L"#%06X", colorAt(here.x, here.y) & 0xFFFFFF);
    say("        the clipboard has \"%ls\", and there is %ls\n", words.c_str(), wanted);
    expect(words == wanted, "and has copied the color under the pointer");
    expect(journey.filesIn(journey.saved).size() == before + 1, "without taking a snip");
}

void timesBoth() {
    const snip::SettingsStore store(L"Software\\Snipping");
    const Settings ours = store.load();
    Settings windows = ours;
    windows.takeKeys.isOn = false;
    const auto isOursThere = [] { return seenWindow(L"SnippingView") != nullptr; };
    const auto isWindowsThere = [] {
        HWND const window = FindWindowW(L"Windows.UI.Core.CoreWindow", L"Screen Snipping");
        DWORD cloaked = 1;
        return window && SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof cloaked)) && cloaked == 0;
    };
    std::vector<Speed> speeds[2];
    // In turns, so that both have the same machine.
    for (int i = 0; i < 10; ++i) {
        for (const bool isOurs : {true, false}) {
            isOurs ? store.save(ours, windows) : store.save(windows, ours);
            sleepFor(600);
            speeds[isOurs ? 0 : 1].push_back(timeOne(isOurs ? std::function<bool()>(isOursThere) : isWindowsThere, !isOurs));
        }
    }
    store.save(ours, windows);
    const auto tell = [](const char* whose, std::vector<Speed> all) {
        for (const auto& [what, which] : {std::pair{"window there", &Speed::window}, std::pair{"screen dimmed", &Speed::dimmed}}) {
            std::ranges::sort(all, {}, which);
            say("        %-14s %-14s first quarter %.0f ms, middle %.0f ms, slowest %.0f ms\n", whose, what, all[all.size() / 4].*which,
                all[all.size() / 2].*which, all.back().*which);
        }
        return all;
    };
    const auto own = tell("ours", speeds[0]);
    const auto theirs = tell("Windows'", speeds[1]);
    expect(own[own.size() / 2].dimmed > 0 && own[own.size() / 2].dimmed < theirs[theirs.size() / 2].dimmed, "ours is quicker than Windows' own");
}

// Such a machine starts with a very small one, on which our windows would lie over each other.
void useAUsualScreen() {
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

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc != 3) {
        std::fputs("SnipJourney <folder> <Snipping.exe>\n", stderr);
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
        const Journey journey(folder, fs::absolute(argv[2]));
        say("the screen has %d x %d\n", GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
        journey.start();
        expect(waitUntil([] { return Link::find(Role::App) != nullptr; }, 20000), "the program starts");
        sleepFor(2000);
        const std::pair<const char*, std::function<void()>> steps[]{
            {"One snip", [&] { takesOne(journey); }},
            {"A quick series into a folder", [&] { savesASeries(journey); }},
            {"The whole screen, and nothing", [&] { takesAllOfIt(journey); }},
            {"A pin", [&] { pinsOne(journey); }},
            {"From the preview into File Explorer", [&] { dragsOutOfThePreview(journey); }},
            {"One of the recent snips", [&] { bringsOneBack(journey); }},
            {"The same area, and a color", [&] { pressesItsKeys(journey); }},
            {"Beside Windows' own tool, in turns", [] { timesBoth(); }},
        };
        for (const auto& [name, step] : steps) {
            say("%s\n", name);
            try {
                step();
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
        expect(journey.filesIn(journey.saved).size() >= 20, "and all snips are still there after it has cleaned up");
    }
    say("%d failed\ndone\n", failures);
    CoUninitialize();
    return failures;
}

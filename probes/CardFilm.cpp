// The card between two screens and the picture on the pointer, filmed while Windows moves its windows. Only to
// look at 1.2.0, no part of the app. Runs only on a machine of GitHub's that is thrown away afterwards.
//
//   CardFilm <folder> <SnippingInPictures.exe>

#include "Journey.h"

#include "core/Settings.h"
#include "theme/Look.h"
#include "win/Dpi.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <functional>
#include <optional>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>

using namespace probe;

namespace {

struct Screen {
    Rect area;
    Rect work;
    unsigned dpi = 96;
};

std::vector<Screen> screensNow() {
    std::vector<Screen> all;
    EnumDisplayMonitors(
        nullptr, nullptr,
        [](HMONITOR monitor, HDC, RECT*, LPARAM data) -> BOOL {
            auto& found = *reinterpret_cast<std::vector<Screen>*>(data);
            MONITORINFO about{};
            about.cbSize = sizeof about;
            GetMonitorInfoW(monitor, &about);
            const Screen screen{snip::capture::toRect(about.rcMonitor), snip::capture::toRect(about.rcWork), snip::dpiOf(monitor)};
            found.insert((about.dwFlags & MONITORINFOF_PRIMARY) != 0 ? found.begin() : found.end(), screen);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&all));
    if (all.size() < 2) {
        throw Missing("there is no second screen");
    }
    return all;
}

void savePicture(const Image& image, const fs::path& file) {
    const auto bytes = snip::files::toPng(image);
    std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

// A part of all screens, as Windows puts it together, over and over.
class Eye {
public:
    explicit Eye(const Rect& part) : part_(part), screen_(GetDC(nullptr)), memory_(CreateCompatibleDC(screen_)) {
        BITMAPINFO format{};
        format.bmiHeader = {sizeof(BITMAPINFOHEADER), part.width(), -part.height(), 1, 32, BI_RGB, 0, 0, 0, 0, 0};
        bitmap_ = CreateDIBSection(screen_, &format, DIB_RGB_COLORS, &pixels_, nullptr, 0);
        SelectObject(memory_, bitmap_);
    }
    ~Eye() {
        DeleteDC(memory_);
        DeleteObject(bitmap_);
        ReleaseDC(nullptr, screen_);
    }
    Eye(const Eye&) = delete;
    Eye& operator=(const Eye&) = delete;

    [[nodiscard]] Image look(bool withPointer = false) const {
        BitBlt(memory_, 0, 0, part_.width(), part_.height(), screen_, part_.left, part_.top, SRCCOPY | CAPTUREBLT);
        CURSORINFO cursor{.cbSize = sizeof cursor};
        ICONINFO about{};
        if (withPointer && GetCursorInfo(&cursor) && cursor.flags == CURSOR_SHOWING && GetIconInfo(cursor.hCursor, &about)) {
            DrawIconEx(memory_, cursor.ptScreenPos.x - static_cast<int>(about.xHotspot) - part_.left,
                       cursor.ptScreenPos.y - static_cast<int>(about.yHotspot) - part_.top, cursor.hCursor, 0, 0, 0, nullptr, DI_NORMAL);
            DeleteObject(about.hbmMask);
            DeleteObject(about.hbmColor);
        }
        GdiFlush();
        Image image(static_cast<std::uint32_t>(part_.width()), static_cast<std::uint32_t>(part_.height()));
        std::memcpy(image.pixels().data(), pixels_, image.pixels().size());
        for (std::size_t i = 3; i < image.pixels().size(); i += 4) {
            image.pixels()[i] = std::byte{0xFF};
        }
        return image;
    }

private:
    Rect part_;
    HDC screen_;
    HDC memory_;
    HBITMAP bitmap_ = nullptr;
    void* pixels_ = nullptr;
};

struct Shot {
    Time at;
    Image picture;
};

class Film {
public:
    explicit Film(const Rect& part) : part(part), thread_([this](const std::stop_token& stop) { run(stop); }) {
        while (looks_ == 0) {
            sleepFor(1);
        }
    }
    std::vector<Shot> end() {
        const Time ended = snip::now();
        thread_.request_stop();
        thread_.join();
        const double ms = std::chrono::duration<double, std::milli>(ended - began_).count();
        say("        filmed for %.0f ms with %d looks, one each %.1f ms, %d of them new\n", ms, looks_.load(), ms / looks_.load(), static_cast<int>(shots_.size()));
        return std::move(shots_);
    }

    const Rect part;

private:
    void run(const std::stop_token& stop) {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
        const Eye eye(part);
        while (!stop.stop_requested()) {
            const Time at = snip::now();
            Image picture = eye.look();
            if (shots_.empty() || std::memcmp(shots_.back().picture.pixels().data(), picture.pixels().data(), picture.pixels().size()) != 0) {
                shots_.push_back({at, std::move(picture)});
            }
            ++looks_;
        }
    }

    Time began_ = snip::now();
    std::atomic<int> looks_ = 0;
    std::vector<Shot> shots_;
    std::jthread thread_;
};

double msFrom(Time began, Time at) { return std::chrono::duration<double, std::milli>(at - began).count(); }

// How many pixels there aren't the paper, however far the screen is dimmed just now.
int strangersIn(const Image& picture, const Rect& part, const Rect& where) {
    std::vector<double> factors;
    for (int y = where.top; y < where.bottom; y += std::max(where.height() / 20, 1)) {
        for (int x = where.left; x < where.right; x += std::max(where.width() / 20, 1)) {
            const std::uint32_t seen = pixelOf(picture, x - part.left, y - part.top);
            factors.push_back((seen >> 8 & 0xFF) / static_cast<double>(colorAt(x, y) >> 8 & 0xFF));
        }
    }
    std::ranges::nth_element(factors, factors.begin() + static_cast<std::ptrdiff_t>(factors.size() / 2));
    const double factor = factors[factors.size() / 2];
    int count = 0;
    for (int y = where.top; y < where.bottom; ++y) {
        for (int x = where.left; x < where.right; ++x) {
            const std::uint32_t seen = pixelOf(picture, x - part.left, y - part.top);
            const std::uint32_t paper = colorAt(x, y);
            bool isOther = false;
            for (const int shift : {0, 8, 16}) {
                isOther = isOther || std::abs(static_cast<int>(seen >> shift & 0xFF) - factor * (paper >> shift & 0xFF)) > 8;
            }
            count += isOther ? 1 : 0;
        }
    }
    return count;
}

// The two colors that are snipped. Nothing else on the screen has them.
bool isRed(std::uint32_t color) {
    const int r = color >> 16 & 0xFF, g = color >> 8 & 0xFF, b = color & 0xFF;
    return r > 60 && r > 3 * g && r > 3 * b;
}
bool isBlue(std::uint32_t color) {
    const int r = color >> 16 & 0xFF, g = color >> 8 & 0xFF, b = color & 0xFF;
    return b > 60 && b > 3 * r && b > 2 * g;
}
int countOf(const Image& picture, bool (*is)(std::uint32_t)) {
    int count = 0;
    for (int y = 0; y < static_cast<int>(picture.height()); ++y) {
        for (int x = 0; x < static_cast<int>(picture.width()); ++x) {
            count += is(pixelOf(picture, x, y)) ? 1 : 0;
        }
    }
    return count;
}

// A sheet of one color above the paper
class Sheet {
public:
    Sheet(const Rect& place, COLORREF color) {
        WNDCLASSW description{};
        description.lpfnWndProc = [](HWND window, UINT message, WPARAM wide, LPARAM data) -> LRESULT {
            if (message != WM_ERASEBKGND) {
                return DefWindowProcW(window, message, wide, data);
            }
            RECT all{};
            GetClientRect(window, &all);
            SetDCBrushColor(reinterpret_cast<HDC>(wide), static_cast<COLORREF>(GetWindowLongPtrW(window, GWLP_USERDATA)));
            FillRect(reinterpret_cast<HDC>(wide), &all, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
            return 1;
        };
        description.hInstance = GetModuleHandleW(nullptr);
        description.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        description.lpszClassName = L"ProbeSheet";
        RegisterClassW(&description);
        window_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST, description.lpszClassName, L"", WS_POPUP, place.left, place.top,
                                  place.width(), place.height(), nullptr, nullptr, description.hInstance, nullptr);
        SetWindowLongPtrW(window_, GWLP_USERDATA, static_cast<LONG_PTR>(color));
        SetWindowPos(window_, HWND_TOPMOST, place.left, place.top, place.width(), place.height(), SWP_NOACTIVATE | SWP_SHOWWINDOW);
        UpdateWindow(window_);
        sleepFor(300);
    }
    ~Sheet() { DestroyWindow(window_); }
    Sheet(const Sheet&) = delete;
    Sheet& operator=(const Sheet&) = delete;

private:
    HWND window_ = nullptr;
};

// At most so many of them, spread over the time, and those that are asked for in any case
void keep(const Journey& journey, const std::string& name, const std::vector<Shot>& shots, Time began, double from, double to, std::size_t most,
          const std::vector<std::size_t>& also = {}) {
    std::vector<std::size_t> in;
    for (std::size_t i = 0; i < shots.size(); ++i) {
        if (const double ms = msFrom(began, shots[i].at); ms >= from && ms <= to) {
            in.push_back(i);
        }
    }
    std::vector<std::size_t> kept;
    for (std::size_t i = 0; i < std::min(most, in.size()); ++i) {
        kept.push_back(in[i * in.size() / std::min(most, in.size())]);
    }
    kept.insert(kept.end(), also.begin(), also.begin() + static_cast<std::ptrdiff_t>(std::min<std::size_t>(also.size(), 6)));
    std::ranges::sort(kept);
    kept.erase(std::ranges::unique(kept).begin(), kept.end());
    fs::create_directories(journey.results / "film");
    for (const std::size_t i : kept) {
        char file[160]{};
        std::snprintf(file, sizeof file, "%s %05.0f.png", name.c_str(), msFrom(began, shots[i].at));
        savePicture(shots[i].picture, journey.results / "film" / file);
    }
}

void openViewOn(const Journey& journey, const Screen& screen) {
    glideTo({middleOf(screen.area).x, middleOf(screen.area).y + 100});
    tapWith({VK_LWIN, VK_LSHIFT}, 'S');
    (void)journey.window(L"SnippingView", "the view doesn't come");
    sleepFor(500);
}
// The button is let go by the caller, so that it knows when.
void drawArea(const Rect& area) {
    glideTo({area.left, area.top});
    press();
    glideTo({area.right, area.bottom}, 300);
}

Rect placeOfSheet(const Screen& screen) { return {screen.area.left + 300, screen.area.top + 260, screen.area.left + 900, screen.area.top + 640}; }
Rect within(const Rect& place) { return {place.left + 20, place.top + 20, place.right - 20, place.bottom - 20}; }

// ---- The edge between a screen and the one to the right of it ----

class Border {
public:
    Border(const Journey& journey, const Screen& left)
        : journey_(journey), at_(left.area.right), part_{at_ - 420, left.work.bottom - 460, at_ + 260, left.work.bottom - 1} {}

    // Films while something is done, and looks for anything on the other side.
    void watch(const std::string& name, const std::function<void()>& act, int afterwards, std::size_t most = 8) {
        Film film(part_);
        const Time began = snip::now();
        act();
        sleepFor(afterwards);
        const auto shots = film.end();
        const Rect beyond{at_, part_.top, part_.right, part_.bottom};
        std::vector<std::size_t> wrong;
        int worst = 0;
        for (std::size_t i = 0; i < shots.size(); ++i) {
            if (const int count = strangersIn(shots[i].picture, part_, beyond); count > 0) {
                if (wrong.size() < 5) {
                    say("        %.0f ms: %d pixels beyond the edge\n", msFrom(began, shots[i].at), count);
                }
                wrong.push_back(i);
                worst = std::max(worst, count);
            }
        }
        keep(journey_, name, shots, began, -50, 5000, most, wrong);
        say("        %s: %d of %d pictures have something beyond the edge, at most %d pixels\n", name.c_str(), static_cast<int>(wrong.size()),
            static_cast<int>(shots.size()), worst);
        expect(wrong.empty(), (name + ": nothing of it is on the screen beside it").c_str());
    }

private:
    const Journey& journey_;
    int at_;
    Rect part_;
};

void staysOnItsScreen(const Journey& journey) {
    const auto screens = screensNow();
    for (const Screen& screen : screens) {
        say("        a screen from %d, %d to %d, %d with %u%%\n", screen.area.left, screen.area.top, screen.area.right, screen.area.bottom, screen.dpi * 100 / 96);
    }
    if (screens[1].area.left < screens[0].area.right) {
        say("        nothing is to the right of it\n");
        return;
    }
    Border border(journey, screens[0]);
    const Rect red = placeOfSheet(screens[0]);
    const Sheet sheet(red, RGB(255, 0, 0));
    const auto takeOne = [&] {
        openViewOn(journey, screens[0]);
        drawArea(within(red));
        letGo();
    };
    openViewOn(journey, screens[0]);
    drawArea(within(red));
    border.watch("comes in", [] { letGo(); }, 1200, 14);
    HWND const card = journey.window(L"SnippingPreview", "the preview doesn't come");

    border.watch("pointed at", [&] { glideTo(middleOf(placeOf(card))); }, 600);
    struct Place {
        const char* name;
        double right;
        double down;
    };
    for (const Place& place : {Place{"middle right", 0.98, 0.5}, Place{"upper right", 0.98, 0.3}, Place{"lower right", 0.98, 0.72}, Place{"right corner", 0.985, 0.02},
                               Place{"middle", 0.5, 0.5}, Place{"left", 0.02, 0.5}}) {
        const Rect there = placeOf(card);
        const Point at{there.left + static_cast<int>(there.width() * place.right), there.top + static_cast<int>(there.height() * place.down)};
        glideTo(at);
        sleepFor(400);
        const auto buttons = journey.reader.all(card, UIA_ButtonControlTypeId);
        if (const auto button = std::ranges::find_if(buttons, [&](const auto& each) {
                return at.x >= each.place.left && at.x < each.place.right && at.y >= each.place.top && at.y < each.place.bottom;
            });
            button != buttons.end()) {
            say("        %s: \"%ls\" is there\n", place.name, button->name.c_str());
            continue;
        }
        border.watch(std::string("pressed ") + place.name, [] { sendMouse(MOUSEEVENTF_LEFTDOWN); }, 500);
        border.watch(std::string("pushed aside ") + place.name, [&] {
            glideTo({at.x + 60, at.y}, 200);
            sleepFor(150);
            sendMouse(MOUSEEVENTF_LEFTUP);
        }, 500);
        expect(seenWindow(L"SnippingPreview") != nullptr, "and it is back");
    }
    const Point middle = middleOf(placeOf(card));
    glideTo(middle);
    border.watch("pushed away", [&] {
        press();
        glideTo({middle.x + 260, middle.y}, 200);
        letGo();
    }, 1500, 14);
    expect(waitUntil([] { return seenWindow(L"SnippingPreview") == nullptr; }, 3000), "pushed far enough, it goes");

    takeOne();
    (void)journey.window(L"SnippingPreview", "the preview doesn't come");
    sleepFor(1500);
    const Rect there = placeOf(card);
    glideTo({there.right - 8, middleOf(there).y});
    sleepFor(400);
    border.watch("clicked", [] {
        press();
        letGo();
    }, 700, 14);
    // What it opens comes to the front, over nothing of this.
    HWND const drawing = journey.window(L"SnippingControls", "the window for drawing doesn't come", 20000);
    sleepFor(1500);
    border.watch("comes back", [&] { PostMessageW(drawing, WM_CLOSE, 0, 0); }, 2000, 14);
    expect(waitUntil([] { return seenWindow(L"SnippingControls") == nullptr; }, 5000), "the window for drawing is closed");
}

// ---- From one screen to the other ----

void changesScreens(const Journey& journey) {
    const auto screens = screensNow();
    const std::vector<Rect> places{placeOfSheet(screens[0]), placeOfSheet(screens[1])};
    const Sheet red(places[0], RGB(255, 0, 0));
    const Sheet blue(places[1], RGB(0, 0, 255));
    const auto corner = [&](const Screen& screen) {
        const int width = snip::look::scaled(420, screen.dpi);
        const int height = snip::look::scaled(400, screen.dpi);
        return Rect{screen.work.right - width, screen.work.bottom - height, screen.work.right, screen.work.bottom};
    };
    const auto take = [&](std::size_t i, int pause) {
        openViewOn(journey, screens[i]);
        drawArea(within(places[i]));
        sleepFor(pause);
    };
    take(0, 0);
    letGo();
    (void)journey.window(L"SnippingPreview", "the preview doesn't come");
    struct Round {
        std::size_t to;
        bool isAtOnce;   // while the last card is still coming in
        bool isPointed;  // the pointer was on the card in between, and pressed it
        const char* name;
    };
    int number = 0;
    for (const Round& round : {Round{1, false, false, "to the second"}, Round{0, false, false, "to the first"}, Round{1, false, true, "to the second, after a press"},
                               Round{0, false, true, "to the first, after a press"}, Round{1, true, false, "to the second at once"},
                               Round{0, true, false, "to the first at once"}, Round{1, false, false, "to the second again"},
                               Round{0, false, false, "to the first again"}}) {
        ++number;
        sleepFor(1500);
        if (round.isPointed) {
            const Rect there = placeOf(journey.window(L"SnippingPreview", "the preview isn't there"));
            const Point at{there.left + 6, middleOf(there).y};
            glideTo(at);
            sleepFor(300);
            press();
            sleepFor(300);
            glideTo({at.x + 20, at.y}, 60);  // so that it isn't a click
            letGo();
        }
        if (round.isAtOnce) {
            take(1 - round.to, 0);
            letGo();
            sleepFor(100);
            moveTo(middleOf(screens[round.to].area));
            tapWith({VK_LWIN, VK_LSHIFT}, 'S');
            (void)journey.window(L"SnippingView", "the view doesn't come");
            drawArea(within(places[round.to]));
        } else {
            take(round.to, 200);
        }
        const std::size_t from = 1 - round.to;
        Film old(corner(screens[from]));
        Film next(corner(screens[round.to]));
        const Time began = snip::now();
        letGo();
        sleepFor(1200);
        const auto before = old.end();
        const auto after = next.end();
        const auto wasRed = from == 0 ? isRed : isBlue;
        const auto willBe = round.to == 0 ? isRed : isBlue;
        std::vector<std::size_t> wrongThere;
        int most = 0;
        for (std::size_t i = 0; i < before.size(); ++i) {
            const Rect all = old.part;
            if (msFrom(began, before[i].at) < 0) {
                continue;  // the picture that an area is chosen on has our own card in it here, unlike in the app itself
            }
            if (const int count = strangersIn(before[i].picture, old.part, {all.left, all.top, all.right, all.bottom - 1}); count > 0) {
                wrongThere.push_back(i);
                most = std::max(most, count);
            }
        }
        std::vector<std::size_t> wrongHere;
        double first = -1;
        for (std::size_t i = 0; i < after.size(); ++i) {
            if (msFrom(began, after[i].at) >= 0 && countOf(after[i].picture, wasRed) > 0) {
                wrongHere.push_back(i);
            }
            if (first < 0 && countOf(after[i].picture, willBe) > 50) {
                first = msFrom(began, after[i].at);
            }
        }
        const std::string name = std::to_string(number) + " " + round.name;
        say("        %s: the card is there after %.0f ms; %d pictures of its old place aren't paper alone (at most %d pixels), %d of the new place have the old snip\n",
            name.c_str(), first, static_cast<int>(wrongThere.size()), most, static_cast<int>(wrongHere.size()));
        expect(wrongThere.empty(), "nothing shows for a moment where the last card was");
        expect(first >= 0 && wrongHere.empty(), "and where the new one comes there is only the new snip");
        keep(journey, name + " old place", before, began, -20, 1200, 3, wrongThere);
        keep(journey, name + " new place", after, began, -20, 600, 12, wrongHere);
    }
}

// One snip after the other on one screen, which is what people do all day
void takesOneAfterTheOther(const Journey& journey) {
    const auto screens = screensNow();
    const Rect left = placeOfSheet(screens[0]);
    const Rect right = left.moved(700, 0);
    const Sheet red(left, RGB(255, 0, 0));
    const Sheet blue(right, RGB(0, 0, 255));
    const Rect work = screens[0].work;
    const Rect corner{work.right - 420, work.bottom - 340, work.right, work.bottom};
    openViewOn(journey, screens[0]);
    drawArea(within(left));
    letGo();
    (void)journey.window(L"SnippingPreview", "the preview doesn't come");
    for (int i = 0; i < 6; ++i) {
        const bool isBlueNow = i % 2 == 0;
        sleepFor(i < 4 ? 1500 : 100);
        openViewOn(journey, screens[0]);
        drawArea(within(isBlueNow ? right : left));
        Film film(corner);
        const Time began = snip::now();
        letGo();
        sleepFor(900);
        const auto shots = film.end();
        std::vector<std::size_t> wrong;
        double first = -1;
        double last = -1;
        for (std::size_t each = 0; each < shots.size(); ++each) {
            const double ms = msFrom(began, shots[each].at);
            if (ms < 0) {
                continue;
            }
            if (countOf(shots[each].picture, isBlueNow ? isRed : isBlue) > 0) {
                wrong.push_back(each);
                last = ms;
            }
            if (first < 0 && countOf(shots[each].picture, isBlueNow ? isBlue : isRed) > 50) {
                first = ms;
            }
        }
        say("        the new one is there after %.0f ms; %d pictures have the last snip on the card, until %.0f ms\n", first, static_cast<int>(wrong.size()), last);
        expect(first >= 0 && wrong.empty(), "the card comes in with the new snip on it, and never with the last one");
        keep(journey, "same screen " + std::to_string(i), shots, began, 0, 600, 8, wrong);
    }
}

// How long it takes from the button that is let go to the first bit of the card
void comesQuickly(const Journey& journey) {
    const auto screens = screensNow();
    const Rect work = screens[0].work;
    const Rect edge{work.right - 60, work.bottom - 150, work.right, work.bottom - 60};
    const auto time = [&](const char* name, const Rect& area) {
        std::vector<double> all;
        double looked = 0;
        for (int i = 0; i < 24; ++i) {
            sleepFor(1100);
            glideTo({area.left + 40, area.top + 40}, 100);
            tapWith({VK_LWIN, VK_LSHIFT}, 'S');
            (void)journey.window(L"SnippingView", "the view doesn't come");
            sleepFor(450);
            glideTo({area.left, area.top}, 50);
            press();
            glideTo({area.right, area.bottom}, 200);
            sleepFor(100);
            const Eye eye(edge);
            const Time began = snip::now();
            sendMouse(MOUSEEVENTF_LEFTUP);
            int looks = 0;
            double ms = 0;
            do {
                const Image seen = eye.look();
                ms = msFrom(began, snip::now());
                ++looks;
                if (strangersIn(seen, edge, edge) > 100) {
                    break;
                }
            } while (ms < 2000);
            all.push_back(ms);
            looked += ms / looks;
        }
        std::ranges::sort(all);
        double sum = 0;
        for (const double each : all) {
            sum += each;
        }
        say("        %s: middle %.0f ms, average %.1f ms, from %.0f to %.0f ms, a look each %.1f ms\n", name, all[all.size() / 2], sum / static_cast<double>(all.size()),
            all.front(), all.back(), looked / static_cast<double>(all.size()));
    };
    time("small, 300 x 200", {300, 300, 600, 500});
    time("half of the screen, 960 x 1000", {10, 10, 970, 1010});
    time("nearly all of the first screen, 1900 x 1020", {5, 5, 1905, 1025});
    time("nearly all of both screens", {std::min(screens[0].area.left, screens[1].area.left) + 5, 5, std::max(screens[0].area.right, screens[1].area.right) - 5, 1025});
    time("small again", {300, 300, 600, 500});
}

// ---- The picture on the pointer ----

void hangsOnThePointer(const Journey& journey) {
    const auto screens = screensNow();
    ShellExecuteW(nullptr, L"open", journey.elsewhere.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    HWND const explorer = journey.window(L"CabinetWClass", "File Explorer doesn't open", 20000);
    SetWindowPos(explorer, HWND_TOPMOST, 100, 100, 900, 560, SWP_SHOWWINDOW);
    sleepFor(2500);
    fs::create_directories(journey.results / "drag");
    const auto lookAround = [&](const std::string& name) {
        sleepFor(500);
        const Point at = pointerNow();
        savePicture(Eye({at.x - 260, at.y - 240, at.x + 260, at.y + 120}).look(true), journey.results / "drag" / (name + ".png"));
    };
    std::size_t count = 0;
    for (const bool isFreeform : {false, true}) {
        const std::string kind = isFreeform ? "freeform " : "rectangle ";
        openViewOn(journey, screens[0]);
        if (isFreeform) {
            clickOnTheToolbar(journey, L"Freeform snip");
            const std::vector<Point> corners{{130, 180}, {520, 120}, {840, 260}, {700, 560}, {420, 440}, {180, 600}};
            glideTo(corners.front());
            press();
            for (const Point& each : corners) {
                glideTo(each, 300);
            }
            glideTo(corners.front(), 300);
            letGo();
        } else {
            drawArea({110, 110, 700, 480});
            letGo();
        }
        HWND const card = journey.window(L"SnippingPreview", "the preview doesn't come");
        sleepFor(1800);
        const Rect place = placeOf(card);
        savePicture(Eye(place.grown(16)).look(), journey.results / "drag" / (kind + "card.png"));
        const Point from{place.left + place.width() / 3, middleOf(place).y};
        glideTo(from);
        sleepFor(500);
        savePicture(Eye(place.grown(16)).look(true), journey.results / "drag" / (kind + "card with the pointer.png"));
        Film film({from.x - 420, from.y - 300, from.x + 260, from.y + 140});
        const Time began = snip::now();
        press();
        glideTo({from.x - 160, from.y - 40}, 400);
        sleepFor(500);
        const auto shots = film.end();
        keep(journey, kind + "is lifted", shots, began, 0, 1200, 12);
        glideTo({1300, 500}, 400);
        lookAround(kind + "over what takes no file");
        glideTo({placeOf(explorer).left + 620, placeOf(explorer).top + 380}, 500);
        lookAround(kind + "over File Explorer");
        glideTo({middleOf(screens[1].area).x, middleOf(screens[1].area).y}, 600);
        lookAround(kind + "on the second screen");
        glideTo({placeOf(explorer).left + 600, placeOf(explorer).top + 400}, 600);
        sleepFor(300);
        letGo();
        ++count;
        expect(journey.waitForFiles(count, journey.elsewhere, 6000) == count, (kind + "arrives in File Explorer").c_str());
        sleepFor(800);
        lookAround(kind + "after it was dropped");
        // What is left of a drag would lie over everything.
        expect(seenWindow(L"SysDragImage") == nullptr, "and no picture is left on the pointer");
    }
    // What File Explorer itself has on the pointer over the same paper
    if (const auto files = journey.reader.all(explorer, UIA_ListItemControlTypeId); !files.empty()) {
        glideTo({files.front().place.left + 60, middleOf(files.front().place).y});
        press();
        glideTo({1300, 500}, 600);
        lookAround("File Explorer's own over what takes no file");
        glideTo({placeOf(explorer).left + 600, placeOf(explorer).top + 400}, 600);
        lookAround("File Explorer's own over File Explorer");
        tap(VK_ESCAPE);
        letGo();
        sleepFor(500);
    } else {
        say("        File Explorer names no file\n");
    }
    PostMessageW(explorer, WM_CLOSE, 0, 0);
    sleepFor(1000);
}

// Windows Server moves nothing at first.
void letWindowsMove() {
    BOOL before = FALSE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &before, 0);
    SystemParametersInfoW(SPI_SETCLIENTAREAANIMATION, 0, reinterpret_cast<void*>(TRUE), SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
    ANIMATIONINFO windows{.cbSize = sizeof windows, .iMinAnimate = TRUE};
    SystemParametersInfoW(SPI_SETANIMATION, sizeof windows, &windows, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
    SystemParametersInfoW(SPI_SETDRAGFULLWINDOWS, TRUE, nullptr, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
    BOOL after = FALSE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &after, 0);
    std::printf("animations were %s and are %s\n", before ? "on" : "off", after ? "on" : "off");
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (mayPlayAPerson()) {
        letWindowsMove();
    }
    return play(argc, argv,
                {{"From the button to the card", comesQuickly},
                 {"A folder", [](const Journey& journey) { journey.saveInto(journey.saved); }},
                 {"The same with a folder", comesQuickly},
                 {"At the edge of its screen", staysOnItsScreen},
                 {"One after the other", takesOneAfterTheOther},
                 {"From one screen to the other", changesScreens},
                 {"On the pointer", hangsOnThePointer}},
                1);
}

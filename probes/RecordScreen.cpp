// Does recording the real screen work, does it keep up, and is everything in the GIF where it was?
//
//   RecordScreen [seconds] [frames a second]
//                         records the whole screen. Without numbers for 12 seconds, at 50 frames a second
//   RecordScreen pointer  only where the pointer is, for 10 seconds, while someone uses the PC. Shows
//                         nothing, and reads no picture of the screen: they are all blank
//   RecordScreen made-up  the first with a made-up desktop, to try the checks. Shows nothing. With
//                         "wrong" a single pixel is wrong, which has to be found. With "pointer" the
//                         second, with a pointer that goes round
//   RecordScreen unseen   only shows that the moving clip works, without it reaching the screen
//
// Everything is the app's own but the files: the pictures and the GIF stay in memory, so nothing of
// the screen is ever saved. What it prints are numbers.
//
// So that something moves, it shows a small window above the taskbar for 3 seconds longer, see
// MovingClip.h, and the recorder's own bar and line over that. It presses nothing, moves no mouse,
// takes no focus and doesn't touch the clipboard. If something runs full-screen, or a presentation
// is on, it does nothing and says so.

#include "Desktop.h"
#include "MovingClip.h"
#include "ShownClip.h"

#include "capture/ScreenCapture.h"
#include "recorder/Background.h"
#include "recorder/FrameRenderer.h"
#include "recorder/Recorder.h"
#include "recorder/RecorderBar.h"
#include "recorder/RecordingSession.h"
#include "recorder/ScreenFollower.h"
#include "recorder/gif/EncodingThreads.h"
#include "recorder/gif/GifEncoder.h"
#include "recorder/gif/GifFrames.h"
#include "ui/Canvas.h"
#include "win/PcLock.h"

#include <objbase.h>
#include <psapi.h>
#include <shellapi.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <deque>
#include <exception>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace std::chrono_literals;
using probe::Samples;
using snip::Image;
using snip::Point;
using snip::Rect;
using snip::Time;
using snip::capture::ScreenCapture;
using snip::capture::ScreenPicture;
using snip::recorder::Clip;
using snip::recorder::FrameRenderer;
using snip::recorder::Hundredths;
using snip::recorder::Patch;
using snip::recorder::PictureStore;
using snip::recorder::Recorder;
using snip::recorder::RecorderBar;
using snip::recorder::RecordingEnd;
using snip::recorder::ScreenFollower;
using snip::recorder::gif::EncodingThreads;

namespace {

// As somebody has asked for it.
struct Wish {
    Hundredths step{2};
    std::chrono::seconds length = 12s;
} wish;
constexpr auto PointerLength = 10s;

double ms(Time time) { return std::chrono::duration<double, std::milli>(time).count(); }

class Memory final : public snip::recorder::gif::GifSink {
public:
    Memory() { bytes_.reserve(std::size_t{512} << 20); }  // so that it never has to move
    void append(std::span<const std::byte> bytes) override { bytes_.insert(bytes_.end(), bytes.begin(), bytes.end()); }
    void replaceStart(std::span<const std::byte> bytes) override { std::ranges::copy(bytes, bytes_.begin()); }
    [[nodiscard]] std::span<const std::byte> bytes() const { return bytes_; }

private:
    std::vector<std::byte> bytes_;
};

// Starts this program once more, as the moving clip. It ends by itself.
snip::Handle startClip(const std::wstring& how) {
    wchar_t program[MAX_PATH]{};
    GetModuleFileNameW(nullptr, program, MAX_PATH);
    std::wstring line = L"\"" + std::wstring(program) + L"\" " + how;
    STARTUPINFOW startup{.cb = sizeof startup};
    PROCESS_INFORMATION started{};
    if (!CreateProcessW(program, line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &started)) {
        throw std::runtime_error("the moving clip can't be started");
    }
    CloseHandle(started.hThread);
    return snip::Handle(started.hProcess);
}

// Whether somebody watches, plays or presents something that nothing may cover.
bool mayShowSomething() {
    QUERY_USER_NOTIFICATION_STATE state{};
    if (FAILED(SHQueryUserNotificationState(&state))) {
        return false;
    }
    std::printf("what the person is doing: %d (5 is nothing special)\n", static_cast<int>(state));
    return state == QUNS_ACCEPTS_NOTIFICATIONS || state == QUNS_QUIET_TIME || state == QUNS_APP;
}

double megabytesAtMost() {
    PROCESS_MEMORY_COUNTERS memory{.cb = sizeof memory};
    GetProcessMemoryInfo(GetCurrentProcess(), &memory, sizeof memory);
    return static_cast<double>(memory.PeakWorkingSetSize) / 1024 / 1024;
}

// How busy all cores together were between two calls.
class Load {
public:
    Load() { (void)percent(); }
    double percent() {
        ULARGE_INTEGER idle{};
        ULARGE_INTEGER kernel{};
        ULARGE_INTEGER user{};
        GetSystemTimes(reinterpret_cast<FILETIME*>(&idle), reinterpret_cast<FILETIME*>(&kernel), reinterpret_cast<FILETIME*>(&user));
        const auto all = static_cast<double>(kernel.QuadPart + user.QuadPart);  // the kernel's has the idle one in it
        const auto free = static_cast<double>(idle.QuadPart);
        const double result = 100 * (1 - (free - std::exchange(free_, free)) / std::max(all - std::exchange(all_, all), 1.0));
        return result;
    }

private:
    double all_ = 0;
    double free_ = 0;
};

// ---- Where the pointer was, as Windows tells everyone ----

class PointerWatch {
public:
    struct Seen {
        Time at;
        std::optional<Point> corner;  // of its picture. Nothing while it is hidden
    };

    explicit PointerWatch(std::function<std::optional<Point>()> ask) {
        thread_ = std::jthread([this, ask = std::move(ask)](const std::stop_token& stop) {
            while (!stop.stop_requested()) {
                seen_.push_back({.at = snip::now(), .corner = ask()});
                std::this_thread::sleep_for(5ms);
            }
        });
    }
    std::vector<Seen> stop() {
        thread_.request_stop();
        thread_.join();
        return std::move(seen_);
    }

    static std::optional<Point> askWindows() {
        CURSORINFO cursor{.cbSize = sizeof cursor};
        ICONINFO about{};
        if (!GetCursorInfo(&cursor) || cursor.flags != CURSOR_SHOWING || !GetIconInfo(cursor.hCursor, &about)) {
            return std::nullopt;
        }
        DeleteObject(about.hbmMask);
        DeleteObject(about.hbmColor);
        return Point{cursor.ptScreenPos.x - static_cast<int>(about.xHotspot), cursor.ptScreenPos.y - static_cast<int>(about.yHotspot)};
    }

private:
    std::vector<Seen> seen_;
    std::jthread thread_;
};

// ---- What was recorded ----

struct Recorded {
    Clip clip;
    Time began{};  // when its time started
    Rect screen;
    Rect moving;  // the moving clip on that screen
    std::vector<PointerWatch::Seen> pointer;
};

std::vector<Time> startsOf(const std::vector<Hundredths>& delays) {
    std::vector<Time> starts;
    Time start{0};
    for (const Hundredths delay : delays) {
        starts.push_back(start);
        start += delay;
    }
    return starts;
}

std::vector<Hundredths> delaysOf(const Clip& clip) {
    std::vector<Hundredths> delays;
    std::ranges::transform(clip.frames, std::back_inserter(delays), [](const auto& frame) { return frame.delay; });
    return delays;
}

// The clock in the clip against the times of the frames. Both come from the same clock of Windows.
void checkTimes(const Recorded& recorded) {
    const Clip& clip = recorded.clip;
    const auto starts = startsOf(delaysOf(clip));
    const snip::recorder::Area place{static_cast<std::uint32_t>(recorded.moving.left), static_cast<std::uint32_t>(recorded.moving.top),
                                     static_cast<std::uint32_t>(recorded.moving.left + probe::ClockWidth),
                                     static_cast<std::uint32_t>(recorded.moving.top + probe::Square)};
    Image image(place.width(), place.height());
    Samples late("from the clip's clock to the frame's time");
    std::size_t withClock = 0;
    std::size_t backwards = 0;
    int largestError = 0;
    std::optional<std::uint32_t> before;
    std::optional<std::pair<Time, std::uint32_t>> first;
    std::optional<std::pair<Time, std::uint32_t>> last;
    for (std::size_t i = 0; i < clip.frames.size(); ++i) {
        clip.store->read(*clip.frames[i].picture, place, image);
        const probe::ClockReading reading = probe::readClock(image, 0, 0);
        largestError = std::max(largestError, reading.largestError);
        if (!reading.hundredths) {
            continue;
        }
        ++withClock;
        backwards += before && static_cast<std::int16_t>(*reading.hundredths - *before) < 0 ? 1U : 0U;
        before = reading.hundredths;
        if (i == 0) {
            continue;  // the GIF begins with it, however long the screen took to show it
        }
        const auto shown = static_cast<std::uint32_t>((recorded.began + starts[i]) / 10ms);
        late.add(static_cast<double>(static_cast<std::int16_t>(shown - *reading.hundredths)) * 10);
        last = {starts[i], *reading.hundredths};
        first = first ? first : last;
    }
    std::printf("the clip's clock is where it should be in %zu of %zu frames, its colors are off by at most %d, and it goes back %zu times\n",
                withClock, clip.frames.size(), largestError, backwards);
    late.print();
    if (first && last->first > first->first) {
        const double clock = static_cast<std::uint16_t>(last->second - first->second) * 10.0;
        std::printf("speed: %.0f ms on the clip's clock are %.0f ms in the GIF, %.4f times\n", clock, ms(last->first - first->first),
                    ms(last->first - first->first) / clock);
    }
}

// Our bar and the line lay over the strip of one color. Anything else there would be them.
void checkStrip(const Recorded& recorded) {
    const Clip& clip = recorded.clip;
    const auto left = static_cast<std::uint32_t>(recorded.moving.left);
    const auto top = static_cast<std::uint32_t>(recorded.moving.top + probe::PhotoHeight);
    const snip::recorder::Area strip{left, top, left + probe::ClipWidth, top + probe::StripHeight};
    Image image(strip.width(), strip.height());
    std::size_t foreign = 0;
    for (const auto& frame : clip.frames) {
        clip.store->read(*frame.picture, strip, image);
        const std::span pixels(reinterpret_cast<const std::uint32_t*>(image.pixels().data()), image.pixels().size() / 4);
        foreign += std::ranges::all_of(pixels, [](std::uint32_t pixel) { return (pixel & 0xFFFFFF) == probe::StripColor; }) ? 0U : 1U;
    }
    std::printf("something else than the strip's color is in %zu of %zu frames (our bar and line, if any)\n", foreign, clip.frames.size());
}

struct Difference {
    std::size_t pixels = 0;
    Rect where{INT_MAX, INT_MAX, 0, 0};
};
Difference differenceOf(const Image& one, const Image& other) {
    Difference result;
    for (std::uint32_t y = 0; y < one.height(); ++y) {
        const auto* const a = reinterpret_cast<const std::uint32_t*>(one.row(y).data());
        const auto* const b = reinterpret_cast<const std::uint32_t*>(other.row(y).data());
        for (std::uint32_t x = 0; x < one.width(); ++x) {
            if ((a[x] ^ b[x]) & 0xFFFFFF) {
                ++result.pixels;
                const auto at = Point{static_cast<int>(x), static_cast<int>(y)};
                result.where = {std::min(result.where.left, at.x), std::min(result.where.top, at.y),
                                std::max(result.where.right, at.x + 1), std::max(result.where.bottom, at.y + 1)};
            }
        }
    }
    return result;
}

void checkPointer(const Recorded& recorded) {
    const Clip& clip = recorded.clip;
    const auto starts = startsOf(delaysOf(clip));
    std::size_t withPointer = 0;
    std::size_t inPlace = 0;
    std::size_t missing = 0;
    for (std::size_t i = 0; i < clip.frames.size(); ++i) {
        const auto& pointer = clip.frames[i].pointer;
        const Time at = recorded.began + starts[i];
        const auto isAbout = [&](const PointerWatch::Seen& seen) { return seen.at > at - 60ms && seen.at < at + 60ms; };
        if (!pointer.shape) {
            missing += std::ranges::any_of(recorded.pointer, [&](const auto& seen) {
                return isAbout(seen) && seen.corner && recorded.screen.left <= seen.corner->x && seen.corner->x < recorded.screen.right;
            }) ? 1U : 0U;
            continue;
        }
        ++withPointer;
        inPlace += std::ranges::any_of(recorded.pointer, [&](const auto& seen) {
            return isAbout(seen) && seen.corner && seen.corner->x - recorded.screen.left == pointer.left &&
                   seen.corner->y - recorded.screen.top == pointer.top;
        }) ? 1U : 0U;
    }
    std::printf("the pointer is in %zu of %zu frames, in %zu of them where Windows had it, and missing in %zu\n", withPointer,
                clip.frames.size(), inPlace, missing);

    // The pixels with and without it, in some of the frames.
    Clip without = clip;
    without.view.showsPointer = false;
    FrameRenderer shows(clip);
    FrameRenderer hides(without);
    std::size_t looked = 0;
    std::size_t drawn = 0;
    std::size_t outside = 0;
    for (std::size_t i = 0; i < clip.frames.size(); i += std::max<std::size_t>(clip.frames.size() / 12, 1)) {
        const auto& frame = clip.frames[i];
        if (!frame.pointer.shape) {
            continue;
        }
        ++looked;
        const Difference difference = differenceOf(shows.render(frame), hides.render(frame));
        const auto covered = frame.pointer.area();
        const Rect place{static_cast<int>(covered.left), static_cast<int>(covered.top), static_cast<int>(covered.right), static_cast<int>(covered.bottom)};
        drawn += difference.pixels > 0 ? 1U : 0U;
        outside += difference.pixels > 0 && difference.where.intersected(place) != difference.where ? 1U : 0U;
        if (looked == 1) {
            std::printf("it changes %zu pixels in a part of %d x %d\n", difference.pixels, difference.where.width(), difference.where.height());
        }
    }
    std::printf("of %zu frames looked at it is drawn in %zu, and anything beside its place has changed in %zu\n", looked, drawn, outside);
}

// While it moves. Windows tells its place in two ways, and neither says when that was, so the best
// match within a tenth of a second counts.
void checkMovingPointer(const Recorded& recorded) {
    const auto starts = startsOf(delaysOf(recorded.clip));
    Samples away("pixels");
    Samples late("the frame's time after that");
    std::size_t exact = 0;
    std::size_t hidden = 0;
    std::set<std::pair<int, int>> places;
    std::set<const void*> shapes;
    for (std::size_t i = 1; i < recorded.clip.frames.size(); ++i) {  // the GIF begins with the first, whenever that came
        const auto& pointer = recorded.clip.frames[i].pointer;
        if (!pointer.shape) {
            ++hidden;
            continue;
        }
        places.emplace(pointer.left, pointer.top);
        shapes.insert(pointer.shape.get());
        const Time at = recorded.began + starts[i];
        double nearest = 1e9;
        Time lag{0};
        for (const auto& seen : recorded.pointer) {
            if (!seen.corner || seen.at < at - 100ms || seen.at > at + 100ms) {
                continue;
            }
            const double distance = std::hypot(seen.corner->x - recorded.screen.left - pointer.left, seen.corner->y - recorded.screen.top - pointer.top);
            const auto isCloser = distance < nearest || (distance == nearest && std::chrono::abs(at - seen.at) < std::chrono::abs(lag));
            if (isCloser) {
                nearest = distance;
                lag = at - seen.at;
            }
        }
        if (nearest < 1e9) {
            away.add(nearest);
            late.add(ms(lag));
            exact += nearest == 0 ? 1U : 0U;
        }
    }
    std::printf("%zu frames, the pointer was in %zu places with %zu shapes, and hidden in %zu frames\n", recorded.clip.frames.size(), places.size(),
                shapes.size(), hidden);
    if (places.size() < 20) {
        std::puts("it hardly moved, so this says nothing");
    }
    if (away.empty()) {
        return;
    }
    std::printf("exactly where Windows had it in %zu, away from there by %.0f pixels in the middle, %.0f in 95 of 100, and %.0f at most\n", exact,
                away.percentile(50), away.percentile(95), away.percentile(100));
    late.print();
}

// The finished GIF, as Windows' own decoder reads it, against what was recorded.
void checkGif(const Recorded& recorded, std::span<const std::byte> file) {
    const Clip& clip = recorded.clip;
    snip::recorder::gif::GifFrames gif(file);
    Hundredths length{0};
    for (const Hundredths delay : gif.delays()) {
        length += delay;
    }
    const auto starts = startsOf(delaysOf(clip));
    const auto gifStarts = startsOf(gif.delays());
    FrameRenderer renderer(clip);
    Samples reading("read a frame of the GIF");
    std::size_t rightSize = 0;
    std::size_t rightClock = 0;
    int farthest = 0;
    double sum = 0;
    std::size_t frame = 0;
    for (std::size_t i = 0; i < gifStarts.size(); ++i) {
        while (frame + 1 < starts.size() && starts[frame + 1] <= gifStarts[i]) {
            ++frame;
        }
        const Time start = snip::now();
        const Image& shown = gif.picture(i);
        reading.add(ms(snip::now() - start));
        const Image& expected = renderer.render(clip.frames[frame]);
        if (shown.width() != expected.width() || shown.height() != expected.height()) {
            continue;
        }
        ++rightSize;
        const auto clock = probe::readClock(shown, recorded.moving.left, recorded.moving.top);
        rightClock += clock.hundredths && clock.hundredths == probe::readClock(expected, recorded.moving.left, recorded.moving.top).hundredths ? 1U : 0U;
        int step = 0;
        std::uint64_t steps = 0;
        const auto a = shown.pixels();
        const auto b = expected.pixels();
        for (std::size_t at = 0; at < a.size(); ++at) {
            const int one = at % 4 == 3 ? 0 : std::abs(std::to_integer<int>(a[at]) - std::to_integer<int>(b[at]));
            step = std::max(step, one);
            steps += static_cast<std::uint64_t>(one);
        }
        farthest = std::max(farthest, step);
        sum += static_cast<double>(steps) / (static_cast<double>(a.size()) * 3 / 4);
    }
    std::printf("GIF: %zu frames, %.2f s long (recorded %zu, %.2f s), the right size in %zu, the right time on the clip's clock in %zu\n",
                gif.delays().size(), static_cast<double>(length.count()) / 100, clip.frames.size(),
                static_cast<double>(clip.length().count()) / 100, rightSize, rightClock);
    std::printf("its colors are off by %.2f on average and by %d at most, of 255\n", sum / static_cast<double>(std::max<std::size_t>(rightSize, 1)), farthest);
    reading.print();
}

// ---- Where the pictures come from ----

struct Desk {
    snip::capture::Screen screen;
    Rect moving;  // on the desktop
    std::function<std::shared_ptr<void>(snip::capture::Follower&)> follow;
    ScreenFollower::ReadPart read;
    std::function<std::optional<Point>()> pointer;
    std::function<bool()> isLocked;
    bool showsBar = false;
    bool isOnlyPointer = false;
};

// ---- Our own windows ----

BOOL CALLBACK addOurs(HWND window, LPARAM all) {
    DWORD process = 0;
    GetWindowThreadProcessId(window, &process);
    wchar_t name[64]{};
    GetClassNameW(window, name, 64);
    if (process == GetCurrentProcessId() && std::wstring_view(name).starts_with(L"SnipRecording") && IsWindowVisible(window)) {
        reinterpret_cast<std::vector<HWND>*>(all)->push_back(window);
    }
    return TRUE;
}

// Whether they really lie over the strip, for else it would say nothing that they aren't in the
// recording.
void checkOurWindows(const Rect& strip, HWND focusBefore) {
    std::vector<HWND> ours;
    EnumWindows(addOurs, reinterpret_cast<LPARAM>(&ours));
    std::size_t inside = 0;
    std::size_t above = 0;
    std::size_t leftOut = 0;
    HWND const clip = FindWindowW(probe::ClipWindow, nullptr);
    for (HWND const window : ours) {
        RECT place{};
        GetWindowRect(window, &place);
        inside += snip::capture::toRect(place).intersected(strip) == snip::capture::toRect(place) ? 1U : 0U;
        DWORD cloaked = 0;
        DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
        bool isAbove = cloaked == 0;
        for (HWND each = clip; isAbove && each; each = GetWindow(each, GW_HWNDNEXT)) {
            isAbove = each != window;  // what comes after the clip lies under it
        }
        above += isAbove ? 1U : 0U;
        DWORD affinity = 0;
        GetWindowDisplayAffinity(window, &affinity);
        leftOut += affinity == WDA_EXCLUDEFROMCAPTURE ? 1U : 0U;
    }
    std::printf("our bar and line: %zu windows, %zu whole over the strip, %zu above the clip, %zu left out of pictures by Windows, the focus %s\n",
                ours.size(), inside, above, leftOut, GetForegroundWindow() == focusBefore ? "stayed" : "HAS MOVED");
}

void handleMessages(Time until) {
    while (snip::now() < until) {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(until - snip::now()).count();
        MsgWaitForMultipleObjects(0, nullptr, FALSE, static_cast<DWORD>(std::clamp<long long>(left, 1, 50)), QS_ALLINPUT);
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
}

// The bar beside an area in the middle of the strip, so that all of it lies there.
std::unique_ptr<RecorderBar> showBar(const Desk& desk, const Rect& strip, snip::ui::Fonts& fonts, Recorder& recorder) {
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    constexpr int Width = 480;
    const int left = strip.left + (strip.width() - Width) / 2;
    const Rect area{left, strip.top + 30, left + Width, strip.top + 80};
    const RecorderBar::Place place{
        .area = area, .screen = desk.screen.area, .workArea = snip::capture::toRect(work), .dpi = GetDpiForSystem()};
    const auto facts = [&recorder] {
        const Recorder::Progress progress = recorder.progress();
        return RecorderBar::Facts{.length = progress.length, .frames = progress.frames, .framesPerSecond = progress.framesPerSecond};
    };
    auto bar = std::make_unique<RecorderBar>(
        place, RecorderBar::Options{}, fonts, facts,
        RecorderBar::Actions{.press = [](auto, auto) {}, .moveArea = [place](const Rect&, snip::Point) { return place; }});
    bar->show();
    return bar;
}

void record(const Desk& desk) {
    const Rect whole = desk.screen.area;
    const Rect part = snip::recorder::partOfPicture(whole, whole);
    snip::recorder::BackgroundThreads background;  // as in the app
    const auto joinBackground = [&background] { background.join(); };

    Samples reading("read one picture");
    Samples storing("store one picture");
    std::optional<Time> firstPicture;
    std::promise<Clip> kept;
    std::promise<Time> written;
    std::optional<RecordingEnd> endedBy;
    Memory gif;
    EncodingThreads threads(EncodingThreads::countFor(std::thread::hardware_concurrency()), joinBackground);
    Recorded recorded{.screen = whole, .moving = desk.moving.moved(-whole.left, -whole.top)};
    recorded.began = snip::now();
    Recorder recorder({.store = std::make_shared<PictureStore>(static_cast<std::uint32_t>(part.width()),
                                                               static_cast<std::uint32_t>(part.height())),
                       .step = wish.step,
                       .redraw = desk.screen.redraw,
                       .now = [] { return Recorder::Moment{.time = snip::now()}; },
                       .prepareWriting = joinBackground,
                       .prepareKeeping = snip::recorder::workBeforeOthers,
                       .stored = [&](std::chrono::nanoseconds took) { storing.add(ms(took)); }},
                      gif, threads,
                      {.ended = [&](RecordingEnd reason) { endedBy = reason; },
                       .kept = [&](Clip clip, const std::exception_ptr&) { kept.set_value(std::move(clip)); },
                       .written = [&](const std::exception_ptr&) { written.set_value(snip::now()); }});
    ScreenFollower follower(recorder, part, whole, [&](const ScreenPicture& picture, const Rect& where, Patch& tiles) {
        const Time start = snip::now();
        desk.read(picture, where, tiles);
        const Time end = snip::now();
        reading.add(ms(end - start));
        if (!firstPicture) {
            firstPicture = end;
        }
    }, desk.isLocked);

    Load load;
    PointerWatch pointer(desk.pointer);
    {
        const Rect strip{desk.moving.left, desk.moving.top + probe::PhotoHeight, desk.moving.right, desk.moving.bottom};
        const auto following = desk.follow(follower);
        HWND const focus = GetForegroundWindow();
        snip::ui::Fonts fonts;
        const auto bar = desk.showsBar ? showBar(desk, strip, fonts, recorder) : nullptr;
        if (bar) {
            handleMessages(recorded.began + 1s);
            checkOurWindows(strip, focus);
        }
        handleMessages(recorded.began + (desk.isOnlyPointer ? PointerLength : wish.length));
    }
    const Time stopped = snip::now();
    recorder.stop(stopped);
    background.hurry(true);
    recorded.pointer = pointer.stop();
    const double busy = load.percent();
    recorded.clip = kept.get_future().get();
    const Clip& clip = recorded.clip;
    const Time finished = written.get_future().get();

    std::printf("the whole screen, %d x %d, %d frames a second for %lld s, with all cores %.0f %% busy\n", whole.width(), whole.height(),
                100 / wish.step.count(), static_cast<long long>(wish.length.count()), busy);
    if (desk.isOnlyPointer) {
        checkMovingPointer(recorded);
        return;
    }
    if (firstPicture) {
        std::printf("first picture %.1f ms after the start\n", ms(*firstPicture - recorded.began));
    }
    const Recorder::Effort effort = recorder.effort();
    std::printf("%d frames taken, %d replaced by a newer one, %d pictures read. There is room for %d in that time\n", effort.frames, effort.leftOut,
                effort.read, static_cast<int>(wish.length / wish.step));
    reading.print();
    storing.print();
    Samples shown("time from one frame to the next");
    std::size_t onTime = 0;
    for (const auto& frame : clip.frames) {
        shown.add(static_cast<double>(frame.delay.count()) * 10);
        onTime += frame.delay == wish.step ? 1U : 0U;
    }
    shown.print();
    std::printf("%zu frames, %zu of them shown for exactly one step, %.2f s long\n", clip.frames.size(), onTime,
                static_cast<double>(clip.length().count()) / 100);
    std::printf("GIF of %.1f MB, ready %.0f ms after Stop\n", static_cast<double>(gif.bytes().size()) / 1024 / 1024, ms(finished - stopped));
    std::printf("memory in use at its highest %.0f MB, of which %.0f MB for the pictures, which the app keeps in a file\n",
                megabytesAtMost(), static_cast<double>(clip.store->bytesUsed()) / 1024 / 1024);
    if (endedBy) {
        std::printf("it ended by itself, reason %d\n", static_cast<int>(*endedBy));
    }
    std::puts("the recording is over, the screen is free again");
    std::fflush(stdout);

    checkTimes(recorded);
    checkStrip(recorded);
    checkPointer(recorded);
    checkGif(recorded, gif.bytes());
}

// ---- A desktop that only exists in memory ----

class MadeUpDesktop {
public:
    static constexpr Rect Screen{0, 0, 1920, 1080};
    static constexpr Rect Moving{1104, 394, 1104 + probe::ClipWidth, 394 + probe::ClipHeight};

    // If something is wrong, one pixel over the strip is, from the sixth second on.
    MadeUpDesktop(bool isWrong, bool pointerMoves) : isWrong_(isWrong), pointerMoves_(pointerMoves) {}

    Desk desk() {
        return {.screen = {.name = L"made up", .area = Screen, .redraw = 13ms, .turn = {}, .adapter = {}, .output = {}},
                .moving = Moving,
                .follow = [this](snip::capture::Follower& follower) -> std::shared_ptr<void> {
                    return std::make_shared<std::jthread>([this, &follower](const std::stop_token& stop) { run(follower, stop); });
                },
                .read = [this](const ScreenPicture& picture, const Rect&, Patch& tiles) {
                    const std::lock_guard lock(mutex_);
                    const auto found = std::ranges::find(pictures_, picture.appeared, [](const auto& each) { return each.first; });
                    tiles.fill(found == pictures_.end() ? pictures_.back().second : found->second);
                },
                .pointer = [this] { return std::optional(pointerAt(snip::now())); },
                .isLocked = [] { return false; },
                .isOnlyPointer = pointerMoves_};
    }

private:
    [[nodiscard]] Point pointerAt(Time time) const {
        const double turns = pointerMoves_ ? std::chrono::duration<double>(time).count() * 3 : 0;
        return {600 + static_cast<int>(200 * std::cos(turns)), 300 + static_cast<int>(200 * std::sin(turns))};
    }

    void run(snip::capture::Follower& follower, const std::stop_token& stop) {
        const Image photo = probe::photoForClip();
        const auto shape = std::make_shared<const snip::capture::PointerShape>(snip::capture::PointerShape{
            .kind = snip::capture::PointerShape::Kind::Color, .width = 16, .height = 16, .stride = 64, .hotspot = {},
            .bytes = std::vector<std::byte>(std::size_t{16} * 64, std::byte{0xFF})});
        Image desktop(Screen.width(), Screen.height());
        probe::fill(desktop, Screen, 0x506070);
        const Time start = snip::now();
        for (int frame = 0; !stop.stop_requested(); ++frame) {
            const Time time = snip::now();
            probe::paintClip(desktop, Moving.left, Moving.top, photo, frame, time);
            if (isWrong_ && time - start > 6s) {
                probe::fill(desktop, {1300, 900, 1301, 901}, 0xFFFFFF);
            }
            {
                const std::lock_guard lock(mutex_);
                pictures_.emplace_back(time, desktop);
                if (pictures_.size() > 6) {
                    pictures_.pop_front();
                }
            }
            const auto picture = std::make_shared<const ScreenPicture>(ScreenPicture{.texture = nullptr, .screen = Screen, .appeared = time});
            const std::vector<Rect> changed{Moving};
            const Point corner = pointerAt(time);
            follower.take({.picture = picture, .pictureChanged = true, .changed = changed, .pointer = {.shape = shape, .corner = corner, .visible = true}});
            std::this_thread::sleep_until(std::chrono::steady_clock::now() + std::max<Time>(20ms - (snip::now() - time), 1ms));
        }
    }

    bool isWrong_;
    bool pointerMoves_;
    std::mutex mutex_;
    std::deque<std::pair<Time, Image>> pictures_;
};

}  // namespace

int main(int argc, char** argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const std::string how = argc > 1 ? argv[1] : "";
    if (how == "clip" || how == "clip-unseen") {
        return probe::showMovingClip(how == "clip-unseen", argc > 2 ? std::chrono::seconds(std::atoi(argv[2])) : probe::ClipLasts);
    }
    if (const int seconds = std::atoi(how.c_str()); seconds > 0) {
        wish.length = std::chrono::seconds(std::min(seconds, 120));
        wish.step = Hundredths{100 / std::clamp(argc > 2 ? std::atoi(argv[2]) : 50, 1, 50)};
    }
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) {
        return 1;
    }
    try {
        if (how == "made-up") {
            const std::string more = argc > 2 ? argv[2] : "";
            MadeUpDesktop desktop(more == "wrong", more == "pointer");
            record(desktop.desk());
            return 0;
        }
        if (how == "pointer") {
            probe::requireVisibleDesktop();
            const auto screens = snip::capture::findScreens();
            ScreenCapture capture(snip::graphics::createDevice(screens.at(0).adapter.Get()), screens.at(0));
            record({.screen = screens.at(0),
                    .moving = {},
                    .follow = [&](snip::capture::Follower& follower) -> std::shared_ptr<void> {
                        return std::make_shared<ScreenCapture::Following>(capture.follow(follower));
                    },
                    // What the screen shows is nobody's business here.
                    .read = [](const ScreenPicture&, const Rect& where, Patch& tiles) {
                        tiles.fill(Image(static_cast<std::uint32_t>(where.width()), static_cast<std::uint32_t>(where.height())));
                    },
                    .pointer = PointerWatch::askWindows,
                    .isLocked = snip::isPcLocked,
                    .isOnlyPointer = true});
            return 0;
        }
        const bool isUnseen = how == "unseen";
        if (!isUnseen) {
            probe::requireVisibleDesktop();
            if (!mayShowSomething()) {
                std::puts("not now");
                return 3;
            }
        }
        const snip::Handle moving = startClip((isUnseen ? L"clip-unseen " : L"clip ") + std::to_wstring((wish.length + 3s).count()));
        HWND window = nullptr;
        for (int i = 0; i < 1000 && !window; ++i) {
            Sleep(10);
            window = FindWindowW(probe::ClipWindow, nullptr);
        }
        RECT place{};
        if (!window || !GetWindowRect(window, &place)) {
            throw std::runtime_error("the moving clip isn't there");
        }
        Sleep(300);
        std::printf("the clip is at %ld, %ld, and has %s focus\n", place.left, place.top, GetForegroundWindow() == window ? "the" : "no");
        if (!isUnseen) {
            const auto screens = snip::capture::findScreens();
            const auto device = snip::graphics::createDevice(screens.at(0).adapter.Get());
            ScreenCapture capture(device, screens.at(0));
            snip::capture::PictureReader reader(device);
            record({.screen = screens.at(0),
                    .moving = snip::capture::toRect(place),
                    .follow = [&](snip::capture::Follower& follower) -> std::shared_ptr<void> {
                        return std::make_shared<ScreenCapture::Following>(capture.follow(follower));
                    },
                    .read = [&](const ScreenPicture& picture, const Rect& where, Patch& tiles) { snip::recorder::readTiles(reader, picture, where, tiles); },
                    .pointer = PointerWatch::askWindows,
                    .isLocked = snip::isPcLocked,
                    .showsBar = true});
        }
        const bool hasEnded = WaitForSingleObject(moving.get(), 20000) == WAIT_OBJECT_0;
        std::printf("the clip has %s\n", hasEnded && !FindWindowW(probe::ClipWindow, nullptr) ? "gone" : "NOT gone");
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    return 0;
}

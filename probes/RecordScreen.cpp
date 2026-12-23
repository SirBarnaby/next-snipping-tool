// Does recording the real screen keep up, and how even are the frames?
//
//   RecordScreen          records the whole screen for 12 seconds, at 50 frames a second
//   RecordScreen unseen   only shows that the moving clip works, without it reaching the screen
//
// Everything is the app's own but the files: the pictures stay in memory and the GIF is counted
// and thrown away, so nothing of the screen is ever saved.
//
// So that something moves, it shows a small window above the taskbar for 15 seconds, see
// MovingClip.h. It presses nothing, takes no focus and doesn't touch the clipboard. If something
// runs full-screen, or a presentation is on, it does nothing and says so.

#include "Desktop.h"
#include "MovingClip.h"

#include "capture/ScreenCapture.h"
#include "recorder/NoticeWindow.h"
#include "recorder/Recorder.h"
#include "recorder/ScreenFollower.h"
#include "recorder/gif/EncodingThreads.h"
#include "recorder/gif/GifEncoder.h"

#include <psapi.h>
#include <shellapi.h>

#include <chrono>
#include <cstddef>
#include <cstring>
#include <exception>
#include <future>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>

using namespace std::chrono_literals;
using probe::Samples;
using snip::Image;
using snip::Rect;
using snip::Time;
using snip::capture::ScreenCapture;
using snip::capture::ScreenPicture;
using snip::recorder::Clip;
using snip::recorder::Hundredths;
using snip::recorder::PictureStore;
using snip::recorder::Recorder;
using snip::recorder::RecordingEnd;
using snip::recorder::ScreenFollower;
using snip::recorder::gif::EncodingThreads;

namespace {

double ms(Time time) { return std::chrono::duration<double, std::milli>(time).count(); }

// Only counts what the GIF would have been.
class Counter final : public snip::recorder::gif::GifSink {
public:
    void append(std::span<const std::byte> bytes) override { size_ += bytes.size(); }
    void replaceStart(std::span<const std::byte>) override {}
    [[nodiscard]] double megabytes() const { return static_cast<double>(size_) / 1024 / 1024; }

private:
    std::size_t size_ = 0;
};

// Starts this program once more, as the moving clip. It ends by itself.
snip::Handle startClip(const wchar_t* how) {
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
    return static_cast<double>(memory.PeakPagefileUsage) / 1024 / 1024;
}

// In how many frames the clip's mark is where it stood on the screen.
std::size_t framesWithClip(const Clip& clip, const Rect& mark, const Rect& whole) {
    const snip::recorder::Area place{static_cast<std::uint32_t>(mark.left - whole.left), static_cast<std::uint32_t>(mark.top - whole.top),
                                     static_cast<std::uint32_t>(mark.right - whole.left), static_cast<std::uint32_t>(mark.bottom - whole.top)};
    std::size_t count = 0;
    Image image(place.width(), place.height());
    for (const auto& frame : clip.frames) {
        clip.store->read(*frame.picture, place, image);
        std::uint32_t color = 0;
        std::memcpy(&color, &image.row(place.height() / 2)[place.width() / 2 * 4], 4);
        count += (color & 0xFFFFFF) == probe::ClipMark ? 1U : 0U;
    }
    return count;
}

void record(ScreenCapture& capture, const snip::graphics::Device& device, const Rect& whole, const Rect& mark) {
    constexpr Hundredths Step{2};
    constexpr auto Length = 12s;
    const double before = megabytesAtMost();
    const snip::capture::Screen screen = capture.screen();
    const Rect part = snip::recorder::partOfPicture(whole, screen.area);
    const auto workInTheBackground = [] { SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL); };

    Samples reading("read one picture");
    Samples storing("store one picture");
    std::optional<Time> firstPicture;
    std::promise<Clip> kept;
    std::promise<Time> written;
    std::optional<RecordingEnd> endedBy;
    snip::capture::PictureReader reader(device);
    Counter gif;
    EncodingThreads threads(EncodingThreads::countFor(std::thread::hardware_concurrency()), workInTheBackground);
    Recorder recorder({.store = std::make_shared<PictureStore>(static_cast<std::uint32_t>(part.width()),
                                                               static_cast<std::uint32_t>(part.height())),
                       .step = Step,
                       .redraw = screen.redraw,
                       .now = [] { return Recorder::Moment{.time = snip::now()}; },
                       .prepareWriting = workInTheBackground,
                       .stored = [&](std::chrono::nanoseconds took) { storing.add(ms(took)); }},
                      gif, threads,
                      {.ended = [&](RecordingEnd reason) { endedBy = reason; },
                       .kept = [&](Clip clip, const std::exception_ptr&) { kept.set_value(std::move(clip)); },
                       .written = [&](const std::exception_ptr&) { written.set_value(snip::now()); }});
    ScreenFollower follower(recorder, part, screen.area, [&](const ScreenPicture& picture, const Rect& where, Image reuse) {
        const Time start = snip::now();
        Image image = reader.read(picture, where, std::move(reuse));
        const Time end = snip::now();
        reading.add(ms(end - start));
        if (!firstPicture) {
            firstPicture = end;
        }
        return image;
    }, snip::recorder::isPcLocked);

    const Time started = snip::now();
    {
        const auto following = capture.follow(follower);
        std::this_thread::sleep_for(Length);
    }
    const Time stopped = snip::now();
    recorder.stop(stopped);
    const Clip clip = kept.get_future().get();
    const Time finished = written.get_future().get();

    std::printf("the whole screen, %d x %d, 50 frames a second\n", whole.width(), whole.height());
    if (firstPicture) {
        std::printf("first picture %.1f ms after the start\n", ms(*firstPicture - started));
    }
    const Recorder::Effort effort = recorder.effort();
    std::printf("%d frames taken, %d replaced by a newer one, %d pictures read\n", effort.frames, effort.leftOut, effort.read);
    reading.print();
    storing.print();
    Samples shown("time from one frame to the next");
    std::size_t onTime = 0;
    for (const auto& frame : clip.frames) {
        shown.add(static_cast<double>(frame.delay.count()) * 10);
        onTime += frame.delay == Step ? 1U : 0U;
    }
    shown.print();
    std::printf("%zu frames in the GIF, %zu of them shown for exactly one step, %.2f s long\n", clip.frames.size(), onTime,
                static_cast<double>(clip.length().count()) / 100);
    std::printf("the moving clip is in %zu of them\n", framesWithClip(clip, mark, whole));
    std::printf("GIF of %.1f MB, ready %.0f ms after Stop\n", gif.megabytes(), ms(finished - stopped));
    std::printf("memory at its highest %.0f MB, %.0f MB of it for the pictures, which the app keeps in a file\n",
                megabytesAtMost() - before, static_cast<double>(clip.store->bytesUsed()) / 1024 / 1024);
    if (endedBy) {
        std::printf("it ended by itself, reason %d\n", static_cast<int>(*endedBy));
    }
}

}  // namespace

int main(int argc, char** argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const std::string how = argc > 1 ? argv[1] : "";
    if (how == "clip" || how == "clip-unseen") {
        return probe::showMovingClip(how == "clip-unseen");
    }
    try {
        const bool isUnseen = how == "unseen";
        if (!isUnseen) {
            probe::requireVisibleDesktop();
            if (!mayShowSomething()) {
                std::puts("not now");
                return 3;
            }
        }
        const snip::Handle moving = startClip(isUnseen ? L"clip-unseen" : L"clip");
        HWND window = nullptr;
        for (int i = 0; i < 500 && !(window = FindWindowW(probe::ClipWindow, nullptr)); ++i) {
            Sleep(10);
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
            record(capture, device, screens.at(0).area,
                   {place.left, place.top, place.left + probe::ClipMarkSide, place.top + probe::ClipMarkSide});
        }
        const bool hasEnded = WaitForSingleObject(moving.get(), 20000) == WAIT_OBJECT_0;
        std::printf("the clip has %s\n", hasEnded && !FindWindowW(probe::ClipWindow, nullptr) ? "gone" : "NOT gone");
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    return 0;
}

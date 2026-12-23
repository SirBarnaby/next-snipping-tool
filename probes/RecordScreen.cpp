// Does recording the real screen keep up, and how even are the frames?
//
// Records the whole screen at 50 frames a second and a part of it at 20, for a few seconds each,
// with a pause in the middle. Everything is the app's own but the files: the pictures stay in
// memory and the GIF is counted and thrown away, so nothing of the screen is ever saved.
//
// Shows nothing, presses nothing and doesn't touch the clipboard. It says most while something
// moves on the screen, such as a video.

#include "Desktop.h"

#include "capture/ScreenCapture.h"
#include "recorder/NoticeWindow.h"
#include "recorder/Recorder.h"
#include "recorder/ScreenFollower.h"
#include "recorder/gif/EncodingThreads.h"
#include "recorder/gif/GifEncoder.h"

#include <chrono>
#include <cstddef>
#include <exception>
#include <future>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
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

void printFrames(const Clip& clip, Hundredths step) {
    Samples shown("  time from one frame to the next");
    std::size_t onTime = 0;
    for (const auto& frame : clip.frames) {
        shown.add(static_cast<double>(frame.delay.count()) * 10);
        onTime += frame.delay == step ? 1U : 0U;
    }
    shown.print();
    std::printf("  %zu frames, %zu of them shown for exactly one step\n", clip.frames.size(), onTime);
}

void record(const char* what, ScreenCapture& capture, const snip::graphics::Device& device, const Rect& area,
            Hundredths step) {
    std::printf("%s: %d x %d, %d frames a second\n", what, area.width(), area.height(), 100 / step.count());
    const snip::capture::Screen screen = capture.screen();
    const Rect part = snip::recorder::partOfPicture(area, screen.area);
    const auto workInTheBackground = [] {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    };

    Samples reading("  read one picture");
    std::optional<Time> firstPicture;
    std::promise<Clip> kept;
    std::promise<Time> written;
    std::optional<RecordingEnd> endedBy;
    snip::capture::PictureReader reader(device);
    Counter gif;
    EncodingThreads threads(EncodingThreads::countFor(std::thread::hardware_concurrency()), workInTheBackground);
    Recorder recorder({.store = std::make_shared<PictureStore>(static_cast<std::uint32_t>(part.width()),
                                                               static_cast<std::uint32_t>(part.height())),
                       .step = step,
                       .redraw = screen.redraw,
                       .now = [] { return Recorder::Moment{.time = snip::now()}; },
                       .prepareWriting = workInTheBackground},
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
        std::this_thread::sleep_for(3s);
    }
    recorder.pause(snip::now());
    std::this_thread::sleep_for(500ms);
    recorder.resume();
    {
        const auto following = capture.follow(follower);
        std::this_thread::sleep_for(3s);
    }
    const Time stopped = snip::now();
    recorder.stop(stopped);

    const Clip clip = kept.get_future().get();
    const Time finished = written.get_future().get();
    if (firstPicture) {
        std::printf("  first picture %.1f ms after the start\n", ms(*firstPicture - started));
    }
    reading.print();
    printFrames(clip, step);
    const Recorder::Effort effort = recorder.effort();
    std::printf("  %d looks recorded, %d left out, %d pictures read\n", effort.frames, effort.leftOut, effort.read);
    std::printf("  recorded %.2f s of 6 s, GIF of %.1f MB ready %.0f ms after stop\n",
                static_cast<double>(clip.length().count()) / 100, gif.megabytes(), ms(finished - stopped));
    if (endedBy) {
        std::printf("  it ended by itself, reason %d\n", static_cast<int>(*endedBy));
    }
}

}  // namespace

int main() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    try {
        probe::requireVisibleDesktop();
        const auto screens = snip::capture::findScreens();
        const auto device = snip::graphics::createDevice(screens.at(0).adapter.Get());
        ScreenCapture capture(device, screens.at(0));
        const Rect whole = screens.at(0).area;
        record("the whole screen", capture, device, whole, Hundredths{2});
        const Rect middle = Rect{0, 0, 800, 600}.moved(whole.left + (whole.width() - 800) / 2,
                                                       whole.top + (whole.height() - 600) / 2);
        record("a part of it", capture, device, middle, Hundredths{5});
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    return 0;
}

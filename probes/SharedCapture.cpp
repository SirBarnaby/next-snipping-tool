// The app's own capture on the real screen, used the way a snip and a recording use it.
//
//  - How soon does the first picture come, also when nothing moves?
//  - Does a recording go on smoothly while snips come and go?
//  - Does a dim window over the whole screen stay out of the picture, also when
//    it is there before the picture is?
//
// Dims the screen ten times for a moment. Takes no focus or input.

#include "Desktop.h"

#include "capture/ScreenCapture.h"
#include "win/OutOfPictures.h"

#include <dwmapi.h>

#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <mutex>
#include <thread>

using namespace std::chrono_literals;
using probe::Samples;
using snip::Image;
using snip::Rect;
using snip::Time;
using snip::capture::Follower;
using snip::capture::Frame;
using snip::capture::Loss;
using snip::capture::PictureReader;
using snip::capture::ScreenCapture;
using snip::capture::ScreenPicture;

namespace {

double ms(Time time) {
    return std::chrono::duration<double, std::milli>(time).count();
}

// Takes the first picture that comes.
class OneSnip : public Follower {
public:
    void take(const Frame& frame) noexcept override {
        const std::scoped_lock lock(mutex_);
        if (!picture_) {
            picture_ = frame.picture;
            arrived_ = snip::now();
            changed_.notify_all();
        }
    }
    void lost(Loss) noexcept override {}

    [[nodiscard]] std::shared_ptr<const ScreenPicture> wait() {
        std::unique_lock lock(mutex_);
        changed_.wait_for(lock, 2s, [this] { return picture_ != nullptr; });
        return picture_;
    }
    [[nodiscard]] Time arrived() const { return arrived_; }

private:
    std::mutex mutex_;
    std::condition_variable changed_;
    std::shared_ptr<const ScreenPicture> picture_;
    Time arrived_{};
};

// Looks 50 times a second, like the fastest GIF.
class Recording : public Follower {
public:
    void take(const Frame& frame) noexcept override {
        const std::scoped_lock lock(mutex_);
        const Time time = snip::now();
        pictures_ += frame.pictureChanged ? 1 : 0;
        if (last_ != 0ns) {
            gaps_.add(ms(time - last_));
        }
        last_ = time;
    }
    void lost(Loss) noexcept override { ++losses_; }
    [[nodiscard]] Time nextLook(Time now) noexcept override { return now + 20ms; }

    void print() {
        const std::scoped_lock lock(mutex_);
        gaps_.print();
        std::printf("    pictures %d, times lost %d\n", pictures_, losses_);
    }

private:
    std::mutex mutex_;
    Samples gaps_{"recording: between frames"};
    Time last_{};
    int pictures_ = 0;
    int losses_ = 0;
};

class Dim {
public:
    explicit Dim(const Rect& area) {
        WNDCLASSW description{};
        description.lpfnWndProc = DefWindowProcW;
        description.hInstance = GetModuleHandleW(nullptr);
        description.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
        description.lpszClassName = L"ProbeDim";
        RegisterClassW(&description);
        window_ = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT | WS_EX_LAYERED,
                                  description.lpszClassName, L"", WS_POPUP, area.left, area.top, area.width(),
                                  area.height(), nullptr, nullptr, description.hInstance, nullptr);
        SetLayeredWindowAttributes(window_, 0, 153, LWA_ALPHA);  // 60% black, as Windows dims
        const BOOL still = TRUE;
        DwmSetWindowAttribute(window_, DWMWA_TRANSITIONS_FORCEDISABLED, &still, sizeof still);
    }
    ~Dim() { DestroyWindow(window_); }
    Dim(const Dim&) = delete;
    Dim& operator=(const Dim&) = delete;

    [[nodiscard]] HWND window() const { return window_; }
    void show(bool shown) const {
        ShowWindow(window_, shown ? SW_SHOWNOACTIVATE : SW_HIDE);
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            DispatchMessageW(&message);
        }
    }

private:
    HWND window_;
};

double brightness(const Image& image) {
    double sum = 0;
    for (const std::byte value : image.pixels()) {
        sum += std::to_integer<int>(value);
    }
    // Every fourth byte is the alpha, which is always 255.
    const auto pixels = static_cast<double>(image.pixels().size()) / 4;
    return (sum - pixels * 255) / (pixels * 3);
}

void timeFirstPictures(ScreenCapture& capture) {
    Samples first("first picture of a snip");
    for (int run = 0; run < 100; ++run) {
        std::this_thread::sleep_for(Time(std::chrono::milliseconds(20 + run * 7 % 25)));
        const Time asked = snip::now();
        OneSnip snip;
        const auto follows = capture.follow(snip);
        if (snip.wait()) {
            first.add(ms(snip.arrived() - asked));
        }
    }
    first.print();
}

void recordWhileSnipping(ScreenCapture& capture) {
    Recording recording;
    const auto follows = capture.follow(recording);
    std::this_thread::sleep_for(3s);
    std::puts("a recording by itself");
    recording.print();
    Samples snips("a snip during a recording");
    for (int run = 0; run < 60; ++run) {
        const Time asked = snip::now();
        OneSnip snip;
        const auto snipFollows = capture.follow(snip);
        if (snip.wait()) {
            snips.add(ms(snip.arrived() - asked));
        }
        std::this_thread::sleep_for(40ms);
    }
    std::puts("with 60 snips in between");
    recording.print();
    snips.print();
}

void dimFirst(ScreenCapture& capture, const snip::graphics::Device& device) {
    const Rect whole{0, 0, capture.screen().area.width(), capture.screen().area.height()};
    PictureReader reader(device);
    const Dim dim(capture.screen().area);
    for (const bool left : {false, true}) {
        if (left) {
            snip::keepOutOfPictures(dim.window());
        }
        std::puts(left ? "dim window kept out of pictures" : "dim window not kept out (control)");
        for (int run = 0; run < 5; ++run) {
            OneSnip before;
            {
                const auto follows = capture.follow(before);
                (void)before.wait();
            }
            dim.show(true);
            OneSnip during;
            {
                const auto follows = capture.follow(during);
                (void)during.wait();
            }
            // A second look, once the dim window has surely been drawn.
            std::this_thread::sleep_for(80ms);
            OneSnip later;
            {
                const auto follows = capture.follow(later);
                (void)later.wait();
            }
            dim.show(false);
            const auto measure = [&](OneSnip& snip) { return brightness(reader.read(*snip.wait(), whole)); };
            std::printf("    brightness before %6.2f, first picture after dimming %6.2f, later %6.2f\n",
                        measure(before), measure(during), measure(later));
            std::this_thread::sleep_for(150ms);
        }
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
        timeFirstPictures(capture);
        recordWhileSnipping(capture);
        dimFirst(capture, device);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    return 0;
}
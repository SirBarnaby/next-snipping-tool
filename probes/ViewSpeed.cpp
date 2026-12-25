// How long a snip takes on this screen, without a key press and without the mouse.
//
//   ViewSpeed [unseen]
//
// The view is the app's own and reads the real screen. It is told what the app's shortcut would tell it, and
// what a person would do with the mouse comes as messages to its windows. No picture is kept.
//
//  - From the shortcut to a dimmed screen, also when Win+Shift was held for a moment before S.
//  - From letting go of the button to the finished picture, and until the view is gone.
//
// Dims the screen sixty times for a moment. Unseen, nothing reaches the screen and the pictures are made up,
// so that it can be tried while the PC is locked. The times until something is seen are missing then.

#include "Desktop.h"

#include "capture/Screens.h"
#include "ui/Sample.h"
#include "view/SnipView.h"
#include "win/Clock.h"
#include "win/WindowsLook.h"

#include <dwmapi.h>

#include <chrono>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <optional>
#include <thread>

using namespace std::chrono_literals;
using probe::Samples;
using snip::KeyAction;
using snip::Point;
using snip::Rect;
using snip::Time;
using snip::view::SnipView;

namespace {

double since(Time began) {
    return std::chrono::duration<double, std::milli>(snip::now() - began).count();
}

bool isSeen(HWND window) {
    DWORD cloaked = 0;
    DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
    return IsWindowVisible(window) && cloaked == 0;
}

class Trial {
public:
    explicit Trial(bool isUnseen) : isUnseen_(isUnseen) {
        const auto real = snip::view::sightsOf(screens_.look());
        screen_ = real.at(0).area;
        if (isUnseen) {
            makeUp(real);
        }
        view_.emplace(
            [this, real] {
                auto sights = real;
                for (std::size_t i = 0; i < made_.size(); ++i) {
                    sights[i].follow = [picture = made_[i]](snip::capture::Follower& follower) -> std::shared_ptr<void> {
                        follower.take({.picture = picture, .pictureChanged = true, .changed = {}, .pointer = {}});
                        return nullptr;
                    };
                }
                return sights;
            },
            SnipView::Doors{.ready = [this](bool is) { note([&] { isReady_ = is; }); },
                            .open = [this](bool is) { note([&] { isOpen_ = is; }); },
                            .hears = [](bool) {},
                            .taken = [this](const SnipView::Snip& snip) { note([&] { takenAt_ = snip::now(); size_ = snip.where.width(); }); },
                            .recordingComes = [] {},
                            .record = [](const Rect&) {},
                            .wished = [](const snip::view::SnipScene::Wish&) {},
                            .ask = [](const snip::view::SnipScene::Wish&, HWND) {},
                            .movePointer = [](Point) {},
                            .drawPointer = {}},
            SnipView::Known{.settings = {}, .folder = {}, .look = snip::readWindowsLook()}, isUnseen);
        waitFor([&] { return isReady_; }, "the view isn't ready");
    }

    void run(const char* name, bool isHeldBefore, int runs) {
        Samples opened("  asked for to open");
        Samples dimmed("  asked for to dimmed");
        Samples taken("  button let go to picture in memory");
        Samples gone("  button let go to view gone");
        for (int run = 0; run < runs; ++run) {
            std::this_thread::sleep_for(std::chrono::milliseconds(250 + run * 7 % 25));
            if (isHeldBefore) {
                view_->hear({.kind = KeyAction::Kind::Prepare});
                std::this_thread::sleep_for(100ms);
            }
            HWND const window = view_->windows().front();
            const Time asked = snip::now();
            view_->hear({.kind = KeyAction::Kind::Snip});
            if (isUnseen_) {
                waitFor([&] { return isOpen_; }, "the view didn't open");
                opened.add(since(asked));
            } else {
                spinUntil([&] { return isSeen(window); }, "the view didn't come up");
                opened.add(since(asked));
                DwmFlush();  // with the next picture that Windows puts together
                dimmed.add(since(asked));
            }
            std::this_thread::sleep_for(150ms);

            mouse(window, WM_MOUSEMOVE, {300, 300});
            mouse(window, WM_LBUTTONDOWN, {300, 300});
            mouse(window, WM_MOUSEMOVE, {700, 500});
            mouse(window, WM_MOUSEMOVE, {1100, 800});
            std::this_thread::sleep_for(30ms);
            note([&] { takenAt_ = {}; });
            const Time letGo = snip::now();
            mouse(window, WM_LBUTTONUP, {1100, 800});
            if (!isUnseen_) {
                spinUntil([&] { return !isSeen(window); }, "the view stayed");
                DwmFlush();
                gone.add(since(letGo));
            }
            waitFor([&] { return takenAt_ != Time{} && !isOpen_; }, "no picture came");
            taken.add(std::chrono::duration<double, std::milli>(takenAt_ - letGo).count());
            if (isHeldBefore) {
                view_->hear({.kind = KeyAction::Kind::Release});
            }
        }
        std::printf("%s (snips %d pixels wide)\n", name, size_);
        opened.print();
        if (!isUnseen_) {
            dimmed.print();
            gone.print();
        }
        taken.print();
    }

private:
    void makeUp(const std::vector<snip::view::Sight>& real) {
        for (const auto& sight : real) {
            const snip::Image page = snip::ui::samplePage(static_cast<std::uint32_t>(sight.area.width()), static_cast<std::uint32_t>(sight.area.height()));
            auto picture = std::make_shared<snip::capture::ScreenPicture>();
            picture->texture = snip::graphics::makeTexture(sight.device, page.width(), page.height(), false);
            sight.device.context->UpdateSubresource(picture->texture.Get(), 0, nullptr, page.pixels().data(), static_cast<UINT>(page.stride()), 0);
            picture->screen = sight.area;
            made_.push_back(std::move(picture));
        }
    }
    // Places are counted from the corner of the first screen, as its window does.
    static void mouse(HWND window, UINT message, Point at) { SendMessageW(window, message, 0, MAKELPARAM(at.x, at.y)); }

    template <typename What>
    void note(What what) {
        {
            const std::scoped_lock lock(mutex_);
            what();
        }
        changed_.notify_all();
    }
    template <typename Holds>
    void waitFor(Holds holds, const char* otherwise) {
        std::unique_lock lock(mutex_);
        if (!changed_.wait_for(lock, 10s, holds)) {
            throw std::runtime_error(otherwise);
        }
    }
    template <typename Holds>
    static void spinUntil(Holds holds, const char* otherwise) {
        for (const Time began = snip::now(); !holds();) {
            if (since(began) > 5000) {
                throw std::runtime_error(otherwise);
            }
        }
    }

    bool isUnseen_;
    snip::capture::Screens screens_;
    Rect screen_;
    std::vector<std::shared_ptr<const snip::capture::ScreenPicture>> made_;
    std::mutex mutex_;
    std::condition_variable changed_;
    bool isReady_ = false;
    bool isOpen_ = false;
    Time takenAt_{};
    int size_ = 0;
    std::optional<SnipView> view_;  // last, so that it ends before what it tells
};

}  // namespace

int main(int argc, char** argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const bool isUnseen = argc > 1 && std::strcmp(argv[1], "unseen") == 0;
    try {
        if (!isUnseen) {
            probe::requireVisibleDesktop();
        }
        Trial trial(isUnseen);
        trial.run("first runs", false, 5);
        trial.run("shortcut pressed at once", false, 25);
        trial.run("Win+Shift held for a moment before S", true, 25);
        trial.run("the last ones", false, 5);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    return 0;
}

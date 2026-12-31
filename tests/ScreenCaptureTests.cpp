// Runs on whatever screen there is and shows nothing. While the PC is locked Windows gives no
// pictures; then only the coming and going of followers is tested, and it says so.

#include "Check.h"
#include "capture/GdiPicture.h"
#include "capture/ScreenCapture.h"
#include "capture/ScreenTaken.h"
#include "win/PcLock.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <mutex>
#include <thread>

using namespace std::chrono_literals;
using snip::Image;
using snip::Rect;
using snip::Time;
using snip::capture::findScreens;
using snip::capture::Follower;
using snip::capture::Frame;
using snip::capture::Loss;
using snip::capture::PictureReader;
using snip::capture::Screen;
using snip::capture::ScreenCapture;
using snip::capture::ScreenPicture;

namespace {

class Listener : public Follower {
public:
    void take(const Frame& frame) noexcept override {
        const std::scoped_lock lock(mutex_);
        const bool isWhole = frame.pictureChanged && std::ranges::any_of(frame.changed, [&](const Rect& area) {
            return area == frame.picture->whole();
        });
        if (!first_) {
            first_ = frame.picture;
            firstIsWhole_ = isWhole;
        }
        wholes_ += isWhole ? 1 : 0;
        ++frames_;
        changed_.notify_all();
    }
    void lost(Loss) noexcept override {
        const std::scoped_lock lock(mutex_);
        ++losses_;
        changed_.notify_all();
    }

    // Whether anything was heard in time.
    [[nodiscard]] bool waitForNews() {
        std::unique_lock lock(mutex_);
        return changed_.wait_for(lock, 5s, [this] { return frames_ + losses_ > 0; });
    }
    [[nodiscard]] std::shared_ptr<const ScreenPicture> first() {
        const std::scoped_lock lock(mutex_);
        return first_;
    }
    [[nodiscard]] bool firstIsWhole() {
        const std::scoped_lock lock(mutex_);
        return firstIsWhole_;
    }
    // How often all of the picture was called new.
    [[nodiscard]] int wholes() {
        const std::scoped_lock lock(mutex_);
        return wholes_;
    }
    [[nodiscard]] bool waitForWhole(int before) {
        std::unique_lock lock(mutex_);
        return changed_.wait_for(lock, 5s, [&] { return wholes_ > before; });
    }
    [[nodiscard]] int losses() {
        const std::scoped_lock lock(mutex_);
        return losses_;
    }

private:
    std::mutex mutex_;
    std::condition_variable changed_;
    std::shared_ptr<const ScreenPicture> first_;
    bool firstIsWhole_ = false;
    int frames_ = 0;
    int wholes_ = 0;
    int losses_ = 0;
};

void sharesOneScreen(ScreenCapture& capture, const snip::graphics::Device& device) {
    Listener recording;
    const auto recordingFollows = capture.follow(recording);
    CHECK(recording.waitForNews());
    if (!recording.first()) {
        std::puts("Windows gives no pictures now (is the PC locked?), so pictures were not tested");
        std::this_thread::sleep_for(600ms);  // long enough to try again more than once
        CHECK(recording.losses() == 1);
        return;
    }
    CHECK(recording.firstIsWhole());

    Listener snip;
    const auto snipFollows = capture.follow(snip);
    CHECK(snip.waitForNews());
    CHECK(snip.first() != nullptr);
    CHECK(snip.firstIsWhole());

    PictureReader reader(device);
    const Image image = reader.read(*snip.first(), {10, 20, 74, 52});
    CHECK(image.width() == 64 && image.height() == 32);
    bool opaque = true;
    for (std::size_t i = 3; i < image.pixels().size(); i += Image::BytesPerPixel) {
        opaque = opaque && image.pixels()[i] == std::byte{0xFF};
    }
    CHECK(opaque);
    const Rect outside{0, 0, capture.screen().area.width() + 1, 10};
    CHECK(snip::test::throws<std::invalid_argument>([&] { (void)reader.read(*snip.first(), outside); }));
}

// Although nothing may move on the screen, and without telling anybody else.
void showsItAllOnceMore(ScreenCapture& capture) {
    Listener recording;
    Listener snip;
    const auto recordingFollows = capture.follow(recording);
    const auto snipFollows = capture.follow(snip);
    CHECK(recording.waitForNews() && snip.waitForNews());
    if (!recording.first()) {
        return;  // it said so before
    }
    int others = 0;
    for (int i = 0; i < 5; ++i) {
        const int before = recording.wholes();
        const int beside = snip.wholes();
        capture.lookAgain(recording);
        CHECK(recording.waitForWhole(before));
        others += snip.wholes() - beside;
    }
    CHECK(others < 5);  // Windows itself doesn't always say where something has changed
    capture.lookAgain(Listener());  // that isn't there
}

// Two screens side by side, the left one at negative coordinates. The PC has only one, where a
// forgotten shift would never show.
void knowsItsPartOfTheDesktop() {
    const ScreenPicture left{.texture = {}, .screen = {-1920, 100, 0, 1180}};
    CHECK((left.whole() == Rect{0, 0, 1920, 1080}));
    CHECK((left.part({-1900, 120, -1800, 220}) == Rect{20, 20, 120, 120}));
    CHECK((left.part({-100, 1100, 300, 1300}) == Rect{1820, 1000, 1920, 1080}));  // only what it shows
    CHECK(left.part({0, 100, 50, 150}).empty());
}

void tellsWhatIsNews() {
    using snip::capture::isNews;
    CHECK(isNews({}, Loss::Screen) && isNews({}, Loss::Graphics));
    CHECK(!isNews(Loss::Screen, Loss::Screen));  // the same loss, found again by each try
    CHECK(isNews(Loss::Screen, Loss::Graphics));  // or a recording would go on with a still picture
    CHECK(!isNews(Loss::Graphics, Loss::Graphics) && !isNews(Loss::Graphics, Loss::Screen));
}

void triesOftenOnlyWhileRefused() {
    using namespace snip::capture;
    Time refused = FirstRetry;
    Time failing = FirstRetry;
    for (int i = 0; i < 10; ++i) {
        refused = nextRetry(refused, true);
        failing = nextRetry(failing, false);
        CHECK(refused == FirstRetry);
        CHECK(failing <= LastRetry);
    }
    CHECK(failing == LastRetry);
    CHECK(nextRetry(failing, true) == FirstRetry);  // an admin prompt after a longer loss
}

void followersComeAndGo(ScreenCapture& capture) {
    Listener staying;
    const auto stays = capture.follow(staying);
    for (int i = 0; i < 30; ++i) {
        Listener passing;
        const auto passes = capture.follow(passing);
        std::this_thread::sleep_for(Time(i % 5 * 1ms));
    }
    CHECK(staying.waitForNews());
}

}  // namespace

void findsThePointerTheSlowWay() {
    const snip::capture::Pointer pointer = snip::capture::pointerWithGdi({-100000, -100000, 100000, 100000});
    // While the PC is locked there is none.
    CHECK(!pointer.visible || (pointer.shape && pointer.shape->width > 0 && pointer.shape->bytes.size() == pointer.shape->stride * pointer.shape->height *
                                   (pointer.shape->kind == snip::capture::PointerShape::Kind::Monochrome ? 2 : 1)));
    CHECK(!pointer.visible || std::ranges::any_of(pointer.shape->bytes, [](std::byte part) { return part != std::byte{0}; }));
    CHECK(!snip::capture::pointerWithGdi({-100000, -100000, -99999, -99999}).visible);
}

// GDI itself says that all went well while the PC is locked, and gives something else than the desktop.
void readsNoLockedPc() {
    const bool isShown = snip::isDesktopShown();
    bool hasFailed = false;
    try {
        (void)snip::capture::readWithGdi({0, 0, 4, 4});
    } catch (const snip::capture::ScreenTaken& taken) {
        hasFailed = true;
        CHECK(taken.isLocked() == snip::isPcLocked());
    }
    CHECK(hasFailed != isShown || isShown != snip::isDesktopShown());  // unless it was locked or unlocked just now
    std::printf("the desktop is %s, and reading it %s\n", isShown ? "shown" : "not shown", hasFailed ? "is refused" : "works");
}

int main() {
    findsThePointerTheSlowWay();
    readsNoLockedPc();
    knowsItsPartOfTheDesktop();
    tellsWhatIsNews();
    triesOftenOnlyWhileRefused();
    const auto screens = findScreens();
    if (screens.empty()) {
        std::puts("no screen, so nothing else was tested");
        return snip::test::checkResult();
    }
    const Screen& screen = screens.front();
    CHECK(!screen.area.empty());
    CHECK(screen.redraw > 0ms && screen.redraw < 100ms);
    const auto device = snip::graphics::createDevice(screen.adapter.Get());
    ScreenCapture capture(device, screen);
    sharesOneScreen(capture, device);
    showsItAllOnceMore(capture);
    followersComeAndGo(capture);
    return snip::test::checkResult();
}

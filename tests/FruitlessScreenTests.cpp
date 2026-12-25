// Screens of which Desktop Duplication never gives a picture, so that they come the old way. The screen is
// made up. An upright one on GitHub's machine is really like that, see probes/ScreensJourney.

#include "Check.h"
#include "GifSamples.h"
#include "MadeUpOutput.h"
#include "OnWindows.h"
#include "capture/ScreenCapture.h"
#include "capture/ScreenTaken.h"

#include <objbase.h>

#include <chrono>
#include <climits>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

using namespace snip;
using namespace snip::test;
using namespace std::chrono_literals;
using capture::Pointer;

namespace {

// Far away from every real screen. This is how people see it.
constexpr Rect Place{-20000, -9000, -19700, -8800};
constexpr Rgb FromDuplication = 0x204060;
constexpr Point Corner{50, 60};

struct Desk {
    explicit Desk(bool isUpright = false)
        : width(isUpright ? 200U : 300U), height(isUpright ? 300U : 200U),
          duplication(Microsoft::WRL::Make<MadeUpDuplication>(device, width, height,
                                                              isUpright ? DXGI_MODE_ROTATION_ROTATE90 : DXGI_MODE_ROTATION_IDENTITY)),
          capture(device,
                  {.name = L"made up", .area = Place, .redraw = 1ms, .turn = isUpright ? Turn::Quarter : Turn::None, .adapter = {},
                   .output = Microsoft::WRL::Make<MadeUpOutput>(duplication)},
                  [this](const Rect&, bool withShape) { return findPointer(withShape); },
                  [this](const Rect& area) { return readApart(area); }) {}
    // The pointer is where it was from the beginning.
    void giveDuplication() {
        duplication->add({.picture = plain(width, height, FromDuplication), .pointer = POINT{Corner.x, Corner.y}});
    }
    void show(Rgb color) {
        const std::scoped_lock lock(mutex);
        shown = color;
    }
    void put(Point at) {
        const std::scoped_lock lock(mutex);
        pointer = at;
    }
    void take(bool isTaken) {
        const std::scoped_lock lock(mutex);
        isAway = isTaken;
    }
    [[nodiscard]] int reads() {
        const std::scoped_lock lock(mutex);
        return read;
    }
    Image readApart(const Rect& area) {
        CHECK(area == Place);
        const std::scoped_lock lock(mutex);
        ++read;
        if (isAway) {
            throw capture::ScreenTaken(false);
        }
        return plain(300, 200, shown);
    }
    Pointer findPointer(bool withShape) {
        const std::scoped_lock lock(mutex);
        return {.shape = withShape ? shape : nullptr, .corner = pointer, .visible = true};
    }

    std::mutex mutex;
    Rgb shown = 0xFF0000;
    Point pointer = Corner;
    bool isAway = false;
    int read = 0;
    std::shared_ptr<const capture::PointerShape> shape = std::make_shared<const capture::PointerShape>();
    graphics::Device device = graphics::createDevice();
    UINT width;  // as Windows has it
    UINT height;
    ComPtr<MadeUpDuplication> duplication;
    capture::ScreenCapture capture;
};

class Listener final : public capture::Follower {
public:
    struct Heard {
        std::shared_ptr<const capture::ScreenPicture> picture;
        bool pictureChanged = false;
        std::vector<Rect> changed;
        Pointer pointer;
    };
    void take(const capture::Frame& frame) noexcept override {
        const std::scoped_lock lock(mutex_);
        heard_.push_back({frame.picture, frame.pictureChanged, {frame.changed.begin(), frame.changed.end()}, frame.pointer});
        changed_.notify_all();
    }
    void lost(capture::Loss loss) noexcept override {
        CHECK(loss == capture::Loss::Screen);
        const std::scoped_lock lock(mutex_);
        ++losses_;
        changed_.notify_all();
    }
    Heard waitFor(std::size_t number) {
        std::unique_lock lock(mutex_);
        CHECK(changed_.wait_for(lock, 60s, [&] { return heard_.size() >= number; }));
        return heard_.size() >= number ? heard_[number - 1] : Heard{};
    }
    void waitForLosses(int number) {
        std::unique_lock lock(mutex_);
        CHECK(changed_.wait_for(lock, 60s, [&] { return losses_ == number; }));
    }
    [[nodiscard]] std::size_t count() {
        const std::scoped_lock lock(mutex_);
        return heard_.size();
    }
    [[nodiscard]] int losses() {
        const std::scoped_lock lock(mutex_);
        return losses_;
    }

private:
    std::mutex mutex_;
    std::condition_variable changed_;
    std::vector<Heard> heard_;
    int losses_ = 0;
};

bool isAll(const Listener::Heard& heard) { return !heard.changed.empty() && heard.changed.front() == Rect{0, 0, 300, 200}; }

void comesTheOldWay(bool isUpright) {
    Desk desk(isUpright);
    desk.duplication->lose(INT_MAX);
    capture::PictureReader reader(desk.device);
    const auto colorIn = [&](const Listener::Heard& heard) {
        return heard.picture ? colorAt(reader.read(*heard.picture, heard.picture->whole()), 0) : 0;
    };
    {
        Listener listener;
        const auto following = desk.capture.follow(listener);
        const auto first = listener.waitFor(1);
        CHECK(first.pictureChanged && isAll(first) && colorIn(first) == 0xFF0000);
        CHECK(first.picture && first.picture->screen == Place && !first.picture->hasPointer);
        CHECK(first.pointer.visible && first.pointer.corner == Corner && first.pointer.shape == desk.shape);
        CHECK(listener.losses() == 1);

        // What stands still is no news, although it is read again and again.
        const int before = desk.reads();
        CHECK(waitFor([&] { return desk.reads() > before + 3; }, sleepBriefly));
        CHECK(listener.count() == 1);
        desk.put({51, 60});
        const auto moved = listener.waitFor(2);
        CHECK(!moved.pictureChanged && moved.pointer.corner == Point(51, 60) && moved.picture == first.picture);
        desk.show(0x00FF00);
        const auto second = listener.waitFor(3);
        CHECK(second.pictureChanged && isAll(second) && colorIn(second) == 0x00FF00 && colorIn(first) == 0xFF0000);
    }
    // Whoever comes next doesn't have to go through the losses again.
    desk.show(0x0000FF);
    Listener next;
    const auto following = desk.capture.follow(next);
    CHECK(colorIn(next.waitFor(1)) == 0x0000FF);
    CHECK(next.losses() == 0);

    // Now and then a duplication is tried again. As soon as it gives a picture, that is the way.
    desk.duplication->lose(0);
    desk.giveDuplication();
    std::size_t number = 1;
    CHECK(waitFor([&] { return number <= next.count() && colorIn(next.waitFor(number++)) == FromDuplication; }, sleepBriefly));
    const int reads = desk.reads();
    desk.show(0x123456);
    std::this_thread::sleep_for(200ms);
    CHECK(desk.reads() == reads && next.losses() == 0);
}

// As when a game that fills the screen ends.
void doesNotAfterASingleLoss() {
    Desk desk;
    desk.duplication->lose(1);
    desk.giveDuplication();
    Listener listener;
    const auto following = desk.capture.follow(listener);
    const auto first = listener.waitFor(1);
    capture::PictureReader reader(desk.device);
    CHECK(first.picture && colorAt(reader.read(*first.picture, first.picture->whole()), 0) == FromDuplication);
    CHECK(listener.losses() == 1 && desk.reads() == 0);
}

// Windows asks for an administrator, and nothing of that is anybody's business.
void waitsWhileTheDesktopIsAway() {
    Desk desk;
    desk.duplication->lose(INT_MAX);
    desk.take(true);
    Listener listener;
    const auto following = desk.capture.follow(listener);
    listener.waitForLosses(1);
    CHECK(waitFor([&] { return desk.reads() >= 3; }, sleepBriefly));
    CHECK(listener.count() == 0 && listener.losses() == 1);
    desk.take(false);
    CHECK(listener.waitFor(1).picture != nullptr);
    desk.take(true);  // once more, while it comes the old way
    listener.waitForLosses(2);
    desk.take(false);
    desk.show(0x00FF00);
    CHECK(isAll(listener.waitFor(2)));
}

}  // namespace

int main() {
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) {
        return 1;
    }
    comesTheOldWay(false);
    comesTheOldWay(true);
    doesNotAfterASingleLoss();
    waitsWhileTheDesktopIsAway();
    return checkResult();
}

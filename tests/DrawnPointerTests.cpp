// Screens on which Windows draws the mouse pointer into the picture itself. The screen and the pointer are
// made up. What Windows really does there is tried by probes/ScreensJourney.

#include "Check.h"
#include "GifSamples.h"
#include "MadeUpOutput.h"
#include "capture/DrawnPointer.h"
#include "capture/ScreenCapture.h"

#include <objbase.h>

#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <system_error>
#include <thread>
#include <vector>

using namespace snip;
using namespace snip::test;
using namespace std::chrono_literals;
using capture::DrawnPointer;
using capture::Pointer;

namespace {

void tellsThemApart() {
    // An ordinary screen: the duplication is a moment late when the pointer comes from another one.
    DrawnPointer ordinary(50ms);
    ordinary.look(false, false, 0ms);
    CHECK(!ordinary.isInDoubt() && !ordinary.isInPicture());
    ordinary.look(true, false, 1000ms);
    CHECK(ordinary.isInDoubt() && !ordinary.isInPicture());
    ordinary.look(true, false, 1049ms);
    CHECK(ordinary.isInDoubt());
    ordinary.look(true, true, 1050ms);
    CHECK(!ordinary.isInDoubt() && !ordinary.isInPicture());
    ordinary.look(true, false, 5000ms);  // and once more, from the beginning
    ordinary.look(false, false, 5040ms);
    ordinary.look(true, false, 5060ms);
    CHECK(ordinary.isInDoubt() && !ordinary.isInPicture());

    DrawnPointer drawn(50ms);
    drawn.look(true, false, 0ms);
    drawn.look(true, false, 50ms);
    CHECK(drawn.isInPicture() && !drawn.isInDoubt());
    drawn.look(true, true, 60ms);
    drawn.look(false, false, 70ms);
    CHECK(drawn.isInPicture());  // as long as anybody follows
    // The next time it is known at once, until the pointer shows as on any other screen.
    drawn.letGo();
    CHECK(!drawn.isInPicture());
    drawn.look(true, false, 1000ms);
    CHECK(drawn.isInPicture());
    drawn.letGo();
    drawn.look(true, true, 2000ms);
    drawn.look(true, false, 2010ms);
    CHECK(drawn.isInDoubt() && !drawn.isInPicture());
}

// Far away from every real screen.
constexpr Rect Place{-20000, -9000, -19700, -8800};

struct Desk {
    explicit Desk(Time redraw)
        : duplication(Microsoft::WRL::Make<MadeUpDuplication>(device, 300U, 200U, DXGI_MODE_ROTATION_IDENTITY)),
          capture(device,
                  {.name = L"made up", .area = Place, .redraw = redraw, .turn = Turn::None, .adapter = {},
                   .output = Microsoft::WRL::Make<MadeUpOutput>(duplication)},
                  [this](const Rect& screen, bool withShape) {
                      CHECK(screen == Place);
                      const std::scoped_lock lock(mutex);
                      return pointer ? Pointer{.shape = withShape ? shape : nullptr, .corner = *pointer, .visible = true} : Pointer{};
                  }) {}
    void show(Rgb color, std::optional<RECT> dirty = std::nullopt) {
        duplication->add({.picture = plain(300, 200, color), .dirty = dirty ? std::vector{*dirty} : std::vector<RECT>{}});
    }
    void put(std::optional<Point> at) {
        const std::scoped_lock lock(mutex);
        pointer = at;
    }

    std::mutex mutex;
    std::optional<Point> pointer;
    std::shared_ptr<const capture::PointerShape> shape = std::make_shared<const capture::PointerShape>();
    graphics::Device device = graphics::createDevice();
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
        Time at{};
    };
    void take(const capture::Frame& frame) noexcept override {
        const std::scoped_lock lock(mutex_);
        heard_.push_back({frame.picture, frame.pictureChanged, {frame.changed.begin(), frame.changed.end()}, frame.pointer, now()});
        changed_.notify_all();
    }
    void lost(capture::Loss) noexcept override { CHECK(false); }
    Heard waitFor(std::size_t number) {
        std::unique_lock lock(mutex_);
        CHECK(changed_.wait_for(lock, 60s, [&] { return heard_.size() >= number; }));
        return heard_.size() >= number ? heard_[number - 1] : Heard{};
    }
    [[nodiscard]] std::size_t count() {
        const std::scoped_lock lock(mutex_);
        return heard_.size();
    }

private:
    std::mutex mutex_;
    std::condition_variable changed_;
    std::vector<Heard> heard_;
};

bool namesAll(const Listener::Heard& heard) { return heard.changed.size() >= 1 && heard.changed.front() == Rect{0, 0, 300, 200}; }

bool isOnly(const Listener::Heard& heard, const Rect& area) { return heard.changed.size() == 1 && heard.changed.front() == area; }

void saysThatItIsInThePicture() {
    Desk desk(1ms);
    capture::PictureReader reader(desk.device, [](const Rect& place) {
        CHECK((place == Rect{Place.left + 10, Place.top + 20, Place.left + 40, Place.top + 60}));
        return plain(30, 40, 0x00FF00);
    });
    desk.put(Point{50, 60});
    {
        Listener listener;
        desk.show(0xFF0000);
        const auto following = desk.capture.follow(listener);
        const auto first = listener.waitFor(1);
        CHECK(first.picture && first.picture->hasPointer && namesAll(first));
        CHECK(first.pointer.visible && first.pointer.corner == Point(50, 60) && first.pointer.shape == desk.shape);
        // The pixels come from elsewhere, both ways.
        CHECK(colorAt(reader.read(*first.picture, {10, 20, 40, 60}), 0) == 0x00FF00);
        const Rect parts[] = {{10, 20, 20, 30}, {30, 50, 40, 60}};
        int read = 0;
        reader.read(*first.picture, parts, [&](const Rect& area, const std::byte* rows, std::size_t stride) {
            CHECK(area == parts[read++] && stride == 30 * 4 && rows[0] == std::byte{0} && rows[1] == std::byte{0xFF});
        });
        CHECK(read == 2);

        // Later ones say where something is new, as ever.
        desk.show(0xFF0010, RECT{5, 6, 7, 8});
        const auto second = listener.waitFor(2);
        CHECK(second.picture && second.picture->hasPointer && second.pictureChanged && isOnly(second, Rect(5, 6, 7, 8)));
        desk.put(Point{51, 60});
        const auto moved = listener.waitFor(3);
        CHECK(!moved.pictureChanged && moved.pointer.corner == Point(51, 60) && moved.pointer.shape == desk.shape);
        desk.put(std::nullopt);  // to another screen
        CHECK(!listener.waitFor(4).pointer.visible);
        desk.show(0xFF0020, RECT{5, 6, 7, 8});
        CHECK(listener.waitFor(5).picture->hasPointer);  // until nobody follows any more
    }
    // Then an ordinary picture is one again, as long as the pointer is elsewhere.
    Listener next;
    desk.show(0xFF0030);
    const auto following = desk.capture.follow(next);
    std::size_t number = 1;  // the one from before can come first
    while (next.waitFor(number).picture->hasPointer) {
        ++number;
    }
    const auto clean = next.waitFor(number);
    CHECK(!clean.pointer.visible);
    CHECK(colorAt(reader.read(*clean.picture, {10, 20, 40, 60}), 0) == 0xFF0030);
    desk.put(Point{5, 5});
    desk.show(0xFF0040, RECT{5, 5, 20, 20});
    // The pointer alone can be told first, with the picture from before.
    do {
        ++number;
    } while (!next.waitFor(number).pictureChanged);
    const auto drawn = next.waitFor(number);
    CHECK(drawn.picture->hasPointer && namesAll(drawn) && drawn.pointer.visible);
}

// The PC was locked before anybody could read it.
void givesNoPixelsOfSomethingElse() {
    const graphics::Device device = graphics::createDevice();
    capture::PictureReader reader(device, [](const Rect&) -> Image { throw std::system_error(ERROR_ACCESS_DENIED, std::system_category()); });
    const capture::ScreenPicture picture{.texture = graphics::makeTexture(device, 300, 200, false), .screen = Place, .hasPointer = true};
    const Rect part{1, 2, 3, 4};
    CHECK(throws<std::system_error>([&] { (void)reader.read(picture, part); }));
    CHECK(throws<std::system_error>([&] { reader.read(picture, std::span(&part, 1), [](const Rect&, const std::byte*, std::size_t) { CHECK(false); }); }));
}

void waitsWhileItIsInDoubt() {
    // Long redraws, so that this holds on a busy PC as well.
    Desk desk(20s);
    Listener listener;
    desk.show(0x0000FF);
    const auto following = desk.capture.follow(listener);
    CHECK(!listener.waitFor(1).picture->hasPointer);
    // It has come from another screen, and Windows says so a little later.
    desk.put(Point{50, 60});
    desk.show(0x0000F0, RECT{5, 6, 7, 8});
    desk.show(0x0000F1, RECT{100, 110, 120, 130});
    while (!desk.duplication->isTaken()) {
        std::this_thread::sleep_for(1ms);
    }
    std::this_thread::sleep_for(30ms);
    CHECK(listener.count() == 1);
    desk.duplication->add({.pointer = POINT{50, 60}});
    const auto after = listener.waitFor(2);
    CHECK(after.pictureChanged && !after.picture->hasPointer);
    // Everything that was new meanwhile, and nothing else
    CHECK(after.changed.size() == 2 && after.changed[0] == Rect(5, 6, 7, 8) && after.changed[1] == Rect(100, 110, 120, 130));
    CHECK(after.pointer.visible && after.pointer.corner == Point(50, 60));
}

}  // namespace

int main() {
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) {
        return 1;
    }
    tellsThemApart();
    saysThatItIsInThePicture();
    waitsWhileItIsInDoubt();
    givesNoPixelsOfSomethingElse();
    return checkResult();
}

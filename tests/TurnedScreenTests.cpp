// Screens that are turned, from what Windows hands over to the clip. The screen is made up, so the last
// step, a real one, still has to be tried.

#include "Check.h"
#include "GifSamples.h"
#include "MadeUpOutput.h"
#include "OnWindows.h"
#include "capture/Duplication.h"
#include "capture/ScreenCapture.h"
#include "capture/Screens.h"
#include "graphics/Turner.h"
#include "recorder/FrameRenderer.h"
#include "recorder/RecordingSession.h"

#include <objbase.h>

#include <algorithm>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

using namespace snip;
using namespace snip::test;
using namespace snip::recorder;
using capture::Frame;
using capture::ScreenCapture;
using capture::ScreenPicture;

namespace {

constexpr Turn AllTurns[] = {Turn::None, Turn::Quarter, Turn::Half, Turn::ThreeQuarters};
constexpr DXGI_MODE_ROTATION Rotations[] = {DXGI_MODE_ROTATION_IDENTITY, DXGI_MODE_ROTATION_ROTATE90,
                                            DXGI_MODE_ROTATION_ROTATE180, DXGI_MODE_ROTATION_ROTATE270};

// Far away from every real screen.
constexpr Rect Place{-20000, -9000, -19700, -8800};  // 300 by 200 as people see it

// The picture that Windows has of what people see: turned back, one quarter after the other.
Image asWindowsHasIt(Image picture, Turn turn) {
    for (int quarters = static_cast<int>(turn); quarters > 0; --quarters) {
        const Image before = std::move(picture);
        picture = paint(before.height(), before.width(), [&](std::uint32_t x, std::uint32_t y) { return colorAt(before, before.width() - 1 - y, x); });
    }
    return picture;
}
RECT asWindowsHasIt(Rect area, Turn turn) {
    std::int32_t width = Place.width();
    for (int quarters = static_cast<int>(turn); quarters > 0; --quarters) {
        area = {area.top, width - area.right, area.bottom, width - area.left};
        width = width == Place.width() ? Place.height() : Place.width();
    }
    return {area.left, area.top, area.right, area.bottom};
}

void turnsOnTheChip() {
    const graphics::Device device = graphics::createDevice();
    const graphics::Turner turner(device);
    capture::PictureReader reader(device);
    Random random(2);
    for (const auto& [width, height] : {std::pair(300U, 200U), std::pair(1U, 7U), std::pair(1921U, 1079U)}) {
        const Image seen = paint(width, height, [&](auto, auto) { return random.color(); });
        for (const Turn turn : AllTurns) {
            const Image given = asWindowsHasIt(seen, turn);
            const auto from = graphics::makeTexture(device, given.width(), given.height(), false);
            device.context->UpdateSubresource(from.Get(), 0, nullptr, given.pixels().data(), static_cast<UINT>(given.stride()), 0);
            const ScreenPicture picture{.texture = graphics::makeTarget(device, width, height),
                                        .screen = {0, 0, static_cast<std::int32_t>(width), static_cast<std::int32_t>(height)}};
            turner.turn(from.Get(), turn, picture.texture.Get());
            CHECK(sameColors(reader.read(picture, picture.whole()), seen));
        }
    }
}

// A screen as people see it, and Windows with its own idea of it.
struct Desk {
    explicit Desk(Turn how) : turn(how) {
        const bool isOnItsSide = liesOnItsSide(turn);
        duplication = Microsoft::WRL::Make<MadeUpDuplication>(device, isOnItsSide ? 200U : 300U, isOnItsSide ? 300U : 200U,
                                                              Rotations[static_cast<std::size_t>(turn)]);
        screen = {.name = L"made up", .area = Place, .redraw = std::chrono::milliseconds(1), .turn = turn, .adapter = {},
                  .output = Microsoft::WRL::Make<MadeUpOutput>(duplication)};
    }
    // Changes this area, which Windows names if it is told to.
    void change(const Rect& area, bool isMove = false, bool isNamed = true) {
        for (std::int32_t y = area.top; y < area.bottom; ++y) {
            for (std::int32_t x = area.left; x < area.right; ++x) {
                setColor(seen, static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y), random.color());
            }
        }
        OutputFrame frame{.picture = asWindowsHasIt(seen, turn)};
        if (isNamed && isMove) {
            frame.moves.push_back({.SourcePoint = {}, .DestinationRect = asWindowsHasIt(area, turn)});
        } else if (isNamed) {
            frame.dirty.push_back(asWindowsHasIt(area, turn));
        }
        duplication->add(std::move(frame));
    }

    Turn turn;
    Random random{9};
    Image seen = paint(300, 200, [this](auto, auto) { return random.color(); });
    graphics::Device device = graphics::createDevice();
    ComPtr<MadeUpDuplication> duplication;
    capture::Screen screen;
};

class Listener final : public capture::Follower {
public:
    struct Heard {
        std::shared_ptr<const ScreenPicture> picture;
        bool pictureChanged;
        std::vector<Rect> changed;
        Point pointer;
    };
    void take(const Frame& frame) noexcept override {
        const std::scoped_lock lock(mutex_);
        std::vector<Rect> changed(frame.changed.begin(), frame.changed.end());
        changed.erase(std::unique(changed.begin(), changed.end()), changed.end());  // the first one can say it twice
        heard_.push_back({frame.picture, frame.pictureChanged, std::move(changed), frame.pointer.corner});
        changed_.notify_all();
    }
    void lost(capture::Loss) noexcept override { CHECK(false); }
    Heard waitFor(std::size_t number) {
        std::unique_lock lock(mutex_);
        CHECK(changed_.wait_for(lock, std::chrono::seconds(60), [&] { return heard_.size() >= number; }));
        return heard_.size() >= number ? heard_[number - 1] : Heard{};
    }

private:
    std::mutex mutex_;
    std::condition_variable changed_;
    std::vector<Heard> heard_;
};

void givesWhatPeopleSee() {
    for (const Turn turn : AllTurns) {
        Desk desk(turn);
        Listener listener;
        capture::PictureReader reader(desk.device);
        desk.duplication->add({.picture = asWindowsHasIt(desk.seen, turn)});
        ScreenCapture capture(desk.device, desk.screen);
        const auto following = capture.follow(listener);
        const auto isRight = [&](const Listener::Heard& heard, const std::vector<Rect>& changed) {
            CHECK(heard.picture && heard.pictureChanged && heard.picture->screen == Place && heard.changed == changed);
            CHECK(heard.picture && sameColors(reader.read(*heard.picture, heard.picture->whole()), desk.seen));
        };
        const Rect whole{0, 0, 300, 200};
        isRight(listener.waitFor(1), {whole});
        desk.change({10, 20, 90, 25});  // near the upper left, and wider than high
        isRight(listener.waitFor(2), {{10, 20, 90, 25}});
        desk.change({250, 100, 300, 200}, true);  // moved into the lower right corner
        isRight(listener.waitFor(3), {{250, 100, 300, 200}});
        desk.change({5, 5, 6, 6}, false, false);  // Windows doesn't say where, so it can be anywhere
        isRight(listener.waitFor(4), {whole});

        desk.duplication->add({.pointer = POINT{211, 47}});  // which is turned already
        const auto moved = listener.waitFor(5);
        CHECK(!moved.pictureChanged && moved.pointer == Point(211, 47) && moved.picture == listener.waitFor(4).picture);
    }
}

// Somebody turns the screen, and Windows says so only to whoever asks.
void refusesAPictureOfAnotherShape() {
    Desk desk(Turn::Quarter);
    capture::Screen wrong = desk.screen;
    for (const Turn turn : {Turn::None, Turn::Half, Turn::ThreeQuarters}) {
        wrong.turn = turn;
        CHECK(throws<std::system_error>([&] { const capture::Duplication duplication(desk.device, wrong); }));
    }
    const capture::Duplication right(desk.device, desk.screen);
    wrong = desk.screen;
    wrong.area.right -= 1;
    CHECK(throws<std::system_error>([&] { const capture::Duplication duplication(desk.device, wrong); }));
}

void recordsIt() {
    const std::filesystem::path folder = std::filesystem::temp_directory_path() / (L"Turned " + std::to_wstring(GetCurrentProcessId()));
    std::filesystem::create_directory(folder);
    for (const Turn turn : AllTurns) {
        Desk desk(turn);
        const Rect part{31, 17, 271, 187};
        const auto recorded = [&] {
            return paint(240, 170, [&](std::uint32_t x, std::uint32_t y) { return colorAt(desk.seen, x + 31, y + 17); });
        };
        std::vector<Image> shown{recorded()};
        desk.duplication->add({.picture = asWindowsHasIt(desk.seen, turn)});
        const auto capture = std::make_shared<ScreenCapture>(desk.device, desk.screen);
        ScreenSource source = sourceFrom({.screen = desk.screen, .device = desk.device, .capture = capture});
        source.isLocked = [] { return false; };
        source.isThere = [] { return true; };
        std::optional<Clip> clip;
        bool isWritten = false;
        {
            RecordingSession session(std::move(source),
                                     {.area = part.moved(Place.left, Place.top), .step = Hundredths{2}, .showsPointer = false, .folder = folder},
                                     {.ended = [](RecordingEnd) { CHECK(false); },
                                      .kept = [&](Clip kept, const std::exception_ptr& failure) {
                                          CHECK(!failure);
                                          clip = std::move(kept);
                                      },
                                      .written = [&](const std::exception_ptr& failure) {
                                          CHECK(!failure);
                                          isWritten = true;
                                      }});
            const auto goOn = [&](const auto& holds) { return waitFor(holds, handleMessages); };
            CHECK(goOn([&] { return session.effort().frames >= 1; }));
            for (int i = 0; i < 12; ++i) {
                const auto left = static_cast<std::int32_t>(desk.random.below(280));
                const auto top = static_cast<std::int32_t>(desk.random.below(180));
                const int before = session.effort().frames;
                const Rect area{left, top, left + 20, top + 20};
                desk.change(area, i % 3 == 0);
                shown.push_back(recorded());
                CHECK(goOn([&] { return area.intersected(part).empty() ? desk.duplication->isTaken() : session.effort().frames > before; }));
            }
            session.stop(now());
            CHECK(goOn([&] { return clip.has_value() && isWritten; }));
        }
        CHECK(clip && clip->frames.size() > 6);
        if (clip) {
            // Each is a picture that was shown, in their order, and the last one is the last.
            FrameRenderer renderer(*clip);
            std::size_t next = 0;
            for (const ClipFrame& frame : clip->frames) {
                const Image& picture = renderer.render(frame);
                while (next < shown.size() && !sameColors(picture, shown[next])) {
                    ++next;
                }
                CHECK(next < shown.size());
            }
            CHECK(sameColors(renderer.render(clip->frames.back()), shown.back()));
        }
    }
    std::error_code ignored;
    std::filesystem::remove_all(folder, ignored);
}

}  // namespace

int main() {
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) {
        return 1;
    }
    turnsOnTheChip();
    givesWhatPeopleSee();
    refusesAPictureOfAnotherShape();
    recordsIt();
    return checkResult();
}

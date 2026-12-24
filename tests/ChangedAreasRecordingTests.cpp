// A screen on which anything can happen, recorded only where it says that something changed. Nobody
// keeps up with it, so looks and frames are left out. Every picture in the clip must still be one that
// the screen has shown, down to the last pixel.

#include "Check.h"
#include "GifSamples.h"
#include "recorder/FrameRenderer.h"
#include "recorder/Recorder.h"
#include "recorder/ScreenFollower.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <future>
#include <memory>
#include <optional>
#include <thread>
#include <vector>

using namespace std::chrono_literals;
using namespace snip::test;
using namespace snip::recorder;
using snip::Image;
using snip::Rect;
using snip::capture::Pointer;
using snip::capture::ScreenPicture;
using snip::recorder::gif::EncodingThreads;
using Time = Recorder::Time;

namespace {

constexpr Time Start = 1000s;
constexpr Rect Screen{-300, -200, 60, 90};  // 360 by 290
constexpr Rect Area{-277, -181, -47, 12};   // 230 by 193, and no edge of it is one of a tile
constexpr Rect Part{23, 19, 253, 212};      // the same in the picture

// What a person sees, and where it has just changed.
class Desktop {
public:
    explicit Desktop(std::uint32_t seed)
        : random_(seed), picture_(paint(360, 290, [&](auto, auto) { return random_.below(6) * 0x2A2A2A; })) {}

    // Each picture has its number in one pixel of the recorded area.
    std::vector<Rect> next(std::uint32_t number) {
        std::vector<Rect> changed;
        for (std::uint32_t i = random_.below(4); i > 0; --i) {
            const Rect area = anywhere();
            switch (random_.below(4)) {
                case 0: paintOver(area); break;                       // something new
                case 1: moveTo(area); break;                          // a window that is dragged
                case 2: scroll(area); break;                          // a page
                default: break;                                       // Windows can name more than changed
            }
            changed.push_back(area);
        }
        setColor(picture_, static_cast<std::uint32_t>(Part.left), static_cast<std::uint32_t>(Part.top), number);
        changed.push_back({Part.left, Part.top, Part.left + 1, Part.top + 1});
        return changed;
    }
    [[nodiscard]] Image recorded() const {
        return paint(static_cast<std::uint32_t>(Part.width()), static_cast<std::uint32_t>(Part.height()), [&](std::uint32_t x, std::uint32_t y) {
            return colorAt(picture_, x + static_cast<std::uint32_t>(Part.left), y + static_cast<std::uint32_t>(Part.top));
        });
    }

private:
    [[nodiscard]] Rect anywhere() {
        const auto side = [&](std::int32_t whole) { return 1 + static_cast<std::int32_t>(random_.below(random_.below(4) == 0 ? static_cast<std::uint32_t>(whole) : 30)); };
        const std::int32_t width = side(360);
        const std::int32_t height = side(290);
        const auto left = static_cast<std::int32_t>(random_.below(static_cast<std::uint32_t>(361 - width)));
        const auto top = static_cast<std::int32_t>(random_.below(static_cast<std::uint32_t>(291 - height)));
        return {left, top, left + width, top + height};
    }
    template <typename Color>
    void draw(const Rect& area, const Color& color) {
        for (std::int32_t y = area.top; y < area.bottom; ++y) {
            for (std::int32_t x = area.left; x < area.right; ++x) {
                setColor(picture_, static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y), color(x, y));
            }
        }
    }
    void paintOver(const Rect& area) {
        const Rgb color = random_.below(40) * 0x050505;
        draw(area, [&](auto, auto) { return color; });
    }
    void moveTo(const Rect& area) {
        const Image before = picture_;
        const std::int32_t left = static_cast<std::int32_t>(random_.below(static_cast<std::uint32_t>(361 - area.width())));
        const std::int32_t top = static_cast<std::int32_t>(random_.below(static_cast<std::uint32_t>(291 - area.height())));
        draw(area, [&](std::int32_t x, std::int32_t y) {
            return colorAt(before, static_cast<std::uint32_t>(x - area.left + left), static_cast<std::uint32_t>(y - area.top + top));
        });
    }
    void scroll(const Rect& area) {
        const Image before = picture_;
        draw(area, [&](std::int32_t x, std::int32_t y) {
            return y + 3 < area.bottom ? colorAt(before, static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y + 3)) : random_.below(8) * 0x202020;
        });
    }

    Random random_;
    Image picture_;
};

struct Pace {
    std::uint32_t mostMsToRead = 0;
    std::uint32_t mostMsToStore = 0;
    bool waits = false;  // for each frame, so that none is left out
};

struct Recorded {
    Clip clip;
    std::vector<Image> shown;  // by their number
    std::vector<std::byte> file;
    int leftOut = 0;
};

Recorded record(std::uint32_t seed, std::uint32_t frames, const Pace& pace) {
    Recorded result;
    Desktop desktop(seed);
    Random random(seed + 1000);
    Random slowness(seed + 2000);  // only for the thread that reads
    Random storing(seed + 3000);   // and only for the one that stores
    for (std::uint32_t i = 0; i < frames; ++i) {
        result.shown.emplace_back();
    }
    std::atomic<Time> time = Start;
    std::promise<void> written;
    std::promise<Clip> kept;
    MemorySink sink;
    EncodingThreads threads(2);
    {
        Recorder recorder({.store = std::make_shared<PictureStore>(230, 193),
                           .step = Hundredths{2},
                           .redraw = 1ms,
                           .now = [&] { return Recorder::Moment{.time = time}; },
                           .prepareWriting = {},
                           .stored = [&](auto) { std::this_thread::sleep_for(std::chrono::milliseconds(storing.below(pace.mostMsToStore + 1))); }},
                          sink, threads,
                          {.ended = [](RecordingEnd) { CHECK(false); },
                           .kept = [&](Clip clip, const std::exception_ptr& failure) {
                               CHECK(!failure);
                               kept.set_value(std::move(clip));
                           },
                           .written = [&](const std::exception_ptr& failure) {
                               CHECK(!failure);
                               written.set_value();
                           }});
        ScreenFollower follower(recorder, partOfPicture(Area, Screen), Screen,
                                [&](const ScreenPicture& picture, const Rect& part, Patch& tiles) {
                                    CHECK(part == Part);
                                    std::this_thread::sleep_for(std::chrono::milliseconds(slowness.below(pace.mostMsToRead + 1)));
                                    const Image& image = result.shown[static_cast<std::size_t>((picture.appeared - Start) / 20ms)];
                                    // As from the graphics chip: only these areas, and nothing beside them.
                                    for (const snip::recorder::Area& area : tiles.tiles().areas()) {
                                        tiles.fill(area, &image.row(area.top)[std::size_t{area.left} * Image::BytesPerPixel], image.stride());
                                    }
                                },
                                [] { return false; });
        const auto arrow = std::make_shared<const snip::capture::PointerShape>(snip::capture::PointerShape{
            .kind = snip::capture::PointerShape::Kind::Color, .width = 4, .height = 4, .stride = 16, .hotspot = {},
            .bytes = std::vector<std::byte>(64, std::byte{0xFF})});
        Pointer pointer{.shape = arrow, .corner = {100, 100}, .visible = true};
        const auto show = [&](bool pictureChanged, const std::vector<Rect>& changed) {
            const int before = recorder.effort().frames;
            follower.take({.picture = std::make_shared<const ScreenPicture>(ScreenPicture{.texture = nullptr, .screen = Screen, .appeared = time}),
                           .pictureChanged = pictureChanged,
                           .changed = changed,
                           .pointer = pointer});
            while (pace.waits && recorder.effort().frames == before) {
                std::this_thread::yield();
            }
        };
        for (std::uint32_t i = 0; i < frames; ++i) {
            time = Start + i * 20ms;
            if (random.below(3) == 0) {
                pointer.corner = {static_cast<std::int32_t>(random.below(360)), static_cast<std::int32_t>(random.below(290))};
            }
            // Now and then only the pointer moves, which must not hide what was new before.
            if (i > 0 && random.below(4) == 0) {
                pointer.corner.x = (pointer.corner.x + 7) % 200 + 30;
                pointer.corner.y = 60;
                result.shown[i] = desktop.recorded();
                show(false, {});
                continue;
            }
            std::vector<Rect> changed = desktop.next(i);
            if (i == 0) {
                changed = {{0, 0, Screen.width(), Screen.height()}};
            }
            result.shown[i] = desktop.recorded();
            show(true, changed);
            if (!pace.waits && random.below(3) == 0) {
                std::this_thread::sleep_for(1ms);
            }
        }
        recorder.stop(Start + frames * 20ms);
        result.clip = kept.get_future().get();
        written.get_future().wait();
        result.leftOut = recorder.effort().leftOut;
    }
    result.file = std::move(sink.file);
    return result;
}

// Compares each picture with the one that has its number.
void check(const Recorded& recorded) {
    Clip clip = recorded.clip;
    clip.view.showsPointer = false;
    FrameRenderer renderer(clip);
    std::int64_t latest = -1;
    for (const ClipFrame& frame : clip.frames) {
        const Image& picture = renderer.render(frame);
        const std::uint32_t number = colorAt(picture, 0, 0);
        CHECK(number < recorded.shown.size() && static_cast<std::int64_t>(number) >= latest);
        latest = number;
        if (number < recorded.shown.size()) {
            CHECK(sameColors(picture, recorded.shown[number]));
        }
    }
    CHECK(!clip.frames.empty() && sameColors(renderer.render(clip.frames.back()), recorded.shown.back()));  // what was there last
}

void losesNoChangeWhateverIsLeftOut() {
    int leftOut = 0;
    std::size_t kept = 0;
    for (std::uint32_t seed = 1; seed <= 5; ++seed) {
        for (const Pace& pace : {Pace{.mostMsToRead = 3}, Pace{.mostMsToStore = 6}, Pace{.mostMsToRead = 1, .mostMsToStore = 4}}) {
            const Recorded recorded = record(seed, 160, pace);
            check(recorded);
            leftOut += recorded.leftOut;
            kept += recorded.clip.frames.size();
        }
    }
    std::printf("%zu frames kept, %d left out\n", kept, leftOut);
    CHECK(leftOut > 300 && kept > 300);
}

// The file is the one that comes out when all of every picture is looked at.
void writesTheSameFile() {
    for (std::uint32_t seed = 1; seed <= 6; ++seed) {
        const Recorded recorded = record(seed, 120, {.waits = true});
        check(recorded);
        CHECK(recorded.leftOut == 0);
        MemorySink elsewhere;
        EncodingThreads threads(3);
        FrameRenderer renderer(recorded.clip);
        gif::GifEncoder encoder(230, 193, elsewhere, threads);
        Hundredths start{0};
        for (const ClipFrame& frame : recorded.clip.frames) {
            encoder.add(renderer.render(frame), start);
            start += frame.delay;
        }
        encoder.finish(start);
        CHECK(elsewhere.file == recorded.file);
    }
}

}  // namespace

int main() {
    losesNoChangeWhateverIsLeftOut();
    writesTheSameFile();
    return checkResult();
}

#include "Check.h"
#include "GifSamples.h"
#include "MarkSamples.h"
#include "recorder/Clip.h"
#include "recorder/EditHistory.h"
#include "recorder/FrameRenderer.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <stdexcept>
#include <vector>

using namespace snip::test;
using snip::Image;
using snip::recorder::Area;
using snip::recorder::Clip;
using snip::recorder::ClipFrame;
using snip::recorder::EditHistory;
using snip::recorder::FrameRange;
using snip::recorder::FrameRenderer;
using snip::recorder::Mask;
using snip::recorder::PictureStore;
using snip::recorder::StoredPicture;
using snip::recorder::View;

namespace {

constexpr std::uint32_t Width = 100;
constexpr std::uint32_t Height = 80;

// A recording in which each frame has its own plain color: 1, 2, 3 and so on. Frame i shows
// for i + 2 hundredths.
struct Recording {
    explicit Recording(std::uint32_t frames) {
        clip.store = std::make_shared<PictureStore>(Width, Height);
        for (std::uint32_t i = 0; i < frames; ++i) {
            clip.frames.push_back(
                {.picture = std::make_shared<const StoredPicture>(clip.store->add(plain(Width, Height, i + 1))),
                 .pointer = {},
                 .delay = Hundredths{static_cast<int>(i) + 2}});
        }
        clip.view.crop = {.left = 0, .top = 0, .right = Width, .bottom = Height};
    }

    [[nodiscard]] Image shown(const Clip& edited, std::size_t frame) const {
        return FrameRenderer(edited).render(edited.frames[frame]);
    }
    [[nodiscard]] std::vector<Rgb> colors(const Clip& edited) const {
        std::vector<Rgb> colors;
        for (std::size_t i = 0; i < edited.frames.size(); ++i) {
            colors.push_back(colorAt(shown(edited, i), 0));
        }
        return colors;
    }

    Clip clip;
};

void removesAndTrims() {
    const Recording recording(6);
    Clip clip = recording.clip;
    CHECK(clip.length() == Hundredths{2 + 3 + 4 + 5 + 6 + 7});
    clip.remove({.first = 1, .count = 2});
    CHECK(recording.colors(clip) == std::vector<Rgb>({1, 4, 5, 6}));
    CHECK(clip.length() == Hundredths{2 + 5 + 6 + 7});
    clip.trimTo({.first = 1, .count = 2});
    CHECK(recording.colors(clip) == std::vector<Rgb>({4, 5}));
    CHECK(clip.length() == Hundredths{5 + 6});

    CHECK(throws<std::invalid_argument>([&] { clip.remove({.first = 0, .count = 2}); }));
    CHECK(throws<std::invalid_argument>([&] { clip.remove({.first = 2, .count = 1}); }));
    CHECK(throws<std::invalid_argument>([&] { clip.remove({.first = 1, .count = std::size_t(-1)}); }));
    CHECK(throws<std::invalid_argument>([&] { clip.trimTo({.first = 0, .count = 0}); }));
    CHECK(clip.frames.size() == 2);
}

void keepsTheSpeedWithoutEveryOther() {
    for (const std::uint32_t frames : {1U, 2U, 5U, 6U}) {
        const Recording recording(frames);
        Clip clip = recording.clip;
        clip.removeEveryOther();
        CHECK(clip.frames.size() == (frames + 1) / 2);
        CHECK(clip.length() == recording.clip.length());
        const std::vector<Rgb> colors = recording.colors(clip);
        for (std::size_t i = 0; i < colors.size(); ++i) {
            CHECK(colors[i] == i * 2 + 1);
        }
    }
}

void changesDelays() {
    Clip clip = Recording(4).clip;
    clip.setDelay({.first = 1, .count = 2}, Hundredths{50});
    CHECK(clip.length() == Hundredths{2 + 50 + 50 + 5});
    CHECK(throws<std::invalid_argument>([&] { clip.setDelay({.first = 0}, Hundredths{1}); }));
}

// The first number is the GIF's own time for each frame, the second what stays of it.
void changesItsSpeed() {
    const auto clipOf = [](const std::vector<int>& delays) {
        Clip clip = Recording(static_cast<std::uint32_t>(delays.size())).clip;
        for (std::size_t i = 0; i < delays.size(); ++i) {
            clip.frames[i].delay = Hundredths{delays[i]};
        }
        return clip;
    };
    const auto delaysOf = [](const Clip& clip) {
        std::vector<int> delays;
        for (const auto& frame : clip.frames) {
            delays.push_back(frame.delay.count());
        }
        return delays;
    };
    using Places = std::vector<std::size_t>;
    Clip clip = clipOf({5, 10, 40, 7});
    CHECK((clip.changeSpeed(50) == Places{0, 1, 2, 3} && delaysOf(clip) == std::vector{10, 20, 80, 14}));
    clip = clipOf({5, 5, 5, 5, 5, 5});  // 2.5 each, and all together 15
    CHECK((clip.changeSpeed(200) == Places{0, 1, 2, 3, 4, 5} && delaysOf(clip) == std::vector{3, 2, 3, 2, 3, 2}));
    clip = clipOf({2, 2, 2, 2, 2, 2, 2});  // the quickest there is, so every other frame goes
    CHECK((clip.changeSpeed(200) == Places{0, 2, 4} && delaysOf(clip) == std::vector{2, 2, 3}));
    clip = clipOf({100, 2, 2, 100});  // what goes was too short to be seen, and the rest stays in time
    CHECK((clip.changeSpeed(200) == Places{0, 1, 3} && delaysOf(clip) == std::vector{50, 2, 50}));
    clip = clipOf({30, 2});  // the last one would be too short
    CHECK((clip.changeSpeed(200) == Places{0} && delaysOf(clip) == std::vector{16}));
    clip = clipOf({2});
    CHECK((clip.changeSpeed(200) == Places{0} && delaysOf(clip) == std::vector{2}));
    CHECK(throws<std::invalid_argument>([&] { clip.changeSpeed(0); }));

    // Whatever the times: nothing drifts, nothing is too short, and nothing changes its place.
    Random random(4);
    for (int round = 0; round < 60; ++round) {
        std::vector<int> delays(1 + random.below(40));
        for (int& delay : delays) {
            delay = 2 + static_cast<int>(random.below(random.below(2) ? 4 : 60));
        }
        const Clip before = clipOf(delays);
        const std::uint32_t percent = std::vector{50U, 75U, 150U, 200U}[random.below(4)];
        Clip after = before;
        const Places stayed = after.changeSpeed(percent);
        CHECK(!stayed.empty() && stayed.front() == 0 && std::ranges::is_sorted(stayed) && stayed.size() == after.frames.size());
        const auto exact = [&](std::size_t until) {
            double time = 0;
            for (std::size_t i = 0; i < until; ++i) {
                time += delays[i] * 100.0 / percent;
            }
            return time;
        };
        int start = 0;
        for (std::size_t i = 0; i < stayed.size(); ++i) {
            // One that comes too soon after the one before waits until its turn, so for less than that takes.
            CHECK(start - exact(stayed[i]) >= -0.5 && start - exact(stayed[i]) < 2.5 && after.frames[i].delay >= Hundredths{2});
            CHECK(after.frames[i].picture == before.frames[stayed[i]].picture);
            start += after.frames[i].delay.count();
        }
        CHECK(std::abs(after.length().count() - exact(delays.size())) <= 0.5 || after.length() == Hundredths{2});
        CHECK(percent > 100 || after.frames.size() == before.frames.size());
    }
}

// Such as 20 frames a second instead of 50. A pause stays, however soon it comes after something else.
void limitsItsRate() {
    const auto clipOf = [](std::size_t frames, int delay) {
        Clip clip = Recording(static_cast<std::uint32_t>(frames)).clip;
        for (auto& frame : clip.frames) {
            frame.delay = Hundredths{delay};
        }
        return clip;
    };
    Clip clip = clipOf(100, 2);
    CHECK(clip.rate() == 50);
    const auto stayed = clip.limitRate(20);
    CHECK(stayed.size() == 40 && clip.rate() == 20 && clip.length() == Hundredths{200} && clip.speed == 100);
    CHECK(std::ranges::all_of(clip.frames, [](const auto& frame) { return frame.delay == Hundredths{5}; }));
    CHECK(clip.limitRate(30).size() == 40);  // more than there are changes nothing
    (void)clip.limitRate(1);
    CHECK(clip.frames.size() == 2 && clip.rate() == 1);
    CHECK(throws<std::invalid_argument>([&] { clip.limitRate(0); }));

    clip = clipOf(6, 5);
    clip.frames[3].delay = Hundredths{300};
    CHECK(clip.rate() == 20);
    CHECK((clip.limitRate(8) == std::vector<std::size_t>{0, 2, 3, 5} || clip.length() == Hundredths{325}));
    CHECK(std::ranges::any_of(clip.frames, [](const auto& frame) { return frame.delay > Hundredths{280}; }));
}

void remembersItsSpeed() {
    Clip clip = Recording(4).clip;
    for (auto& frame : clip.frames) {
        frame.delay = Hundredths{10};
    }
    const Clip before = clip;
    clip.changeSpeed(50);
    CHECK(clip.speed == 50 && clip.length() == Hundredths{80});
    clip.changeSpeed(200);  // of how it was recorded, not of now
    CHECK(clip.length() == Hundredths{20} && clip.frames.size() == 4);
    clip.changeSpeed(100);
    CHECK(clip == before);
}

void addsAndTurnsFrames() {
    const Recording recording(5);
    Clip clip = recording.clip;
    clip.insert(5, std::span(clip.frames).first(2));
    clip.insert(0, std::span(clip.frames).subspan(4, 1));
    CHECK(recording.colors(clip) == std::vector<Rgb>({5, 1, 2, 3, 4, 5, 1, 2}));
    CHECK(throws<std::invalid_argument>([&] { clip.insert(9, clip.frames); }));
    const std::vector<FrameRange> some{{.first = 0}, {.first = 2, .count = 2}, {.first = 7}};
    clip.reverse(some);
    CHECK(recording.colors(clip) == std::vector<Rgb>({2, 1, 3, 2, 4, 5, 1, 5}));
    clip.reverse(some);
    clip.trimTo({.first = 1, .count = 5});
    CHECK(clip == recording.clip);
}

// Whether two frames differ is what somebody who watches it would say.
void leavesOutWhatDoesNotMove() {
    const auto store = std::make_shared<PictureStore>(Width, Height);
    const auto pictureOf = [&](Rgb left, Rgb right) {
        return std::make_shared<const StoredPicture>(store->add(paint(Width, Height, [&](std::uint32_t x, auto) { return x < 50 ? left : right; })));
    };
    Clip clip;
    clip.store = store;
    clip.view.crop = store->area();
    const auto pointer = whiteSquare(3);
    const auto add = [&](Rgb left, Rgb right, int pointerAt) {
        clip.frames.push_back({.picture = pictureOf(left, right), .pointer = {.shape = pointer, .left = pointerAt, .top = 5}, .delay = Hundredths{4}});
    };
    add(0x101010, 0x505050, 5);
    add(0x101010, 0x505050, 5);
    add(0x101010, 0x505050, 9);   // the pointer
    add(0x101010, 0x525252, 9);   // hardly any difference
    add(0x101010, 0x545454, 9);   // and again
    add(0x101010, 0x909090, 9);
    add(0x101010, 0x909090, 9);
    using Places = std::vector<std::size_t>;
    const auto stay = [](Clip edited) {
        const Hundredths length = edited.length();
        const auto stayed = edited.removeUnchanged();
        CHECK(edited.length() == length && edited.frames.size() == stayed.size());
        return stayed;
    };
    CHECK((stay(clip) == Places{0, 2, 3, 4, 5}));
    Clip other = clip;
    other.view.showsPointer = false;
    CHECK((stay(other) == Places{0, 3, 4, 5}));
    other.view.crop.right = 40;  // only the left half is in it
    CHECK((stay(other) == Places{0}));
    other = clip;
    other.view.colors.ignored = 3;  // compared with the one that stayed, so that nothing creeps
    CHECK((stay(other) == Places{0, 2, 4, 5}));
}

void playsBack() {
    Clip clip = Recording(4).clip;
    CHECK(clip.playOrder() == std::vector<std::size_t>({0, 1, 2, 3}));
    clip.playsBackAndForth = true;
    CHECK(clip.playOrder() == std::vector<std::size_t>({0, 1, 2, 3, 2, 1}));
    CHECK(clip.length() == Hundredths{2 + 3 + 4 + 5 + 4 + 3});
    clip.trimTo({.first = 0, .count = 2});
    CHECK(clip.playOrder() == std::vector<std::size_t>({0, 1}));
    CHECK(clip.length() == Hundredths{5});
    clip.trimTo({.first = 0, .count = 1});
    CHECK(clip.playOrder() == std::vector<std::size_t>({0}));
    Clip empty;
    empty.playsBackAndForth = true;
    CHECK(empty.playOrder().empty() && empty.length() == Hundredths{0});
}

void freezesAPart() {
    Recording recording(5);
    Mask mask(Width, Height);
    mask.paint({50, 40}, {50, 40}, 20);
    const auto expected = [&](Rgb background, Rgb frozen) {
        return paint(Width, Height, [&](std::uint32_t x, std::uint32_t y) {
            return mask.contains(x, y) ? frozen : background;
        });
    };

    Clip clip = recording.clip;
    clip.freeze({.first = 2, .count = 2}, mask);
    CHECK(sameColors(recording.shown(clip, 1), plain(Width, Height, 2)));
    CHECK(sameColors(recording.shown(clip, 2), expected(3, 2)));
    CHECK(sameColors(recording.shown(clip, 3), expected(4, 2)));
    CHECK(sameColors(recording.shown(clip, 4), plain(Width, Height, 5)));

    clip.freeze({.first = 4}, mask);  // on top of what is already frozen
    CHECK(sameColors(recording.shown(clip, 4), expected(5, 2)));

    Clip fromStart = recording.clip;
    fromStart.freeze({.first = 0, .count = 3}, mask);
    CHECK(sameColors(recording.shown(fromStart, 0), plain(Width, Height, 1)));
    CHECK(sameColors(recording.shown(fromStart, 2), expected(3, 1)));
    CHECK(sameColors(recording.shown(recording.clip, 2), plain(Width, Height, 3)));

    // What one frame shows, in all of them, also in those before it.
    Clip all = recording.clip;
    all.freezeAll(2, mask);
    for (std::size_t i = 0; i < all.frames.size(); ++i) {
        CHECK(sameColors(recording.shown(all, i), expected(static_cast<Rgb>(i + 1), 3)));
    }
    CHECK(all.frames[2].picture == recording.clip.frames[2].picture);
    const Clip once = all;
    all.freezeAll(4, mask);
    CHECK(all == once);  // it is the same everywhere by now
    CHECK(throws<std::invalid_argument>([&] { all.freezeAll(5, mask); }));
}

void showsCropPointerAndSize() {
    Random random(3);
    const Image picture = paint(Width, Height, [&](auto, auto) { return random.color(); });
    const auto store = std::make_shared<PictureStore>(Width, Height);
    const auto shape = whiteSquare(3);
    Clip clip;
    clip.store = store;
    clip.frames.push_back({.picture = std::make_shared<const StoredPicture>(store->add(picture)),
                           .pointer = {.shape = shape, .left = 20, .top = 9}});
    clip.view.crop = {.left = 10, .top = 10, .right = 70, .bottom = 50};

    const auto expected = [&](bool withPointer) {
        return paint(60, 40, [&](std::uint32_t x, std::uint32_t y) {
            const bool covered = withPointer && x >= 10 && x < 13 && y < 2;
            return covered ? 0xFFFFFF : colorAt(picture, x + 10, y + 10);
        });
    };
    CHECK(sameColors(FrameRenderer(clip).render(clip.frames[0]), expected(true)));
    clip.view.showsPointer = false;
    CHECK(sameColors(FrameRenderer(clip).render(clip.frames[0]), expected(false)));

    clip.view.scaleTo(50);
    CHECK(clip.view.width() == 30 && clip.view.height() == 20);
    const Image half = FrameRenderer(clip).render(clip.frames[0]);
    CHECK(half.width() == 30 && half.height() == 20);
    clip.view.crop = {.left = 3, .top = 3, .right = 4, .bottom = 4};
    clip.view.scaleTo(25);
    CHECK(clip.view.width() == 1 && clip.view.height() == 1);
    CHECK(colorAt(FrameRenderer(clip).render(clip.frames[0]), 0) == colorAt(picture, 3, 3));
}

void sizesTheGif() {
    snip::editing::Framing view{.crop = {.left = 10, .top = 20, .right = 210, .bottom = 120}};
    CHECK(view.width() == 200 && view.height() == 100 && view.percent() == 100);
    view.resize({.width = 150, .height = 90});  // any shape
    CHECK(view.width() == 150 && view.height() == 90 && view.percent() == 75);
    view.cropTo({.left = 0, .top = 0, .right = 100, .bottom = 200});  // as large as before
    CHECK(view.width() == 75 && view.height() == 180);
    view.scaleTo(100);
    CHECK(!view.size && view.width() == 100);
    view.cropTo({.left = 0, .top = 0, .right = 50, .bottom = 50});
    CHECK(!view.size && view.width() == 50);
    view.scaleTo(9999);
    CHECK(view.width() == 200 && view.percent() == snip::editing::Framing::LargestPercent);
    view.resize({.width = 0, .height = 7});
    CHECK(view.width() == 1 && view.height() == 7);
    CHECK(view.isPossible({.width = 200, .height = 1}) && !view.isPossible({.width = 201, .height = 1}) && !view.isPossible({.width = 1, .height = 0}));
    view = {.crop = {.right = 40'000, .bottom = 10}};
    view.scaleTo(400);
    CHECK(view.width() == 65'535 && view.height() == 40);  // no GIF is wider
}

// Frames in any order must look the same as each frame on its own, although only what is
// different from the one before is made anew.
void rendersInAnyOrder() {
    constexpr std::uint32_t Side = 200;
    Random random(4);
    Image picture = paint(Side, Side, [&](auto, auto) { return random.color(); });
    Clip clip;
    clip.store = std::make_shared<PictureStore>(Side, Side);
    const auto shape = whiteSquare(9);
    for (std::uint32_t i = 0; i < 8; ++i) {
        setColor(picture, random.below(Side * Side), random.color());
        const int place = static_cast<int>(random.below(Side + 20)) - 10;  // also outside
        clip.frames.push_back(
            {.picture = std::make_shared<const StoredPicture>(clip.store->add(picture)),
             .pointer = {.shape = i % 3 == 0 ? nullptr : shape, .left = place, .top = 190 - place}});
    }
    clip.view.crop = {.left = 5, .top = 9, .right = 180, .bottom = 171};
    for (const std::uint32_t percent : {100U, 60U}) {
        clip.view.scaleTo(percent);
        FrameRenderer renderer(clip);
        for (int i = 0; i < 60; ++i) {
            const auto& frame = clip.frames[random.below(8)];
            CHECK(sameColors(renderer.render(frame), FrameRenderer(clip).render(frame)));
        }
    }
}

// Whoever compares pictures needs to look nowhere else.
void saysWhereAPictureDiffers() {
    Random random(21);
    std::size_t looked = 0;
    std::size_t all = 0;
    for (int round = 0; round < 24; ++round) {
        Clip clip;
        clip.store = std::make_shared<PictureStore>(300, 200);
        Image screen = paint(300, 200, [&](auto, auto) { return random.color(); });
        const auto pointer = whiteSquare(1 + random.below(20));
        for (int i = 0; i < 10; ++i) {
            const std::uint32_t left = random.below(300);
            const std::uint32_t top = random.below(200);
            const std::uint32_t bottom = std::min(top + random.below(40), 200U);
            for (std::uint32_t y = top; y < bottom; ++y) {
                for (std::uint32_t x = left; x < std::min(left + 25, 300U); ++x) {
                    setColor(screen, x, y, random.color());
                }
            }
            snip::recorder::PointerPlace place;
            if (random.below(4) != 0) {
                place = {.shape = pointer, .left = static_cast<int>(random.below(320)) - 10, .top = static_cast<int>(random.below(220)) - 10};
            }
            clip.frames.push_back({.picture = std::make_shared<const StoredPicture>(clip.store->add(screen)), .pointer = place, .delay = Hundredths{4}});
        }
        clip.view.crop = {.left = random.below(100), .top = random.below(80), .right = 150 + random.below(151), .bottom = 100 + random.below(101)};
        clip.view.isSharp = round % 5 == 0;
        clip.view.showsPointer = random.below(4) != 0;
        clip.view.colors = {.saturation = round % 3 == 0 ? 40 : 0};
        clip.view.scaleTo(round % 2 == 0 ? 100U : 25 + random.below(125));
        for (std::uint32_t id = 1; round % 4 != 0 && id < 5; ++id) {
            const auto left = static_cast<int>(random.below(320)) - 20;
            const auto top = static_cast<int>(random.below(220)) - 20;
            const FrameRange first{.first = random.below(6), .count = 1 + random.below(4)};
            clip.addMark(markAt(id, {left, top, left + 1 + static_cast<int>(random.below(90)), top + 1 + static_cast<int>(random.below(40))}, 0x80402010,
                                id == 3 ? std::optional(0xFFFF00U) : std::nullopt),
                         std::span(&first, 1));
        }
        FrameRenderer renderer(clip);
        Image before = renderer.render(clip.frames[0]);
        CHECK((renderer.changed() == Area{.right = before.width(), .bottom = before.height()}));
        (void)renderer.render(clip.frames[0]);
        CHECK(!clip.view.showsPointer || clip.frames[0].pointer.shape || renderer.changed().empty());  // the same once more
        for (int i = 0; i < 30; ++i) {
            const std::uint32_t shown = random.below(10);  // in any order
            const Image& now = renderer.render(clip.frames[shown]);
            const Area changed = renderer.changed();
            CHECK(changed.empty() || (changed.right <= now.width() && changed.bottom <= now.height()));
            bool isRight = true;
            for (std::uint32_t y = 0; y < now.height(); ++y) {
                for (std::uint32_t x = 0; x < now.width(); ++x) {
                    const bool isIn = x >= changed.left && x < changed.right && y >= changed.top && y < changed.bottom;
                    isRight = isRight && (isIn || colorAt(now, x, y) == colorAt(before, x, y));
                    looked += isIn ? 1 : 0;
                    ++all;
                }
            }
            CHECK(isRight);
            CHECK(sameColors(now, FrameRenderer(clip).render(clip.frames[shown])));
            before = now;
        }
    }
    CHECK(looked < all * 9 / 10);
}

std::vector<snip::marks::MarkId> idsOf(const Clip& clip) {
    std::vector<snip::marks::MarkId> ids;
    for (const snip::recorder::ClipMark& each : clip.marks) {
        ids.push_back(each.mark.id);
    }
    return ids;
}

void laysMarksOver() {
    const Recording recording(5);
    Clip clip = recording.clip;
    const std::vector<FrameRange> some{{.first = 1, .count = 2}, {.first = 4}};
    const FrameRange every{.first = 0, .count = 5};
    clip.addMark(markAt(1, {-5, -5, 10, 10}, 0xFF0000AA), some);
    clip.addMark(markAt(2, {0, 0, 4, 4}, 0xFF0000BB), std::span(&every, 1));
    CHECK(clip.framesWith(1) == some && clip.framesWith(2) == std::vector{every} && clip.lastMark() == 2);
    CHECK(clip.frames[1].marks == clip.frames[4].marks && clip.frames[0].marks == clip.frames[3].marks);  // they share it
    CHECK(colorAt(recording.shown(clip, 0), 0) == 0xBB && colorAt(recording.shown(clip, 1), 5, 5) == 0xAA && colorAt(recording.shown(clip, 0), 5, 5) == 1);

    clip.bringToFront(1);
    CHECK((idsOf(clip) == std::vector<snip::marks::MarkId>{2, 1}) && colorAt(recording.shown(clip, 1), 0) == 0xAA);
    clip.sendToBack(1);
    CHECK(colorAt(recording.shown(clip, 1), 0) == 0xBB);
    clip.changeMark(markAt(2, {50, 50, 60, 60}, 0xFF0000CC));
    CHECK(colorAt(recording.shown(clip, 1), 0) == 0xAA && colorAt(recording.shown(clip, 0), 55, 55) == 0xCC);
    clip.changeMark(markAt(9, {0, 0, 4, 4}, 0xFF0000DD));  // there is none
    CHECK(clip.marks.size() == 2);

    // It goes along with its frames, wherever they go. The crop only leaves less of it in view.
    clip.remove({.first = 0});
    CHECK(clip.framesWith(1).front().first == 0);
    clip.view.cropTo({.left = 8, .top = 8, .right = 58, .bottom = 58});
    CHECK(colorAt(recording.shown(clip, 0), 0) == 0xAA && colorAt(recording.shown(clip, 0), 2, 2) == 2 && colorAt(recording.shown(clip, 0), 49, 49) == 0xCC);

    const std::vector<ClipFrame> copied(clip.frames.begin(), clip.frames.begin() + 1);
    clip.removeMark(1);
    CHECK(clip.marks.size() == 1 && clip.framesWith(1).empty());
    clip.insert(0, copied);  // from before
    CHECK(colorAt(recording.shown(clip, 0), 0) == 2 && clip.lastMark() == 2);
    clip.showMark(2, {});
    CHECK(clip.framesWith(2).empty() && !clip.frames[2].marks);
    const FrameRange tooFar{.first = 5};
    CHECK(throws<std::invalid_argument>([&] { clip.showMark(2, std::span(&tooFar, 1)); }));
}

// Two frames that differ only in what lies over them are two all the same.
void countsMarksAsChanges() {
    Clip clip;
    clip.store = std::make_shared<PictureStore>(Width, Height);
    const auto picture = std::make_shared<const StoredPicture>(clip.store->add(plain(Width, Height, 7)));
    clip.frames.assign(4, {.picture = picture, .pointer = {}, .delay = Hundredths{5}});
    clip.view.crop = clip.store->area();
    const FrameRange last{.first = 2, .count = 2};
    clip.addMark(markAt(1, {0, 0, 4, 4}, 0xFFFF0000), std::span(&last, 1));
    Clip hidden = clip;
    const FrameRange every{.first = 0, .count = 4};
    CHECK((hidden.hide(std::span(&every, 1), 0, {.left = 50, .top = 50, .right = 60, .bottom = 60}, {.chance = 1, .color = 0}) == std::vector<std::size_t>{0, 2}));
    CHECK((clip.removeUnchanged() == std::vector<std::size_t>{0, 2}) && clip.frames[1].delay == Hundredths{10});
}

void hidesWhatStaysTheSame() {
    const Image before = plain(4, 4, 0x101010);
    Image image = before;
    setColor(image, 5, 0x202020);
    snip::recorder::hideUnchanged(image, before, 0x00B140);
    CHECK(sameColors(image, paint(4, 4, [](std::uint32_t x, std::uint32_t y) -> Rgb {
        return x == 1 && y == 1 ? 0x202020 : 0x00B140;
    })));
}

void undoesEverything() {
    Recording recording(6);
    EditHistory history(recording.clip);
    CHECK(!history.canUndo() && !history.canRedo());
    history.undo();
    history.redo();
    CHECK(history.now() == recording.clip);

    std::vector<Clip> steps{recording.clip};
    const auto edit = [&](auto&& change) {
        Clip clip = history.now();
        change(clip);
        history.change(clip);
        steps.push_back(clip);
    };
    Mask mask(Width, Height);
    mask.paint({5, 5}, {30, 30}, 9);
    edit([&](Clip& clip) { clip.freeze({.first = 3, .count = 2}, mask); });
    edit([](Clip& clip) { clip.remove({.first = 0}); });
    edit([](Clip& clip) { clip.view.scaleTo(75); });
    edit([](Clip& clip) { clip.view.crop.right = 50; });
    edit([](Clip& clip) { clip.view.showsPointer = false; });
    edit([](Clip& clip) { clip.setDelay({.first = 0, .count = 5}, Hundredths{10}); });
    edit([](Clip& clip) { clip.removeEveryOther(); });
    edit([](Clip& clip) { clip.playsBackAndForth = true; });
    history.change(history.now());  // no step

    for (std::size_t i = steps.size(); i-- > 0;) {
        CHECK(history.now() == steps[i]);
        CHECK(history.canUndo() == (i > 0));
        history.undo();
    }
    for (std::size_t i = 0; i < 3; ++i) {
        CHECK(history.now() == steps[i]);
        history.redo();
    }
    CHECK(history.now() == steps[3] && history.canRedo());
    edit([](Clip& clip) { clip.remove({.first = 1}); });
    CHECK(!history.canRedo());
    history.undo();
    CHECK(history.now() == steps[3]);
}

}  // namespace

int main() {
    removesAndTrims();
    keepsTheSpeedWithoutEveryOther();
    changesDelays();
    changesItsSpeed();
    limitsItsRate();
    remembersItsSpeed();
    addsAndTurnsFrames();
    leavesOutWhatDoesNotMove();
    playsBack();
    freezesAPart();
    showsCropPointerAndSize();
    sizesTheGif();
    rendersInAnyOrder();
    saysWhereAPictureDiffers();
    laysMarksOver();
    countsMarksAsChanges();
    hidesWhatStaysTheSame();
    undoesEverything();
    return checkResult();
}

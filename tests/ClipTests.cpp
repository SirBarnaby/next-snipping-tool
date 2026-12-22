#include "Check.h"
#include "GifSamples.h"
#include "recorder/Clip.h"
#include "recorder/EditHistory.h"
#include "recorder/FrameRenderer.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <vector>

using namespace snip::test;
using snip::Image;
using snip::recorder::Clip;
using snip::recorder::EditHistory;
using snip::recorder::FrameRange;
using snip::recorder::FrameRenderer;
using snip::recorder::HeapBlocks;
using snip::recorder::Mask;
using snip::recorder::PictureStore;
using snip::recorder::PointerShape;
using snip::recorder::StoredPicture;
using snip::recorder::View;

namespace {

constexpr std::uint32_t Width = 100;
constexpr std::uint32_t Height = 80;

// A recording in which each frame has its own plain color: 1, 2, 3 and so on. Frame i shows
// for i + 2 hundredths.
struct Recording {
    explicit Recording(std::uint32_t frames)
        : store(Width, Height, std::make_unique<HeapBlocks>()) {
        for (std::uint32_t i = 0; i < frames; ++i) {
            clip.frames.push_back(
                {.picture = std::make_shared<const StoredPicture>(store.add(plain(Width, Height, i + 1))),
                 .pointer = {},
                 .delay = Hundredths{static_cast<int>(i) + 2}});
        }
        clip.view.crop = {.left = 0, .top = 0, .right = Width, .bottom = Height};
    }

    [[nodiscard]] Image shown(const Clip& edited, std::size_t frame) const {
        return FrameRenderer(store, edited.view).render(edited.frames[frame]);
    }
    [[nodiscard]] std::vector<Rgb> colors(const Clip& edited) const {
        std::vector<Rgb> colors;
        for (std::size_t i = 0; i < edited.frames.size(); ++i) {
            colors.push_back(colorAt(shown(edited, i), 0));
        }
        return colors;
    }

    PictureStore store;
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
    clip.freeze({.first = 2, .count = 2}, mask, recording.store);
    CHECK(sameColors(recording.shown(clip, 1), plain(Width, Height, 2)));
    CHECK(sameColors(recording.shown(clip, 2), expected(3, 2)));
    CHECK(sameColors(recording.shown(clip, 3), expected(4, 2)));
    CHECK(sameColors(recording.shown(clip, 4), plain(Width, Height, 5)));

    clip.freeze({.first = 4}, mask, recording.store);  // on top of what is already frozen
    CHECK(sameColors(recording.shown(clip, 4), expected(5, 2)));

    Clip fromStart = recording.clip;
    fromStart.freeze({.first = 0, .count = 3}, mask, recording.store);
    CHECK(sameColors(recording.shown(fromStart, 0), plain(Width, Height, 1)));
    CHECK(sameColors(recording.shown(fromStart, 2), expected(3, 1)));
    CHECK(sameColors(recording.shown(recording.clip, 2), plain(Width, Height, 3)));
}

void showsCropPointerAndSize() {
    Random random(3);
    const Image picture = paint(Width, Height, [&](auto, auto) { return random.color(); });
    PictureStore store(Width, Height, std::make_unique<HeapBlocks>());
    const std::vector<std::byte> white(std::size_t{3} * 3 * 4, std::byte{0xFF});
    const auto shape = std::make_shared<const PointerShape>(PointerShape::fromColor(3, 3, white, 12));
    Clip clip;
    clip.frames.push_back({.picture = std::make_shared<const StoredPicture>(store.add(picture)),
                           .pointer = {.shape = shape, .left = 20, .top = 9}});
    clip.view.crop = {.left = 10, .top = 10, .right = 70, .bottom = 50};

    const auto expected = [&](bool withPointer) {
        return paint(60, 40, [&](std::uint32_t x, std::uint32_t y) {
            const bool covered = withPointer && x >= 10 && x < 13 && y < 2;
            return covered ? 0xFFFFFF : colorAt(picture, std::size_t{y + 10} * Width + x + 10);
        });
    };
    CHECK(sameColors(FrameRenderer(store, clip.view).render(clip.frames[0]), expected(true)));
    clip.view.showsPointer = false;
    CHECK(sameColors(FrameRenderer(store, clip.view).render(clip.frames[0]), expected(false)));

    clip.view.percent = 50;
    CHECK(clip.view.width() == 30 && clip.view.height() == 20);
    const Image half = FrameRenderer(store, clip.view).render(clip.frames[0]);
    CHECK(half.width() == 30 && half.height() == 20);
    clip.view.crop = {.left = 3, .top = 3, .right = 4, .bottom = 4};
    clip.view.percent = 25;
    CHECK(clip.view.width() == 1 && clip.view.height() == 1);
    CHECK(colorAt(FrameRenderer(store, clip.view).render(clip.frames[0]), 0) ==
          colorAt(picture, 3 * Width + 3));
}

// Frames in any order must look the same as each frame on its own.
void rendersInAnyOrder() {
    Random random(4);
    Recording recording(6);
    const std::vector<std::byte> white(std::size_t{5} * 5 * 4, std::byte{0xFF});
    const auto shape = std::make_shared<const PointerShape>(PointerShape::fromColor(5, 5, white, 20));
    for (std::size_t i = 0; i < 6; i += 2) {
        recording.clip.frames[i].pointer = {.shape = shape, .left = static_cast<int>(i) * 9, .top = 7};
    }
    FrameRenderer renderer(recording.store, recording.clip.view);
    for (int i = 0; i < 40; ++i) {
        const std::size_t frame = random.below(6);
        CHECK(sameColors(renderer.render(recording.clip.frames[frame]),
                         recording.shown(recording.clip, frame)));
    }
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
    edit([&](Clip& clip) { clip.freeze({.first = 3, .count = 2}, mask, recording.store); });
    edit([](Clip& clip) { clip.remove({.first = 0}); });
    edit([](Clip& clip) { clip.view.percent = 75; });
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
    playsBack();
    freezesAPart();
    showsCropPointerAndSize();
    rendersInAnyOrder();
    hidesWhatStaysTheSame();
    undoesEverything();
    return checkResult();
}

// What is hidden in a GIF must not be found again: not in its pictures, its colors, its size or its times.

#include "Check.h"
#include "GifReader.h"
#include "GifSamples.h"
#include "core/Blur.h"
#include "recorder/Clip.h"
#include "recorder/ClipWriter.h"
#include "recorder/EditHistory.h"
#include "recorder/FrameRenderer.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <stdexcept>
#include <vector>

using namespace snip::test;
using namespace snip::recorder;
using snip::Image;

namespace {

constexpr std::uint32_t Width = 200;
constexpr std::uint32_t Height = 150;
constexpr Area Secret{40, 30, 130, 90};  // across several tiles
constexpr std::uint64_t Chance = 77;

// One look at the screen: what surrounds the secret, the secret itself, and the pointer.
struct Look {
    int start = 0;
    int around = 0;
    int secret = 0;
    int pointerLeft = -1000;
    int pointerTop = 0;
};

Clip recorded(const std::vector<Look>& looks, int end) {
    Clip clip;
    clip.store = std::make_shared<PictureStore>(Width, Height);
    clip.view.crop = clip.store->area();
    const auto pointer = whiteSquare(6);
    for (std::size_t i = 0; i < looks.size(); ++i) {
        const Look& look = looks[i];
        Random random(static_cast<std::uint32_t>(look.secret) + 1);
        const Image image = paint(Width, Height, [&](std::uint32_t x, std::uint32_t y) -> Rgb {
            const bool isSecret = x >= Secret.left && x < Secret.right && y >= Secret.top && y < Secret.bottom;
            return isSecret ? random.color() : (x + static_cast<std::uint32_t>(look.around) * 9) % 200 * 0x10203 + y % 40;
        });
        clip.frames.push_back({.picture = std::make_shared<const StoredPicture>(clip.store->add(image)),
                               .pointer = look.pointerLeft < -900 ? PointerPlace{} : PointerPlace{.shape = pointer, .left = look.pointerLeft, .top = look.pointerTop},
                               .delay = Hundredths{(i + 1 < looks.size() ? looks[i + 1].start : end) - look.start}});
    }
    return clip;
}

// The same surroundings at the same times, and the pointer goes in and out at the same moments.
Clip oneSecret() {
    return recorded({{0, 1, 1, 5, 5}, {10, 1, 2, 5, 5}, {14, 1, 3, 50, 40}, {19, 1, 4, 60, 41}, {31, 2, 4, 61, 41}, {40, 2, 4, 160, 100}, {52, 2, 5, 160, 100}}, 70);
}
Clip anotherSecret() {
    return recorded({{0, 1, 11, 5, 5}, {14, 1, 11, 100, 70}, {31, 2, 11, 100, 70}, {33, 2, 12, 90, 71}, {36, 2, 13, 41, 80}, {40, 2, 13, 160, 100}}, 70);
}

std::vector<std::byte> gifOf(const Clip& clip) {
    MemorySink sink;
    gif::EncodingThreads threads(2);
    CHECK(writeGif(clip, sink, threads, {}).has_value());
    return sink.file;
}
FrameRange allOf(const Clip& clip) { return {.first = 0, .count = clip.frames.size()}; }
void hideAll(Clip& clip, const Area& area = Secret, std::size_t shown = 0) {
    const FrameRange all = allOf(clip);
    (void)clip.hide(std::span(&all, 1), shown, area, {.chance = Chance});
}
Image shownIn(const Clip& clip, std::size_t frame) { return FrameRenderer(clip).render(clip.frames[frame]); }

void leavesNoTrace() {
    Clip one = oneSecret();
    Clip other = anotherSecret();
    CHECK(gifOf(one) != gifOf(other) && !one.hides);
    hideAll(one);
    hideAll(other);
    CHECK(one.hides && other.hides);
    // What is left: the start, the pointer that goes in, the change around it, and the pointer that comes out.
    CHECK(one.frames.size() == 4 && other.frames.size() == 4);
    CHECK(one.length() == Hundredths{70} && other.length() == Hundredths{70});
    for (std::size_t i = 0; i < std::min(one.frames.size(), other.frames.size()); ++i) {
        CHECK(one.frames[i].delay == other.frames[i].delay);
    }
    CHECK(gifOf(one) == gifOf(other));

    // Whatever is done to it afterwards.
    const std::vector<std::function<void(Clip&)>> edits{
        [](Clip& clip) { clip.view.scaleTo(50); },
        [](Clip& clip) { clip.view.crop = {30, 20, 101, 71}; },
        [](Clip& clip) { clip.view.showsPointer = false; },
        [](Clip& clip) { clip.changeSpeed(200); },
        [](Clip& clip) { clip.playsBackAndForth = true; },
        [](Clip& clip) {
            Mask mask(Width, Height);
            mask.paint({20, 60}, {150, 60}, 30);
            clip.freezeAll(clip.frames.size() - 1, mask);
        }};
    for (const auto& edit : edits) {
        Clip a = one;
        Clip b = other;
        edit(a);
        edit(b);
        CHECK(gifOf(a) == gifOf(b) && gifOf(a) != gifOf(one));
    }
}

void showsTheSamePlaceInAllFrames() {
    Clip clip = oneSecret();
    const Clip before = clip;
    const FrameRange all = allOf(clip);
    const auto stayed = clip.hide(std::span(&all, 1), 5, Secret, {.chance = Chance});
    CHECK((stayed == std::vector<std::size_t>{0, 2, 4, 5}));
    const snip::Rect place = asRect(Secret);
    Clip bare{.store = before.store, .frames = before.frames, .view = before.view};
    bare.view.showsPointer = false;
    const Image expected = snip::blurred(shownIn(bare, 5),
                                         {.area = place, .chance = Chance}, std::span(&place, 1));
    for (std::size_t i = 0; i < clip.frames.size(); ++i) {
        const Image now = shownIn(clip, i);
        const Image was = shownIn(before, stayed[i]);
        for (std::uint32_t y = 0; y < Height; ++y) {
            for (std::uint32_t x = 0; x < Width; ++x) {
                const bool isHidden = x >= Secret.left && x < Secret.right && y >= Secret.top && y < Secret.bottom;
                const Rgb wanted = isHidden ? colorAt(expected, std::size_t{y - Secret.top} * Secret.width() + x - Secret.left)
                                            : colorAt(was, std::size_t{y} * Width + x);
                const bool wasPointer = !isHidden && i > 0 && i < 3;  // it lay over the edge, and has gone
                CHECK(wasPointer || colorAt(now, std::size_t{y} * Width + x) == wanted);
            }
        }
    }
}

// Some frames only. A stroke of Freeze after that takes what can be seen, and nothing from below.
void hidesInSomeFrames() {
    Clip clip = recorded({{0, 1, 1}, {10, 2, 2}, {20, 3, 3}, {30, 4, 4}, {40, 5, 5}}, 50);
    const Clip before = clip;
    const std::array some{FrameRange{.first = 1, .count = 2}, FrameRange{.first = 4}};
    const auto stayed = clip.hide(some, 1, Secret, {.chance = Chance});
    CHECK((stayed == std::vector<std::size_t>{0, 1, 2, 3, 4}));
    const std::size_t inside = std::size_t{50} * Width + 80;
    for (const std::size_t i : {0U, 3U}) {
        CHECK(sameColors(shownIn(clip, i), shownIn(before, i)));
    }
    const Rgb blurry = colorAt(shownIn(clip, 1), inside);
    CHECK(colorAt(shownIn(clip, 2), inside) == blurry && colorAt(shownIn(clip, 4), inside) == blurry);
    Mask mask(Width, Height);
    mask.fill(Secret);
    clip.freeze({.first = 3}, mask);  // as it was in the frame before
    CHECK(colorAt(shownIn(clip, 3), inside) == blurry);
}

void hidesAnyPlace() {
    const Clip before = oneSecret();
    for (const Area& area : {Area{150, 100, 1000, 1000}, Area{0, 0, Width, Height}, Area{70, 70, 71, 71}, Area{0, 0, 1, Height}}) {
        Clip clip = before;
        hideAll(clip, area);
        CHECK(clip.hides && clip.length() == before.length());
        CHECK(!sameColors(shownIn(clip, 0), shownIn(before, 0)) || area.width() == 1);
    }
    // All of it: one picture that says nothing, and gray, since nothing is around it.
    Clip all = before;
    hideAll(all, {0, 0, Width, Height});
    CHECK(all.frames.size() == 1 && all.frames[0].delay == Hundredths{70} && !all.frames[0].pointer.shape);

    Clip nothing = before;
    hideAll(nothing, {500, 500, 600, 600});
    CHECK(nothing == before);
    const std::array wrong{FrameRange{.first = 5, .count = 9}};
    CHECK(throws<std::invalid_argument>([&] { (void)nothing.hide(wrong, 0, Secret, {.chance = Chance}); }));
}

// What was cropped away must not lend its colors either.
void looksOnlyAtWhatIsInTheCrop() {
    const auto cropped = [](int around) {
        Clip clip = recorded({{0, 1, 1}, {10, 1, 2}}, 20);
        // Beside the crop, right where the ring around the place would look.
        const Image strange = paint(20, Height, [around](auto, auto) { return around != 0 ? 0xFF00FFU : 0x00FF00U; });
        for (ClipFrame& frame : clip.frames) {
            frame.picture = std::make_shared<const StoredPicture>(clip.store->paint(*frame.picture, {130, 0, 150, Height}, strange));
        }
        clip.view.crop = {10, 10, 130, 120};
        hideAll(clip, {90, 40, 150, 80});
        return clip;
    };
    const Clip one = cropped(0);
    const Clip other = cropped(1);
    CHECK(gifOf(one) == gifOf(other));
    CHECK(colorAt(shownIn(one, 0), std::size_t{40} * 120 + 119) != 0x00FF00);
}

void canBeUndone() {
    const Clip before = oneSecret();
    EditHistory history(before);
    Clip hidden = before;
    hideAll(hidden);
    history.change(hidden);
    CHECK(history.now().hides && history.now().frames.size() == 4);
    history.undo();
    CHECK(history.now() == before && !history.now().hides && sameColors(shownIn(history.now(), 3), shownIn(before, 3)));
    history.redo();
    CHECK(history.now() == hidden);
}

}  // namespace

int main() {
    leavesNoTrace();
    showsTheSamePlaceInAllFrames();
    hidesInSomeFrames();
    hidesAnyPlace();
    looksOnlyAtWhatIsInTheCrop();
    canBeUndone();
    return checkResult();
}

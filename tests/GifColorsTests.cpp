#include "Check.h"
#include "GifReader.h"
#include "GifSamples.h"
#include "recorder/ClipWriter.h"
#include "recorder/FrameRenderer.h"
#include "recorder/Tone.h"
#include "recorder/gif/OneFrame.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <numeric>
#include <set>
#include <vector>

// What a person can choose about the colors of a GIF.

using namespace snip::test;
using snip::Image;
using snip::recorder::AllColors;
using snip::recorder::Clip;
using snip::recorder::ColorChoice;
using snip::recorder::ColorMode;
using snip::recorder::Dithering;
using snip::recorder::FrameRenderer;
using snip::recorder::PictureStore;
using snip::recorder::StoredPicture;
using snip::recorder::Tone;
using snip::recorder::WrittenGif;
using snip::recorder::gif::ColorCounter;
using snip::recorder::gif::EncodingThreads;

namespace {

constexpr std::uint32_t Width = 160;
constexpr std::uint32_t Height = 90;

// A sky with a square that moves over it, and in the second half all the colors are others.
Image sky(std::uint32_t frame) {
    return paint(Width, Height, [frame](std::uint32_t x, std::uint32_t y) -> Rgb {
        if (x >= frame * 9 && x < frame * 9 + 20 && y >= 30 && y < 50) {
            return 0xFF2010;
        }
        const Rgb light = 80 + y + x / 4;
        return frame < 6 ? (light / 2) << 16 | light << 8 | 200 : light << 16 | (light / 3) << 8 | 40;
    });
}

Clip clipOf(const std::vector<Image>& pictures) {
    Clip clip;
    clip.store = std::make_shared<PictureStore>(pictures.front().width(), pictures.front().height());
    for (const Image& picture : pictures) {
        clip.frames.push_back({.picture = std::make_shared<const StoredPicture>(clip.store->add(picture)), .pointer = {}, .delay = Hundredths{4}});
    }
    clip.view.crop = clip.store->area();
    return clip;
}

Clip skies(const ColorChoice& colors) {
    std::vector<Image> pictures;
    for (std::uint32_t i = 0; i < 12; ++i) {
        pictures.push_back(sky(i));
    }
    Clip clip = clipOf(pictures);
    clip.view.colors = colors;
    return clip;
}

struct Written {
    std::vector<std::byte> file;
    WrittenGif about;
    Gif gif;
};

Written write(const Clip& clip, AllColors* known = nullptr) {
    MemorySink sink;
    EncodingThreads threads(3);
    const auto about = writeGif(clip, sink, threads, {}, known);
    CHECK(about.has_value());
    Gif gif = readGif(sink.file);
    return {.file = std::move(sink.file), .about = about.value_or(WrittenGif{}), .gif = std::move(gif)};
}

std::set<Rgb> colorsIn(const Image& image) {
    std::set<Rgb> colors;
    for (std::size_t pixel = 0; pixel < pixelCount(image); ++pixel) {
        colors.insert(colorAt(image, pixel));
    }
    return colors;
}

std::set<Rgb> colorsIn(const Gif& gif) {
    std::set<Rgb> colors;
    for (const GifFrame& frame : gif.frames) {
        colors.merge(colorsIn(frame.picture));
    }
    return colors;
}

bool isGray(Rgb color) { return (color & 0xFF) == (color >> 8 & 0xFF) && (color & 0xFF) == color >> 16; }

// Whether a frame has a table of its own.
bool hasOwnTables(const Gif& gif) {
    return std::ranges::any_of(gif.frames, [](const GifFrame& frame) { return frame.ownColors.has_value(); });
}

// How far the picture is off on average, in steps of a channel.
double averageError(const Image& a, const Image& b) {
    double sum = 0;
    for (std::size_t pixel = 0; pixel < pixelCount(a); ++pixel) {
        for (const unsigned shift : {0U, 8U, 16U}) {
            sum += std::abs(static_cast<double>(colorAt(a, pixel) >> shift & 0xFF) - static_cast<double>(colorAt(b, pixel) >> shift & 0xFF));
        }
    }
    return sum / static_cast<double>(pixelCount(a) * 3);
}

// The same place on average, in blocks: dithering keeps that, although each pixel is off.
Image blurry(const Image& image) {
    constexpr std::uint32_t Side = 8;
    return paint(image.width() / Side, image.height() / Side, [&](std::uint32_t left, std::uint32_t top) {
        Rgb result = 0;
        for (const unsigned shift : {0U, 8U, 16U}) {
            Rgb sum = 0;
            for (std::uint32_t y = 0; y < Side; ++y) {
                for (std::uint32_t x = 0; x < Side; ++x) {
                    sum += colorAt(image, left * Side + x, top * Side + y) >> shift & 0xFF;
                }
            }
            result |= sum / (Side * Side) << shift;
        }
        return result;
    });
}

void givesEachFrameItsColors() {
    const Written usual = write(skies({}));
    CHECK(hasOwnTables(usual.gif));
    CHECK(averageError(usual.gif.frames.back().picture, sky(11)) < 2);
}

void makesOneTableForAll() {
    const Written written = write(skies({.mode = ColorMode::AllFrames}));
    CHECK(!hasOwnTables(written.gif) && written.gif.sharedColors == 256U);
    CHECK(colorsIn(written.gif).size() > 100 && colorsIn(written.gif).size() <= 255);
    // Both halves of the clip have got their share.
    CHECK(averageError(written.gif.frames.front().picture, sky(0)) < 4);
    CHECK(averageError(written.gif.frames.back().picture, sky(11)) < 4);
    // The red square is there only now and then, but it is large enough.
    CHECK(averageError(blurry(written.gif.frames[3].picture), blurry(sky(3))) < 4);
}

// The colors from the last time are used again only where they are the right ones.
void remembersTheColorsOfAll() {
    AllColors known;
    Clip clip = skies({.mode = ColorMode::AllFrames});
    const auto isRight = [&] { return write(clip, &known).file == write(clip).file; };
    CHECK(isRight());
    clip.frames[2].delay = Hundredths{30};
    clip.view.colors.most = 32;
    CHECK(isRight());
    clip.view.colors.saturation = -60;
    CHECK(isRight());
    clip.frames.erase(clip.frames.begin() + 6, clip.frames.end());
    CHECK(isRight());
    clip.view.crop.right = 40;
    CHECK(isRight());
}

void hasTheSameColorsInEveryGif() {
    const Written one = write(skies({.mode = ColorMode::Fixed}));
    const Written other = write(clipOf({sky(9)}));
    Clip third = clipOf({plain(40, 30, 0x123456)});
    third.view.colors.mode = ColorMode::Fixed;
    CHECK(!hasOwnTables(one.gif) && !hasOwnTables(other.gif));
    CHECK(one.about.palette->fixed && one.about.palette->fixed->colors().size() == 251);
    CHECK(std::ranges::equal(one.about.palette->fixed->colors(), write(third).about.palette->fixed->colors()));
    CHECK(averageError(blurry(one.gif.frames.back().picture), blurry(sky(11))) < 6);
}

void leavesOnlyGray() {
    const Written written = write(skies({.mode = ColorMode::Grayscale}));
    CHECK(std::ranges::all_of(colorsIn(written.gif), isGray));
    CHECK(colorsIn(written.gif).size() > 60 && averageError(written.gif.frames[0].picture, FrameRenderer(skies({.mode = ColorMode::Grayscale})).render(skies({}).frames[0])) < 1);
    // White and black stay what they are, and green looks brighter than blue.
    const Tone gray({.mode = ColorMode::Grayscale});
    CHECK(gray.of(0xFFFFFF) == 0xFFFFFF && gray.of(0) == 0 && (gray.of(0x00FF00) & 0xFF) > (gray.of(0x0000FF) & 0xFF));
}

void leavesOnlyBlackAndWhite() {
    for (const Dithering dithering : {Dithering::None, Dithering::Pattern, Dithering::Diffusion}) {
        const Written written = write(skies({.mode = ColorMode::Monochrome, .dithering = dithering, .amount = 100}));
        CHECK((colorsIn(written.gif) == std::set<Rgb>{0x000000, 0xFFFFFF}));
        CHECK(!hasOwnTables(written.gif) && written.gif.sharedColors == 4U);
        if (dithering != Dithering::None) {
            FrameRenderer renderer(skies({.mode = ColorMode::Monochrome}));
            const Clip clip = skies({.mode = ColorMode::Monochrome});
            const Image gray = FrameRenderer(clip).render(clip.frames[0]);
            CHECK(averageError(blurry(written.gif.frames[0].picture), blurry(gray)) < 12);
        }
    }
}

void neverUsesMoreColorsThanItMay() {
    for (const ColorMode mode : {ColorMode::EachFrame, ColorMode::AllFrames, ColorMode::Grayscale}) {
        for (const std::uint32_t most : {2U, 3U, 5U, 8U, 16U, 64U, 128U, 256U}) {
            const Written written = write(skies({.mode = mode, .most = most}));
            CHECK(colorsIn(written.gif.frames.front().picture).size() <= most);
            CHECK(colorsIn(written.gif.frames.front().picture).size() >= (mode == ColorMode::Grayscale ? 2 : std::min(most, 8U) / 2));
            // As many bits as the number says, although one value is needed for what doesn't change.
            CHECK(most < 8 || written.gif.sharedColors <= most);
            for (const GifFrame& frame : written.gif.frames) {
                CHECK(most < 8 || frame.ownColors.value_or(0) <= most);
            }
        }
    }
}

void takesLessRoomWithFewerColors() {
    std::size_t before = SIZE_MAX;
    for (const std::uint32_t most : {256U, 64U, 16U, 4U}) {
        const std::size_t size = write(skies({.most = most, .dithering = Dithering::None})).file.size();
        CHECK(size < before);
        before = size;
    }
}

void dithersAsWished() {
    const auto errorOf = [](const ColorChoice& colors) {
        const Image shown = write(skies(colors)).gif.frames.front().picture;
        return averageError(blurry(shown), blurry(sky(0)));
    };
    for (const std::uint32_t most : {8U, 16U}) {
        const double plainly = errorOf({.most = most, .dithering = Dithering::None});
        CHECK(errorOf({.most = most, .dithering = Dithering::Pattern, .amount = 100}) < plainly);
        CHECK(errorOf({.most = most, .dithering = Dithering::Diffusion, .amount = 100}) < plainly);
    }
    // Nothing of it is the same as none.
    for (const Dithering dithering : {Dithering::Pattern, Dithering::Diffusion}) {
        CHECK(write(skies({.most = 16, .dithering = dithering, .amount = 0})).file == write(skies({.most = 16, .dithering = Dithering::None})).file);
    }
}

// Otherwise a GIF would grow by all the noise in a video.
void ignoresSmallChanges() {
    Random random(12);
    std::vector<Image> pictures;
    for (int i = 0; i < 8; ++i) {
        pictures.push_back(paint(Width, Height, [&](std::uint32_t x, std::uint32_t y) -> Rgb {
            const Rgb noise = random.below(4);
            return i >= 4 && x < 30 ? 0x00FF00 : (100 + noise + y / 9 * 10) * 0x010101;
        }));
    }
    Clip clip = clipOf(pictures);
    const Written all = write(clip);
    clip.view.colors.ignored = 4;
    const Written calm = write(clip);
    CHECK(calm.file.size() * 3 < all.file.size());
    CHECK(sameColors(calm.gif.frames[1].picture, calm.gif.frames[2].picture));
    // What is really new comes through, and nothing is off by more than was asked for.
    for (std::size_t i = 0; i < calm.gif.frames.size(); ++i) {
        CHECK(largestStep(calm.gif.frames[i].picture, pictures[i]) <= 4);
    }
    // It never adds up, however slowly something changes.
    std::vector<Image> slow;
    for (std::uint32_t i = 0; i < 60; ++i) {
        slow.push_back(plain(20, 20, (i * 2) * 0x010101));
    }
    Clip fading = clipOf(slow);
    fading.view.colors.ignored = 5;
    const Written faded = write(fading);
    CHECK(largestStep(faded.gif.frames.back().picture, slow.back()) <= 5);
}

void changesTheTone() {
    const Image picture = sky(3);
    const auto toned = [&](const ColorChoice& colors) {
        const Tone tone(colors);
        CHECK(!tone.isNeutral());
        Image result = plain(Width, Height, 0x00FF00);
        const snip::recorder::Area part{.left = 10, .top = 5, .right = 150, .bottom = 80};
        tone.apply(picture, result, part);
        CHECK(colorAt(result, 9, 5) == 0x00FF00 && colorAt(result, 150, 79) == 0x00FF00 && colorAt(result, 10, 80) == 0x00FF00);
        for (const std::uint32_t x : {10U, 77U, 149U}) {
            CHECK(colorAt(result, x, 40) == tone.of(colorAt(picture, x, 40)));
        }
        return tone;
    };
    CHECK(Tone(ColorChoice{}).isNeutral() && Tone(ColorChoice{.mode = ColorMode::Fixed}).isNeutral());
    CHECK(toned({.brightness = 50}).of(0x404040) == 0x808080);
    CHECK(toned({.brightness = -50}).of(0x808080) == 0x404040);
    CHECK(toned({.contrast = 100}).of(0x707070) < 0x202020 && toned({.contrast = 100}).of(0x909090) > 0xD0D0D0);
    CHECK(isGray(toned({.contrast = -100}).of(0x000000)) && toned({.contrast = -100}).of(0x000000) > 0x606060);
    CHECK(isGray(toned({.saturation = -100}).of(0x3366CC)));
    const Rgb strong = toned({.saturation = 60}).of(0x5060A0);
    CHECK((strong & 0xFF) > 0xA0 && strong >> 16 < 0x50);
    CHECK(toned({.saturation = 60}).of(0x777777) == 0x777777);
    // A third of a turn makes red green and green blue, as bright as they were. The other way round goes back
    const auto brightness = [](Rgb color) { return ((color >> 16) * 77 + (color >> 8 & 0xFF) * 150 + (color & 0xFF) * 29) / 256; };
    const Tone third = toned({.hue = 120});
    for (const Rgb color : {0xA06060U, 0x60A060U, 0x6060A0U, 0x8899AAU}) {
        const Rgb turned = third.of(color);
        CHECK(brightness(turned) + 2 > brightness(color) && brightness(turned) < brightness(color) + 2);
        const Rgb back = toned({.hue = -120}).of(turned);
        for (const int shift : {0, 8, 16}) {
            CHECK(std::abs(static_cast<int>(back >> shift & 0xFF) - static_cast<int>(color >> shift & 0xFF)) < 3);
        }
    }
    const Rgb green = third.of(0xA06060);
    CHECK((green >> 8 & 0xFF) > (green >> 16) && (green >> 8 & 0xFF) > (green & 0xFF));
    CHECK(third.of(0x777777) == 0x777777 && toned({.hue = 180}).of(0xFFFFFF) == 0xFFFFFF);
    CHECK(isGray(toned({.mode = ColorMode::Grayscale, .hue = 90}).of(0x3366CC)));
}

// Only what is new is made anew, and it must not be changed twice.
void changesTheToneOfEveryFrameOnce() {
    for (const std::uint32_t percent : {100U, 50U}) {
        Clip clip = skies({.brightness = 20, .contrast = 30, .saturation = -40, .hue = 25});
        clip.view.scaleTo(percent);
        FrameRenderer renderer(clip);
        for (const auto& frame : clip.frames) {
            CHECK(sameColors(renderer.render(frame), FrameRenderer(clip).render(frame)));
        }
        const Image asRecorded = FrameRenderer(skies({})).render(clip.frames[4]);
        if (percent == 100) {
            CHECK(colorAt(renderer.render(clip.frames[4]), 70, 70) == Tone(clip.view.colors).of(colorAt(asRecorded, 70, 70)));
        }
    }
}

void saysHowLargeEachFrameIs() {
    std::vector<Image> pictures{sky(0), sky(1), sky(1), sky(2), sky(8)};
    Clip clip = clipOf(pictures);
    const Written written = write(clip);
    const auto& bytes = written.about.frameBytes;
    CHECK(bytes.size() == 5 && bytes[2] == 0 && bytes[0] > bytes[1] && bytes[1] > 0);
    const std::uint64_t all = std::accumulate(bytes.begin(), bytes.end(), std::uint64_t{0});
    CHECK(all < written.file.size() && written.file.size() - all < 900);  // the start with its colors
    clip.playsBackAndForth = true;  // some of them are there twice
    const auto twice = write(clip).about.frameBytes;
    CHECK(twice[0] == bytes[0] && twice[3] > bytes[3]);
}

void playsAsOftenAsWished() {
    Clip clip = clipOf({plain(8, 8, 1), plain(8, 8, 2)});
    CHECK(write(clip).gif.loopCount == 0U);
    clip.repeats = 1;  // then the file says nothing about it
    CHECK(!write(clip).gif.loopCount);
    clip.repeats = 5;
    CHECK(write(clip).gif.loopCount == 4U);
}

// What the editor shows of it.
void showsTheColorsOfOneFrame() {
    for (const ColorMode mode : {ColorMode::EachFrame, ColorMode::AllFrames, ColorMode::Fixed, ColorMode::Grayscale, ColorMode::Monochrome}) {
        const ColorChoice colors{.mode = mode, .most = 16};
        const Clip clip = skies(colors);
        const Written written = write(clip);
        Image shown = FrameRenderer(clip).render(clip.frames[0]);
        snip::recorder::gif::ColorReducer(written.about.palette).reduce(shown);
        // The file may take another color here and there, if that saves room.
        CHECK(averageError(blurry(shown), blurry(written.gif.frames[0].picture)) < 3);
        CHECK(std::ranges::includes(colorsIn(shown), colorsIn(written.gif.frames[0].picture)));
    }
    Image few = plain(30, 20, 0x336699);
    snip::recorder::gif::ColorReducer(std::make_shared<const snip::recorder::gif::Palette>(snip::recorder::gif::paletteFor({}))).reduce(few);
    CHECK(sameColors(few, plain(30, 20, 0x336699)));
}

void joinsRareColors() {
    ColorCounter colors;
    Random random(3);
    colors.add(0x0078D7, 5000);
    for (int i = 0; i < 100'000; ++i) {
        colors.add(random.color());
    }
    const auto sum = [&] {
        return std::accumulate(colors.entries().begin(), colors.entries().end(), std::uint64_t{0},
                               [](std::uint64_t total, const ColorCounter::Entry& entry) { return total + entry.count; });
    };
    const std::size_t before = colors.entries().size();
    CHECK(sum() == 105'000);
    colors.joinRare();
    CHECK(sum() == 105'000 && colors.entries().size() < before * 9 / 10);
    CHECK(std::ranges::any_of(colors.entries(), [](const auto& entry) { return entry.color == 0x0078D7 && entry.count >= 5000; }));
    colors.add(0x0078D7, 0xFFFFFFFF);  // no more than a number can hold
    CHECK(std::ranges::any_of(colors.entries(), [](const auto& entry) { return entry.color == 0x0078D7 && entry.count == 0xFFFFFFFF; }));
}

void knowsWhatIsPossible() {
    CHECK(ColorChoice{}.isPossible());
    CHECK(!ColorChoice{.mode = static_cast<ColorMode>(5)}.isPossible() && !ColorChoice{.dithering = static_cast<Dithering>(3)}.isPossible());
    CHECK(!ColorChoice{.most = 1}.isPossible() && !ColorChoice{.most = 257}.isPossible() && !ColorChoice{.amount = 101}.isPossible());
    CHECK(!ColorChoice{.ignored = 33}.isPossible() && !ColorChoice{.brightness = 101}.isPossible() && !ColorChoice{.contrast = -101}.isPossible());
}

}  // namespace

int main() {
    givesEachFrameItsColors();
    makesOneTableForAll();
    remembersTheColorsOfAll();
    hasTheSameColorsInEveryGif();
    leavesOnlyGray();
    leavesOnlyBlackAndWhite();
    neverUsesMoreColorsThanItMay();
    takesLessRoomWithFewerColors();
    dithersAsWished();
    ignoresSmallChanges();
    changesTheTone();
    changesTheToneOfEveryFrameOnce();
    saysHowLargeEachFrameIs();
    playsAsOftenAsWished();
    showsTheColorsOfOneFrame();
    joinsRareColors();
    knowsWhatIsPossible();
    return checkResult();
}

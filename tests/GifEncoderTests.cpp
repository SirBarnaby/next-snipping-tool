#include "Check.h"
#include "GifReader.h"
#include "GifSamples.h"
#include "recorder/gif/GifEncoder.h"

#include <algorithm>
#include <cstdint>
#include <numeric>
#include <stdexcept>
#include <vector>

using namespace snip::test;
using snip::Image;
using snip::recorder::Hundredths;
using snip::recorder::gif::GifEncoder;
using snip::recorder::gif::EncodingThreads;

namespace {

std::uint32_t lengthOf(const Gif& gif) {
    return std::accumulate(gif.frames.begin(), gif.frames.end(), 0U,
                           [](std::uint32_t sum, const GifFrame& frame) { return sum + frame.delay; });
}

// What the GIF shows at a time, in hundredths of a second from its start.
const Image& pictureAt(const Gif& gif, std::uint32_t time) {
    for (const GifFrame& frame : gif.frames) {
        if (time < frame.delay) {
            return frame.picture;
        }
        time -= frame.delay;
    }
    return gif.frames.back().picture;
}

// True if every picture shows for its whole time, with every color as it was.
bool playsBackExactly(const std::vector<TimedPicture>& clip) {
    const Gif gif = readGif(encode(clip));
    std::uint32_t time = 0;
    for (const auto& [picture, delay] : clip) {
        const auto length = static_cast<std::uint32_t>(delay.count());
        if (!sameColors(pictureAt(gif, time), picture) ||
            !sameColors(pictureAt(gif, time + length - 1), picture)) {
            return false;
        }
        time += length;
    }
    return lengthOf(gif) == time;
}

// Boxes and single pixels that come and go, in a limited number of colors.
std::vector<TimedPicture> randomClip(Random& random, std::uint32_t colorCount) {
    std::vector<Rgb> colors(colorCount);
    for (Rgb& color : colors) {
        color = random.color();
    }
    const std::uint32_t width = 1 + random.below(130);
    const std::uint32_t height = 1 + random.below(70);
    Image picture = plain(width, height, colors[0]);
    std::vector<TimedPicture> clip;
    const std::uint32_t frames = 1 + random.below(12);
    for (std::uint32_t frame = 0; frame < frames; ++frame) {
        for (std::uint32_t change = random.below(4); change > 0; --change) {
            const std::uint32_t left = random.below(width);
            const std::uint32_t top = random.below(height);
            const std::uint32_t right = left + 1 + random.below(width - left);
            const std::uint32_t bottom = top + 1 + random.below(height - top);
            const bool noisy = random.below(2) == 0;
            const Rgb color = colors[random.below(colorCount)];
            for (std::uint32_t y = top; y < bottom; ++y) {
                for (std::uint32_t x = left; x < right; ++x) {
                    setColor(picture, x, y, noisy ? colors[random.below(colorCount)] : color);
                }
            }
        }
        clip.push_back({picture, Hundredths{2 + static_cast<int>(random.below(30))}});
    }
    return clip;
}

void keepsEveryColorThatFits() {
    Random random(20261222);
    for (int round = 0; round < 300; ++round) {
        const std::uint32_t colorCount = 1 + random.below(255);
        const auto clip = randomClip(random, colorCount);
        CHECK(playsBackExactly(clip));
    }
}

// More colors over time than one table holds, but never more than 255 new ones at once.
void keepsColorsWhenTheyDriftSlowly() {
    std::vector<TimedPicture> clip;
    for (std::uint32_t frame = 0; frame < 40; ++frame) {
        clip.push_back({paint(100, 20, [frame](std::uint32_t x, std::uint32_t y) {
                            return Rgb{(frame * 5) << 16 | x << 8 | (y / 10)};
                        }),
                        Hundredths{3}});
    }
    CHECK(playsBackExactly(clip));
}

void fillsATableToTheLastPlace() {
    const auto shades = [](std::uint32_t count) {
        return paint(count, 3, [](std::uint32_t x, auto) { return Rgb{x << 8 | (x % 7)}; });
    };
    CHECK(playsBackExactly({{shades(255), Hundredths{2}}}));

    const Image oneTooMany = shades(256);
    const Gif gif = readGif(encode({{oneTooMany, Hundredths{2}}}));
    CHECK(largestStep(gif.frames.at(0).picture, oneTooMany) <= 6);
}

// Skies and photos have to give up colors. How far off they may be is bounded, and the
// bound must not grow from frame to frame.
void staysCloseWithTooManyColors() {
    std::vector<TimedPicture> clip;
    for (std::uint32_t frame = 0; frame < 30; ++frame) {
        clip.push_back({paint(200, 120, [frame](std::uint32_t x, std::uint32_t y) {
                            return Rgb{(x + frame) % 256 << 16 | (y * 2 + frame) % 256 << 8 |
                                       (x / 2 + y) % 256};
                        }),
                        Hundredths{2}});
    }
    const Gif gif = readGif(encode(clip));
    CHECK(gif.frames.size() == clip.size());
    const int first = largestStep(gif.frames.front().picture, clip.front().picture);
    const int last = largestStep(gif.frames.back().picture, clip.back().picture);
    CHECK(first <= 48);
    CHECK(last <= 48);
}

void writesOnlyWhatChanged() {
    const Image before = paint(300, 200, [](std::uint32_t x, std::uint32_t y) {
        return Rgb{(x / 20 + y / 20) % 2 == 0 ? 0xFFFFFFU : 0x202020U};
    });
    Image after = before;
    for (std::uint32_t y = 50; y < 60; ++y) {
        for (std::uint32_t x = 100; x < 130; ++x) {
            setColor(after, x, y, 0x0078D7);
        }
    }
    const auto file = encode({{before, Hundredths{5}}, {after, Hundredths{5}}});
    const Gif gif = readGif(file);
    CHECK(gif.frames.size() == 2);
    CHECK((gif.frames[1].area == GifArea{100, 50, 30, 10}));
    CHECK(gif.frames[0].disposal == GifDisposal::Keep);
    CHECK(file.size() < 3500);
}

void repeatsForever() {
    const Gif gif = readGif(encode({{plain(8, 8, 0x123456), Hundredths{2}}}));
    CHECK(gif.loopCount == 0U);
}

void makesOneFrameOfAPause() {
    const Image still = plain(40, 30, 0x336699);
    const Image other = plain(40, 30, 0x996633);
    const Gif gif = readGif(encode({{still, Hundredths{5}},
                                                             {still, Hundredths{5}},
                                                             {still, Hundredths{7}},
                                                             {other, Hundredths{2}},
                                                             {other, Hundredths{2}}}));
    CHECK(gif.frames.size() == 2);
    CHECK(gif.frames[0].delay == 17);
    CHECK(gif.frames[1].delay == 4);
}

// One frame can't show for longer than 65,535 hundredths of a second.
void splitsVeryLongPauses() {
    for (const int delay : {65534, 65535, 65536, 65537, 65538, 131070, 131071, 400000}) {
        const Image picture = plain(5, 4, 0xABCDEF);
        const Gif gif = readGif(encode({
            {picture, Hundredths{delay}}, {plain(5, 4, 0), Hundredths{2}}}));
        CHECK(lengthOf(gif) == static_cast<std::uint32_t>(delay) + 2);
        for (const GifFrame& frame : gif.frames) {
            CHECK(!frame.browsersSlowItDown());
            CHECK(&frame == &gif.frames.back() || sameColors(frame.picture, picture));
        }
    }
}

void refusesWhatItCannotWrite() {
    MemorySink sink;
    EncodingThreads threads(1);
    CHECK(throws<std::invalid_argument>([&] { GifEncoder(0, 5, sink, threads); }));
    CHECK(throws<std::invalid_argument>([&] { GifEncoder(5, 0, sink, threads); }));
    CHECK(throws<std::invalid_argument>([&] { GifEncoder(65536, 1, sink, threads); }));
    CHECK(throws<std::invalid_argument>([&] { GifEncoder(1, 65536, sink, threads); }));

    GifEncoder encoder(5, 4, sink, threads);
    CHECK(throws<std::logic_error>([&] { encoder.finish(Hundredths{2}); }));
    CHECK(throws<std::invalid_argument>([&] { encoder.add(plain(4, 5, 0), Hundredths{2}); }));
    CHECK(throws<std::invalid_argument>([&] { encoder.add(plain(5, 4, 0), Hundredths{0}, {.right = 6, .bottom = 4}); }));
    CHECK(sink.file.empty());

    encoder.add(plain(5, 4, 0), Hundredths{0});
    CHECK(throws<std::invalid_argument>([&] { encoder.add(plain(5, 4, 1), Hundredths{1}); }));
    CHECK(throws<std::invalid_argument>([&] { encoder.finish(Hundredths{1}); }));
    encoder.finish(Hundredths{2});
    CHECK(throws<std::logic_error>([&] { encoder.add(plain(5, 4, 1), Hundredths{2}); }));
    CHECK(throws<std::logic_error>([&] { encoder.finish(Hundredths{2}); }));
    CHECK(readGif(sink.file).frames.size() == 1);
}

void writesTheLongestSide() {
    const Gif gif = readGif(encode({
        {paint(65535, 1, [](std::uint32_t x, auto) { return Rgb{x / 300}; }), Hundredths{2}}}));
    CHECK(gif.width == 65535);
    CHECK(gif.frames.front().area.width == 65535);
}

// A PC can lose power while it records. What is on the disk by then has to open.
void opensWhenCutOff() {
    Random random(7);
    MemorySink sink;
    EncodingThreads threads(2);
    GifEncoder encoder(60, 40, sink, threads);
    std::vector<std::vector<std::byte>> cutOff;
    for (std::uint32_t frame = 0; frame < 60; ++frame) {
        encoder.add(paint(60, 40,
                          [&](std::uint32_t x, std::uint32_t y) {
                              return Rgb{(x / 6 + frame) * 3 << 16 | (y / 5) << 8 | random.below(3)};
                          }),
                    Hundredths{static_cast<int>(frame) * 2});
        cutOff.push_back(sink.file);
        cutOff.back().push_back(std::byte{0x3B});
    }
    encoder.finish(Hundredths{120});

    const Gif whole = readGif(sink.file);
    CHECK(whole.frames.size() == cutOff.size());
    std::size_t mostFrames = 0;
    for (const auto& file : cutOff) {
        if (file.size() < 1000) {
            continue;  // no frame was written yet
        }
        const Gif gif = readGif(file);
        mostFrames = std::max(mostFrames, gif.frames.size());
        for (std::size_t i = 0; i < gif.frames.size(); ++i) {
            CHECK(sameColors(gif.frames[i].picture, whole.frames[i].picture));
        }
    }
    CHECK(mostFrames >= 50);
}

void passesOnAFullDisk() {
    Random random(3);
    EncodingThreads threads(2);
    for (const std::size_t room : {0U, 100U, 900U, 5000U}) {
        FullDisk disk(room);
        CHECK(throws<std::runtime_error>([&] {
            GifEncoder encoder(64, 64, disk, threads);
            for (int frame = 0; frame < 20; ++frame) {
                encoder.add(paint(64, 64, [&](auto, auto) { return random.below(200); }),
                            Hundredths{frame * 2});
            }
            encoder.finish(Hundredths{40});
        }));
    }
}

// The same recording must give the same file, however many threads there are and however they
// happen to run.
// Told where to look, it writes the same file as when it looks everywhere. What it is told can be
// more than what changed, and sometimes nothing did.
void looksOnlyWhereItIsTold() {
    Random random(8);
    for (int round = 0; round < 60; ++round) {
        const std::uint32_t colorCount = round % 3 == 0 ? 4000 : 1 + random.below(300);
        const std::vector<TimedPicture> clip = randomClip(random, colorCount);
        const std::uint32_t width = clip.front().picture.width();
        const std::uint32_t height = clip.front().picture.height();
        MemorySink sink;
        EncodingThreads threads(1 + random.below(4));
        GifEncoder encoder(width, height, sink, threads);
        Hundredths start{0};
        const Image* before = nullptr;
        for (const auto& [picture, delay] : clip) {
            snip::recorder::Area changed{.right = width, .bottom = height};
            if (before) {
                changed = {};
                for (std::uint32_t y = 0; y < height; ++y) {
                    for (std::uint32_t x = 0; x < width; ++x) {
                        if (colorAt(picture, x, y) != colorAt(*before, x, y)) {
                            changed = around(changed, {.left = x, .top = y, .right = x + 1, .bottom = y + 1});
                        }
                    }
                }
                if (random.below(3) == 0) {
                    const std::uint32_t x = random.below(width);
                    const std::uint32_t y = random.below(height);
                    changed = around(changed, {.left = x, .top = y, .right = x + 1, .bottom = y + 1});
                }
            }
            encoder.add(picture, start, changed);
            start += delay;
            before = &picture;
        }
        encoder.finish(start);
        CHECK(sink.file == encode(clip));
    }
}

// The encoder keeps pictures to use again. A frame in which everything is new holds up those after it,
// and then more pictures are needed. In between, some of them lie there for a long time, and have
// missed a lot when their turn comes.
void catchesUpAfterALongWait() {
    constexpr std::uint32_t Width = 260;
    constexpr std::uint32_t Height = 180;
    for (std::uint32_t seed = 1; seed <= 3; ++seed) {
        Random random(seed);
        Image picture = paint(Width, Height, [&](auto, auto) { return random.color(); });
        std::vector<TimedPicture> clip;
        std::vector<snip::recorder::Area> changes;
        for (int frame = 0; frame < 60; ++frame) {
            snip::recorder::Area changed{.right = Width, .bottom = Height};
            if (frame % 12 != 0) {
                const std::uint32_t left = random.below(Width - 60);
                const std::uint32_t top = random.below(Height - 60);
                changed = {.left = left, .top = top, .right = left + 1 + random.below(59), .bottom = top + 1 + random.below(59)};
            }
            for (std::uint32_t y = changed.top; y < changed.bottom; ++y) {
                for (std::uint32_t x = changed.left; x < changed.right; ++x) {
                    if (frame % 12 == 0 || random.below(3) == 0) {  // what stays has to be seen as staying
                        setColor(picture, x, y, random.color());
                    }
                }
            }
            changes.push_back(changed);
            clip.push_back({picture, Hundredths{3}});
        }
        MemorySink sink;
        EncodingThreads threads(1);
        GifEncoder encoder(Width, Height, sink, threads);
        for (std::size_t i = 0; i < clip.size(); ++i) {
            encoder.add(clip[i].picture, Hundredths{static_cast<int>(i) * 3}, changes[i]);
            if (i % 12 == 10) {
                encoder.writeStarted();  // all but the newest are ready after this, and their pictures free
            }
        }
        encoder.finish(Hundredths{static_cast<int>(clip.size()) * 3});
        CHECK(sink.file == encode(clip));
    }
}

void doesNotDependOnTheThreads() {
    Random random(11);
    std::vector<std::vector<TimedPicture>> clips{randomClip(random, 1000), {}};
    // Many frames that all change everywhere, so that every thread has something to do.
    for (std::uint32_t frame = 0; frame < 30; ++frame) {
        clips.back().push_back({paint(160, 90,
                                      [&](std::uint32_t x, std::uint32_t y) {
                                          return Rgb{(x + frame * 3) % 256 << 16 | (y * 2 + frame) % 256 << 8 |
                                                     (x + y + random.below(9)) % 256};
                                      }),
                                Hundredths{2}});
    }
    for (const auto& clip : clips) {
        const auto file = encode(clip, 1);
        for (const std::size_t threads : {2U, 3U, 4U, 6U, 7U, 12U, 16U}) {
            for (int round = 0; round < 3; ++round) {
                CHECK(encode(clip, threads) == file);
            }
        }
    }
}

}  // namespace

int main() {
    keepsEveryColorThatFits();
    keepsColorsWhenTheyDriftSlowly();
    fillsATableToTheLastPlace();
    staysCloseWithTooManyColors();
    writesOnlyWhatChanged();
    repeatsForever();
    makesOneFrameOfAPause();
    splitsVeryLongPauses();
    refusesWhatItCannotWrite();
    writesTheLongestSide();
    opensWhenCutOff();
    passesOnAFullDisk();
    looksOnlyWhereItIsTold();
    catchesUpAfterALongWait();
    doesNotDependOnTheThreads();
    return checkResult();
}

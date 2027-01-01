// Reads GIFs as a pin does, with Windows' own decoder, and compares that with our test reader.

#include "Check.h"
#include "GifPieces.h"
#include "GifReader.h"
#include "GifSamples.h"
#include "OnWindows.h"
#include "recorder/PlayingGif.h"
#include "recorder/gif/GifFrames.h"
#include "win/Clock.h"

#include <objbase.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using namespace snip::test;
using namespace snip::test::pieces;
using namespace std::chrono_literals;
using snip::Image;
using snip::recorder::Hundredths;
using snip::recorder::PlayingGif;
using snip::recorder::gif::GifFrames;
using snip::recorder::gif::isMoving;

namespace {

void write(const std::filesystem::path& path, const Bytes& bytes) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

bool canBeShown(const std::filesystem::path& file) {
    try {
        const GifFrames frames(file);
        return !frames.delays().empty();
    } catch (const std::runtime_error&) {
        return false;
    }
}

// Also what is see-through.
bool same(const Image& one, const Image& other) {
    return one.width() == other.width() && std::ranges::equal(one.pixels(), other.pixels());
}

// Whether Windows' decoder and ours agree on every frame.
bool readsAlike(const std::filesystem::path& path, const Bytes& file) {
    write(path, file);
    const Gif expected = readGif(file);
    GifFrames frames(path);
    GifFrames fromMemory(file);
    if (frames.delays().size() != expected.frames.size() || fromMemory.delays() != frames.delays()) {
        return false;
    }
    for (std::size_t i = 0; i < expected.frames.size(); ++i) {
        const std::uint32_t delay = expected.frames[i].delay;
        if (!same(frames.picture(i), expected.frames[i].picture) || !same(fromMemory.picture(i), expected.frames[i].picture) ||
            frames.delays()[i] != Hundredths(static_cast<int>(delay < 2 ? 10 : delay))) {
            return false;
        }
    }
    return true;
}

// Boxes that move over a colorful ground, so that frames cover different parts.
Bytes recorded(std::uint32_t width, std::uint32_t height, int count) {
    Random random(7);
    std::vector<TimedPicture> clip;
    Image picture = paint(width, height, [](auto x, auto y) { return Rgb{(x * 5 % 256) << 16 | (y * 3 % 256) << 8 | 0x40}; });
    for (int i = 0; i < count; ++i) {
        const std::uint32_t left = random.below(width - 8);
        const std::uint32_t top = random.below(height - 8);
        const Rgb color = random.color();
        for (std::uint32_t y = top; y < top + 8; ++y) {
            for (std::uint32_t x = left; x < left + 8; ++x) {
                setColor(picture, x, y, color);
            }
        }
        clip.push_back({picture, Hundredths(2 + static_cast<int>(random.below(9)))});
    }
    return encode(clip);
}

const Bytes AllKinds = join({Screen, control(Keep, 5), frame(1, "RR"), control(Clear, 6), frame(2, "GG"),
                             control(Restore, 7), frame(0, "B"), control(0, 0), frame(1, "W"),
                             control(HasTransparent | Restore, 1, 1), frame(0, "GRGR"), frame(3, "R"), End});

// ---- Tests ----

void readsWhatWeWrite(const OwnFolder& folder) {
    CHECK(readsAlike(folder / L"small.gif", recorded(97, 61, 40)));
    CHECK(readsAlike(folder / L"large.gif", recorded(800, 450, 6)));
    CHECK(readsAlike(folder / L"one.gif", recorded(20, 20, 1)));
    CHECK(isMoving(folder / L"large.gif") && !isMoving(folder / L"one.gif"));
}

void readsWhatOthersWrite(const OwnFolder& folder) {
    CHECK(readsAlike(folder / L"kinds.gif", AllKinds));
    CHECK(readsAlike(folder / L"blank.gif",
                     join({Screen, control(Restore, 5), frame(0, "RRRR"), control(Restore, 5), frame(1, "G"), frame(2, "B"), End})));
}

void goesToAnyFrame(const OwnFolder& folder) {
    write(folder / L"any.gif", AllKinds);
    const Gif expected = readGif(AllKinds);
    GifFrames frames(folder / L"any.gif");
    for (const std::size_t frame : {5, 0, 3, 3, 2, 4, 1, 5, 5, 0}) {
        CHECK(same(frames.picture(frame), expected.frames[frame].picture));
    }
    CHECK(throws<std::out_of_range>([&] { (void)frames.picture(6); }));
}

void refusesWhatIsNoGif(const OwnFolder& folder) {
    const auto shows = [&](const Bytes& file) {
        write(folder / L"odd.gif", file);
        return canBeShown(folder / L"odd.gif");
    };
    CHECK(!canBeShown(folder / L"missing.gif") && !isMoving(folder / L"missing.gif"));
    CHECK(!shows({}));
    CHECK(!shows(text("GIF89a")) && !isMoving(folder / L"odd.gif"));
    CHECK(!shows(join({Screen, End})));  // no frame
    CHECK(!shows(bytes({0x89, 'P', 'N', 'G', 13, 10, 26, 10, 0, 0, 0, 13, 'I', 'H', 'D', 'R'})));
    CHECK(!shows(join({text("GIF89a"), bytes({0xFF, 0xFF, 0xFF, 0xFF, 0x81, 0, 0}), FourColors, frame(0, "RRRR"), End})));
    CHECK(shows(join({Screen, frame(0, "RRRR"), End})));
}

void staysCalmWithDamagedFiles(const OwnFolder& folder) {
    const auto path = folder / L"damaged.gif";
    const auto readAll = [&](const Bytes& file) {
        write(path, file);
        try {
            GifFrames frames(path);
            const std::size_t count = std::min<std::size_t>(frames.delays().size(), 50);
            for (std::size_t frame = 0; frame < count; ++frame) {
                if (frames.picture(frame).empty()) {
                    return false;
                }
            }
        } catch (const std::runtime_error&) {
            return true;  // refused
        }
        return true;
    };
    for (const Bytes& whole : {AllKinds, recorded(40, 30, 5)}) {
        for (std::size_t length = 0; length < whole.size(); length += whole.size() / 120 + 1) {
            CHECK(readAll({whole.begin(), whole.begin() + static_cast<std::ptrdiff_t>(length)}));
        }
        Random random(11);
        for (int i = 0; i < 400; ++i) {
            Bytes damaged = whole;
            for (int each = 0; each < 1 + i % 4; ++each) {
                damaged[random.below(static_cast<std::uint32_t>(damaged.size()))] = static_cast<std::byte>(random.below(256));
            }
            CHECK(readAll(damaged));
        }
    }
    // A frame that is far larger than the picture, or lies outside of it, isn't drawn.
    const Bytes huge = join({bytes({0x2C, 0, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF, 0}), spelledOut("R")});
    const Bytes outside = join({bytes({0x2C, 9, 0, 9, 0, 1, 0, 1, 0, 0}), spelledOut("G")});
    write(path, join({Screen, frame(0, "RGBW"), huge, outside, frame(3, "R"), End}));
    GifFrames frames(path);
    CHECK(frames.delays().size() == 4);
    CHECK(same(frames.picture(2), readGif(join({Screen, frame(0, "RGBW"), End})).frames[0].picture));
    CHECK(same(frames.picture(3), readGif(join({Screen, frame(0, "RGBR"), End})).frames[0].picture));
}

void letsTheFileGo(const OwnFolder& folder) {
    write(folder / L"mine.gif", AllKinds);
    const Gif expected = readGif(AllKinds);
    GifFrames frames(folder / L"mine.gif");
    std::error_code error;
    std::filesystem::rename(folder / L"mine.gif", folder / L"moved.gif", error);
    CHECK(!error && same(frames.picture(1), expected.frames[1].picture));
    CHECK(DeleteFileW((folder / L"moved.gif").c_str()));
    CHECK(same(frames.picture(4), expected.frames[4].picture));
}

// What came, and when.
struct Seen {
    void add(std::shared_ptr<const Image> picture) {
        const std::lock_guard lock(mutex);
        pictures.push_back(*picture);
        times.push_back(snip::now());
    }
    [[nodiscard]] std::size_t count() {
        const std::lock_guard lock(mutex);
        return pictures.size();
    }

    std::mutex mutex;
    std::vector<Image> pictures;
    std::vector<snip::Time> times;
};

void playsOverAndOver(const OwnFolder& folder) {
    const Bytes file = join({Screen, control(Keep, 3), frame(0, "RRRR"), control(Keep, 6), frame(1, "G"),
                             control(Keep, 3), frame(2, "B"), End});
    write(folder / L"play.gif", file);
    const Gif expected = readGif(file);
    Seen seen;
    {
        PlayingGif playing(folder / L"play.gif", [&](auto picture) { seen.add(std::move(picture)); });
        CHECK(waitFor([&] { return seen.count() >= 10; }, sleepBriefly));
        playing.pause();
        Sleep(300);  // one may have been on its way
        const std::size_t paused = seen.count();
        Sleep(200);
        CHECK(seen.count() == paused);
        playing.goOn();
        CHECK(waitFor([&] { return seen.count() >= paused + 3; }, sleepBriefly));
    }
    const std::size_t end = seen.count();
    Sleep(100);
    CHECK(seen.count() == end);
    for (std::size_t i = 0; i < seen.pictures.size(); ++i) {
        CHECK(same(seen.pictures[i], expected.frames[i % 3].picture));
    }
    // Three rounds of 120 ms. Never faster, and slower only on a very busy PC.
    const auto rounds = seen.times[9] - seen.times[0];
    std::printf("three rounds of 120 ms took %.1f ms\n", std::chrono::duration<double, std::milli>(rounds).count());
    CHECK(rounds > 340ms);
}

void showsTheFirstPictureEvenIfPaused(const OwnFolder& folder) {
    const Bytes file = join({Screen, control(Keep, 3), frame(0, "RRRR"), control(Keep, 6), frame(1, "G"), End});
    write(folder / L"paused.gif", file);
    const Gif expected = readGif(file);
    Seen seen;
    PlayingGif playing(folder / L"paused.gif", [&](auto picture) { seen.add(std::move(picture)); }, true);
    CHECK(waitFor([&] { return seen.count() >= 1; }, sleepBriefly));
    Sleep(200);
    CHECK(seen.count() == 1 && same(seen.pictures[0], expected.frames[0].picture));
    playing.goOn();
    CHECK(waitFor([&] { return seen.count() >= 2; }, sleepBriefly));
    const std::lock_guard lock(seen.mutex);
    CHECK(same(seen.pictures[1], expected.frames[1].picture));
}

void playsWhateverHappens(const OwnFolder& folder) {
    Seen seen;
    const auto show = [&](std::shared_ptr<const Image> picture) { seen.add(std::move(picture)); };
    { const PlayingGif missing(folder / L"missing.gif", show); }
    CHECK(seen.count() == 0);

    write(folder / L"still.gif", join({Screen, control(Keep, 2), frame(0, "RRRR"), End}));
    {
        const PlayingGif still(folder / L"still.gif", show);
        CHECK(waitFor([&] { return seen.count() == 1; }, sleepBriefly));
        Sleep(100);
        CHECK(seen.count() == 1);  // nothing to play
    }

    // Someone who takes pictures and never looks at them gets no more than fit.
    write(folder / L"kept.gif", join({Screen, control(Keep, 2), frame(0, "RRRR"), control(Keep, 2), frame(1, "G"), End}));
    std::mutex mutex;
    std::vector<std::shared_ptr<const Image>> kept;
    {
        const PlayingGif playing(folder / L"kept.gif", [&](std::shared_ptr<const Image> picture) {
            const std::lock_guard lock(mutex);
            kept.push_back(std::move(picture));
        });
        CHECK(waitFor([&] {
            const std::lock_guard lock(mutex);
            return !kept.empty();
        }, sleepBriefly));
        Sleep(300);
    }
    CHECK(!kept.empty() && kept.size() <= 3);
}

}  // namespace

int main() {
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {
        return 1;
    }
    try {
        const OwnFolder folder;
        readsWhatWeWrite(folder);
        readsWhatOthersWrite(folder);
        goesToAnyFrame(folder);
        refusesWhatIsNoGif(folder);
        staysCalmWithDamagedFiles(folder);
        letsTheFileGo(folder);
        playsOverAndOver(folder);
        showsTheFirstPictureEvenIfPaused(folder);
        playsWhateverHappens(folder);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    CoUninitialize();
    return checkResult();
}

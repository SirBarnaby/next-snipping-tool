// A finished GIF as a clip again. It has to be the same to the last pixel, since it is saved once more.

#include "Check.h"
#include "GifReader.h"
#include "GifSamples.h"
#include "OnWindows.h"
#include "recorder/ClipWriter.h"
#include "recorder/FrameRenderer.h"
#include "recorder/RecordingFiles.h"
#include "recorder/editor/GifClip.h"
#include "recorder/gif/GifEncoder.h"

#include <objbase.h>

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <optional>
#include <span>
#include <stop_token>
#include <system_error>
#include <vector>

using namespace snip::test;
using namespace snip::recorder;
using snip::Image;
using snip::recorder::editor::clipOf;
using snip::recorder::editor::GifClip;

namespace {

constexpr std::uint32_t Width = 200;
constexpr std::uint32_t Height = 130;

struct Files {
    [[nodiscard]] std::filesystem::path keep(std::span<const std::byte> bytes) const {
        const std::filesystem::path file = folder / L"a.gif";
        std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        return file;
    }
    [[nodiscard]] std::optional<GifClip> open(std::span<const std::byte> bytes) const {
        return clipOf(keep(bytes), std::make_unique<HeapBlocks>(), [](const Image&) {}, {});
    }
    OwnFolder folder{L"clips"};
};

// A photo that moves, with a sharp window over it, so that every frame needs a table of its own.
std::vector<std::byte> recorded(int frames, Hundredths each) {
    MemorySink sink;
    gif::EncodingThreads threads(2);
    gif::GifEncoder encoder(Width, Height, sink, threads);
    for (int i = 0; i < frames; ++i) {
        encoder.add(paint(Width, Height, [&](std::uint32_t x, std::uint32_t y) -> Rgb {
            if (x > 40 && x < 90 && y > 30 && y < 60) {
                return (x + y) % 9 == 0 ? 0x202020 : 0xF0F0F0;
            }
            const std::uint32_t at = x + static_cast<std::uint32_t>(i) * 3;
            return (at * 5 / 4 % 256) << 16 | (y * 7 / 5 % 256) << 8 | (at * y / 90 % 256);
        }), each * i);
    }
    encoder.finish(each * frames);
    return sink.file;
}

bool showTheSame(const std::vector<std::byte>& gif, const Clip& clip) {
    const Gif expected = readGif(gif);
    if (expected.frames.size() != clip.frames.size()) {
        return false;
    }
    FrameRenderer renderer(clip);
    for (std::size_t i = 0; i < clip.frames.size(); ++i) {
        if (!sameColors(renderer.render(clip.frames[i]), expected.frames[i].picture) ||
            clip.frames[i].delay != Hundredths{static_cast<int>(expected.frames[i].delay)}) {
            return false;
        }
    }
    return true;
}

void readsEveryPixel() {
    const Files files;
    const auto bytes = recorded(12, Hundredths{4});
    std::optional<Image> first;
    const auto opened = clipOf(files.keep(bytes), std::make_unique<HeapBlocks>(), [&](const Image& image) { first = image; }, {});
    CHECK(opened && opened->isWhole && opened->bytes == bytes.size());
    CHECK(opened && showTheSame(bytes, opened->clip) && opened->clip.length() == Hundredths{48});
    CHECK(opened && opened->clip.view.width() == Width && opened->clip.view.height() == Height);
    CHECK(first && opened && sameColors(*first, FrameRenderer(opened->clip).render(opened->clip.frames.front())));
}

// A photo that stands still, and in one corner something small with new colors in every frame.
std::vector<std::byte> recordedSmallChanges(int frames) {
    MemorySink sink;
    gif::EncodingThreads threads(2);
    gif::GifEncoder encoder(Width, Height, sink, threads);
    Random random(12);
    Image image = paint(Width, Height, [](std::uint32_t x, std::uint32_t y) -> Rgb { return (x * 5 / 4 % 256) << 16 | (y * 7 / 5 % 256) << 8 | (x * y / 90 % 256); });
    for (int i = 0; i < frames; ++i) {
        for (std::uint32_t y = 0; y < 8; ++y) {
            for (std::uint32_t x = 0; x < 8; ++x) {
                setColor(image, x, y, random.color());
            }
        }
        encoder.add(image, Hundredths{5 * i});
    }
    encoder.finish(Hundredths{5 * frames});
    return sink.file;
}

// How many values differ in each frame, when `now` shows these frames of `before`.
std::vector<std::size_t> differences(const Gif& now, const Gif& before, const std::vector<std::size_t>& frames, int& most) {
    std::vector<std::size_t> all;
    CHECK(now.frames.size() == frames.size());
    for (std::size_t i = 0; i < std::min(frames.size(), now.frames.size()); ++i) {
        const auto is = now.frames[i].picture.pixels();
        const auto was = before.frames[frames[i]].picture.pixels();
        std::size_t differ = 0;
        for (std::size_t at = 0; at < is.size(); ++at) {
            const int away = std::abs(std::to_integer<int>(is[at]) - std::to_integer<int>(was[at]));
            differ += away > 0 ? 1U : 0U;
            most = std::max(most, away);
        }
        all.push_back(differ);
    }
    return all;
}

std::vector<std::byte> savedAgain(const Clip& clip) {
    MemorySink sink;
    gif::EncodingThreads threads(2);
    CHECK(writeGif(clip, sink, threads, {}).has_value());
    return sink.file;
}

// What was lost to the 255 colors of a frame was lost the first time.
void losesNothingWhenItIsSavedAgain() {
    const Files files;
    for (const auto& bytes : {recorded(12, Hundredths{4}), recordedSmallChanges(12)}) {
        auto opened = files.open(bytes);
        CHECK(opened.has_value());
        if (opened) {
            opened->clip.setDelay({.first = 0, .count = 12}, Hundredths{9});
            const auto again = savedAgain(opened->clip);
            int most = 0;
            const auto all = differences(readGif(again), readGif(bytes), {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11}, most);
            std::printf("saved again it has %zu bytes instead of %zu\n", again.size(), bytes.size());
            CHECK(most == 0 && std::ranges::all_of(all, [](std::size_t differ) { return differ == 0; }));
        }
    }
}

// The frame after a cut changes what two frames did before, and those had a table each. So it can be a
// little off, and what is off stays until it changes again.
void losesLittleAfterACut() {
    const auto bytes = recorded(12, Hundredths{4});
    auto opened = Files().open(bytes);
    CHECK(opened.has_value());
    if (!opened) {
        return;
    }
    opened->clip.remove({.first = 5});
    int most = 0;
    const auto all = differences(readGif(savedAgain(opened->clip)), readGif(bytes), {0, 1, 2, 3, 4, 6, 7, 8, 9, 10, 11}, most);
    std::printf("after a cut %zu of %zu values are off, by %d at most, and %zu in the last frame\n", all.at(5), std::size_t{Width} * Height * 4,
                most, all.back());
    CHECK(std::all_of(all.begin(), all.begin() + 5, [](std::size_t differ) { return differ == 0; }));
    CHECK(most < 48 && all.back() < all.at(5) / 2);
}

void putsAPauseTogether() {
    // Longer than one frame of a GIF can be, so the file has it as two.
    MemorySink sink;
    gif::EncodingThreads threads(2);
    gif::GifEncoder encoder(20, 10, sink, threads);
    encoder.add(plain(20, 10, 1), Hundredths{0});
    encoder.add(plain(20, 10, 2), Hundredths{100'000});
    encoder.finish(Hundredths{100'010});
    CHECK(readGif(sink.file).frames.size() == 3);
    const auto opened = Files().open(sink.file);
    CHECK(opened && opened->clip.frames.size() == 2 && opened->clip.frames[0].delay == Hundredths{100'000});
}

void saysWhatIsNotWhole() {
    const Files files;
    const auto bytes = recorded(12, Hundredths{4});
    for (const double part : {0.3, 0.6, 0.95}) {
        const auto opened = files.open(std::span(bytes).first(static_cast<std::size_t>(static_cast<double>(bytes.size()) * part)));
        CHECK(opened && !opened->isWhole && !opened->clip.frames.empty() && opened->clip.frames.size() <= 12);
    }
    const auto open = files.open(std::span(bytes).first(bytes.size() - 1));  // only its end is missing
    CHECK(open && !open->isWhole && open->clip.frames.size() == 12);

    CHECK(throws<std::exception>([&] { (void)files.open(std::as_bytes(std::span("no GIF at all"))); }));
    CHECK(throws<std::system_error>([&] { (void)clipOf(files.folder / L"none.gif", std::make_unique<HeapBlocks>(), [](const Image&) {}, {}); }));
}

void stopsWhenItIsTold() {
    const Files files;
    std::stop_source stop;
    const auto opened = clipOf(files.keep(recorded(6, Hundredths{4})), std::make_unique<HeapBlocks>(),
                               [&](const Image&) { stop.request_stop(); }, stop.get_token());
    CHECK(!opened);
}

}  // namespace

int main() {
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {
        return 1;
    }
    readsEveryPixel();
    losesNothingWhenItIsSavedAgain();
    losesLittleAfterACut();
    putsAPauseTogether();
    saysWhatIsNotWhole();
    stopsWhenItIsTold();
    return checkResult();
}

#include "Check.h"
#include "GifReader.h"
#include "GifSamples.h"
#include "recorder/gif/GifRepair.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <span>
#include <sstream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

using namespace snip::test;
using snip::Image;
using snip::recorder::gif::EncodingThreads;
using snip::recorder::gif::finishGif;
using snip::recorder::gif::GifEncoder;
using snip::recorder::gif::GifSink;
using snip::recorder::gif::wholeFramesLength;

namespace {

using Bytes = std::vector<std::byte>;

constexpr std::byte End{0x3B};

// Remembers where each frame ended, because the encoder adds them one at a time.
class FrameEnds final : public GifSink {
public:
    void append(std::span<const std::byte> bytes) override {
        inner.append(bytes);
        ends.push_back(inner.file.size());
    }
    void replaceStart(std::span<const std::byte> bytes) override { inner.replaceStart(bytes); }

    MemorySink inner;
    std::vector<std::size_t> ends;
};

struct Recording {
    Bytes file;
    std::vector<std::size_t> ends;  // of the frames
};

// Frames with the shared table and with tables of their own.
Recording recording() {
    Random random(5);
    FrameEnds sink;
    EncodingThreads threads(2);
    GifEncoder encoder(24, 16, sink, threads);
    for (int i = 0; i < 6; ++i) {
        const bool isPhoto = i % 3 == 2;
        encoder.add(paint(24, 16,
                          [&](std::uint32_t x, std::uint32_t y) -> Rgb {
                              return isPhoto ? random.color() : (x / 5 + y / 4) * 0x102030U + static_cast<Rgb>(i);
                          }),
                    Hundredths{i * 4});
    }
    encoder.finish(Hundredths{24});
    // The first piece is the start of the file, the last one its end.
    sink.ends.erase(sink.ends.begin());
    sink.ends.pop_back();
    return {.file = std::move(sink.inner.file), .ends = std::move(sink.ends)};
}

std::uint64_t lengthIn(const Bytes& file) {
    std::istringstream in(std::string(reinterpret_cast<const char*>(file.data()), file.size()));
    return wholeFramesLength(in);
}

Bytes cutAt(const Bytes& file, std::size_t length) {
    return {file.begin(), file.begin() + static_cast<std::ptrdiff_t>(length)};
}

void findsTheLastWholeFrameWhereverItIsCut() {
    const auto [file, ends] = recording();
    const Gif whole = readGif(file);
    CHECK(ends.size() == 6 && whole.frames.size() == 6);
    for (std::size_t length = 0; length <= file.size(); ++length) {
        const auto frames = static_cast<std::size_t>(
            std::ranges::count_if(ends, [&](std::size_t end) { return end <= length; }));
        const std::size_t expected = frames == 0 ? 0 : ends[frames - 1];
        CHECK(lengthIn(cutAt(file, length)) == expected);
        if (expected != 0 && expected == length) {
            Bytes finished = cutAt(file, expected);
            finished.push_back(End);
            const Gif gif = readGif(finished);
            CHECK(gif.frames.size() == frames);
            CHECK(sameColors(gif.frames.back().picture, whole.frames[frames - 1].picture));
        }
    }
}

// After a power cut the file can have its full length, with nothing in its last part.
void doesNotTrustWhatFollowsGarbage() {
    const auto [file, ends] = recording();
    for (const std::byte filler : {std::byte{0}, std::byte{0xFF}, std::byte{0xAA}}) {
        for (std::size_t good = 0; good < file.size(); ++good) {
            Bytes damaged = file;
            std::fill(damaged.begin() + static_cast<std::ptrdiff_t>(good), damaged.end(), filler);
            const std::uint64_t length = lengthIn(damaged);
            CHECK(length == 0 || std::ranges::find(ends, length) != ends.end());
            CHECK(length <= good);
        }
    }
}

void finishesTheFile() {
    const auto [file, ends] = recording();
    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / ("GifRepairTests" + std::to_string(std::random_device{}()) + ".gif");
    const auto finish = [&](const Bytes& before) {
        std::ofstream(path, std::ios::binary)
            .write(reinterpret_cast<const char*>(before.data()), static_cast<std::streamsize>(before.size()));
        const bool finished = finishGif(path);
        std::ifstream in(path, std::ios::binary);
        const std::string text{std::istreambuf_iterator<char>(in), {}};
        const auto bytes = std::as_bytes(std::span(text));
        return std::pair(finished, Bytes(bytes.begin(), bytes.end()));
    };

    const auto [finished, after] = finish(cutAt(file, ends[3] + 9));
    CHECK(finished && readGif(after).frames.size() == 4);
    CHECK(finish(after) == std::pair(true, after));  // once more changes nothing
    CHECK(finish(file) == std::pair(true, file));

    const Bytes nothing = cutAt(file, ends[0] - 1);
    CHECK(finish(nothing) == std::pair(false, nothing));
    CHECK(finish({}) == std::pair(false, Bytes{}));

    std::filesystem::remove(path);
    CHECK(throws<std::system_error>([&] { (void)finishGif(path); }));
}

}  // namespace

int main() {
    findsTheLastWholeFrameWhereverItIsCut();
    doesNotTrustWhatFollowsGarbage();
    finishesTheFile();
    return checkResult();
}

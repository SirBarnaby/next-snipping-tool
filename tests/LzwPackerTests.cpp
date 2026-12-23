#include "Check.h"
#include "GifReader.h"
#include "GifSamples.h"
#include "recorder/gif/LzwPacker.h"

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <ranges>
#include <utility>
#include <vector>

using namespace snip::test;
using snip::recorder::gif::LzwPacker;
using snip::recorder::gif::PixelChoices;
using snip::recorder::gif::ValueDistances;

namespace {

using Bytes = std::vector<std::byte>;
using Values = std::vector<std::uint8_t>;

// Values 0 to 255 stand for 256 grays, so what a reader shows says which value was written.
Values unpack(const Bytes& packed, std::size_t count) {
    Bytes file;
    const auto put = [&file](std::initializer_list<unsigned> values) {
        std::ranges::transform(values, std::back_inserter(file),
                               [](unsigned value) { return static_cast<std::byte>(value); });
    };
    const auto low = static_cast<unsigned>(count % 256);
    const auto high = static_cast<unsigned>(count / 256);
    put({'G', 'I', 'F', '8', '9', 'a', low, high, 1, 0, 0xF7, 0, 0});
    for (unsigned gray = 0; gray < 256; ++gray) {
        put({gray, gray, gray});
    }
    put({0x2C, 0, 0, 0, 0, low, high, 1, 0, 0});
    file.insert(file.end(), packed.begin(), packed.end());
    put({0x3B});

    const Gif gif = readGif(file);
    CHECK(gif.frames.front().bytesAfterEnd == 0);
    Values values;
    for (std::size_t pixel = 0; pixel < count; ++pixel) {
        values.push_back(static_cast<std::uint8_t>(colorAt(gif.frames.front().picture, pixel) & 0xFF));
    }
    return values;
}

PixelChoices only(Values values) {
    PixelChoices pixels;
    pixels.second = values;
    pixels.leeway.resize(values.size());
    pixels.first = std::move(values);
    return pixels;
}

class Packing {
public:
    Packing() {
        for (auto& row : distances_->between) {
            row.fill(ValueDistances::TooFar);
        }
    }

    Bytes pack(const PixelChoices& pixels) {
        Bytes out;
        packer_.pack(pixels, *distances_, out);
        return out;
    }
    ValueDistances& distances() { return *distances_; }

private:
    LzwPacker packer_;
    std::unique_ptr<ValueDistances> distances_ = std::make_unique<ValueDistances>();
};

// Every length up to one that fills the code table for small values, and all code sizes. The
// places where the code width changes are where packers go wrong.
void packsEveryLength() {
    Random random(1);
    Packing packing;
    for (const std::uint32_t valueCount : {1U, 2U, 3U, 4U, 5U, 8U, 9U, 17U, 100U, 129U, 256U}) {
        Values values;
        for (std::size_t length = 1; length <= 600; ++length) {
            values.push_back(static_cast<std::uint8_t>(random.below(valueCount)));
            CHECK(unpack(packing.pack(only(values)), length) == values);
        }
    }
}

// Long enough for the code table to fill up and start again, many times over.
void packsLongPictures() {
    Random random(2);
    Packing packing;
    for (const std::uint32_t valueCount : {2U, 16U, 256U}) {
        Values noise(60000);
        std::ranges::generate(noise, [&] { return static_cast<std::uint8_t>(random.below(valueCount)); });
        CHECK(unpack(packing.pack(only(noise)), noise.size()) == noise);

        Values repeating(60000);
        for (std::size_t i = 0; i < repeating.size(); ++i) {
            repeating[i] = noise[i % 700];
        }
        CHECK(unpack(packing.pack(only(repeating)), repeating.size()) == repeating);
        const Values single(60000, static_cast<std::uint8_t>(valueCount - 1));
        const Bytes packed = packing.pack(only(single));
        CHECK(unpack(packed, single.size()) == single);
        CHECK(packed.size() < 600);
    }
}

void usesEitherValueAndNoOther() {
    Random random(3);
    Packing packing;
    std::size_t sizeWithChoice = 0;
    std::size_t sizeWithout = 0;
    for (int round = 0; round < 200; ++round) {
        const std::size_t length = 1 + random.below(3000);
        PixelChoices pixels;
        pixels.resize(length);
        for (std::size_t i = 0; i < length; ++i) {
            pixels.first[i] = static_cast<std::uint8_t>(random.below(6));
            pixels.second[i] = static_cast<std::uint8_t>(random.below(6));
        }
        const Bytes packed = packing.pack(pixels);
        const Values written = unpack(packed, length);
        CHECK(std::ranges::all_of(std::views::iota(std::size_t{0}, length), [&](std::size_t i) {
            return written[i] == pixels.first[i] || written[i] == pixels.second[i];
        }));
        sizeWithChoice += packed.size();
        sizeWithout += packing.pack(only(pixels.first)).size();
    }
    CHECK(sizeWithChoice < sizeWithout);
}

void staysWithinTheLeeway() {
    Random random(4);
    Packing packing;
    auto& between = packing.distances().between;
    for (int a = 0; a < 256; ++a) {
        for (int b = 0; b < 256; ++b) {
            const int step = a - b;
            between[static_cast<std::size_t>(a)][static_cast<std::size_t>(b)] =
                static_cast<std::uint16_t>(std::min(step * step, 0xFFFF));
        }
    }
    for (const std::uint32_t mostLeeway : {1U, 10U, 200U, 1200U}) {
        PixelChoices pixels = only(Values(20000));
        for (std::size_t i = 0; i < pixels.first.size(); ++i) {
            pixels.first[i] = static_cast<std::uint8_t>(60 + random.below(90));
            pixels.second[i] = pixels.first[i];
            pixels.leeway[i] = static_cast<std::uint16_t>(random.below(mostLeeway + 1));
        }
        const Bytes packed = packing.pack(pixels);
        const Values written = unpack(packed, pixels.first.size());
        std::size_t tooFar = 0;
        for (std::size_t i = 0; i < written.size(); ++i) {
            const int step = written[i] - pixels.first[i];
            tooFar += step * step > pixels.leeway[i] ? 1U : 0U;
        }
        CHECK(tooFar == 0);
        CHECK(packed.size() < packing.pack(only(pixels.first)).size());
    }
}

}  // namespace

int main() {
    packsEveryLength();
    packsLongPictures();
    usesEitherValueAndNoOther();
    staysWithinTheLeeway();
    return checkResult();
}

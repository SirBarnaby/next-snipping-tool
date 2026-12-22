#pragma once

#include "GifReader.h"
#include "core/Image.h"
#include "recorder/gif/GifEncoder.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <random>
#include <span>
#include <utility>
#include <vector>

// Pictures and recordings for the GIF tests.
namespace snip::test {

using recorder::Hundredths;
using Rgb = std::uint32_t;  // 0x00RRGGBB

// The same numbers on every PC, so that a failure can be repeated.
class Random {
public:
    explicit Random(std::uint32_t seed) : numbers_(seed) {}
    std::uint32_t below(std::uint32_t limit) {
        return static_cast<std::uint32_t>(numbers_() % limit);
    }
    Rgb color() { return below(0x1000000); }

private:
    std::mt19937 numbers_;
};

inline Rgb colorAt(const Image& image, std::size_t pixel) {
    const auto bytes = image.pixels().subspan(pixel * Image::BytesPerPixel, 3);
    return (std::to_integer<Rgb>(bytes[2]) << 16) | (std::to_integer<Rgb>(bytes[1]) << 8) |
           std::to_integer<Rgb>(bytes[0]);
}

// Alpha gets a value that means nothing, because the screen's alpha means nothing.
inline void setColor(Image& image, std::size_t pixel, Rgb color) {
    const auto bytes = image.pixels().subspan(pixel * Image::BytesPerPixel, 4);
    bytes[0] = static_cast<std::byte>(color & 0xFF);
    bytes[1] = static_cast<std::byte>((color >> 8) & 0xFF);
    bytes[2] = static_cast<std::byte>((color >> 16) & 0xFF);
    bytes[3] = static_cast<std::byte>(pixel & 0xFF);
}

inline std::size_t pixelCount(const Image& image) {
    return std::size_t{image.width()} * image.height();
}

template <typename ColorOf>  // Rgb(x, y)
Image paint(std::uint32_t width, std::uint32_t height, ColorOf&& colorOf) {
    Image image(width, height);
    for (std::uint32_t y = 0; y < height; ++y) {
        for (std::uint32_t x = 0; x < width; ++x) {
            setColor(image, std::size_t{y} * width + x, colorOf(x, y));
        }
    }
    return image;
}

inline Image plain(std::uint32_t width, std::uint32_t height, Rgb color) {
    return paint(width, height, [color](auto, auto) { return color; });
}

inline bool sameColors(const Image& a, const Image& b) {
    if (a.width() != b.width() || a.height() != b.height()) {
        return false;
    }
    for (std::size_t pixel = 0; pixel < pixelCount(a); ++pixel) {
        if (colorAt(a, pixel) != colorAt(b, pixel)) {
            return false;
        }
    }
    return true;
}

// The largest step between two pictures in any one channel.
inline int largestStep(const Image& a, const Image& b) {
    int largest = 0;
    for (std::size_t pixel = 0; pixel < pixelCount(a); ++pixel) {
        for (const unsigned shift : {0U, 8U, 16U}) {
            const int one = static_cast<int>((colorAt(a, pixel) >> shift) & 0xFF);
            const int other = static_cast<int>((colorAt(b, pixel) >> shift) & 0xFF);
            largest = std::max(largest, std::abs(one - other));
        }
    }
    return largest;
}

class MemorySink final : public recorder::gif::GifSink {
public:
    void append(std::span<const std::byte> bytes) override {
        file.insert(file.end(), bytes.begin(), bytes.end());
    }
    void replaceStart(std::span<const std::byte> bytes) override {
        std::ranges::copy(bytes, file.begin());
    }

    std::vector<std::byte> file;
};

struct TimedPicture {
    Image picture;
    Hundredths delay{2};
};

inline std::vector<std::byte> encode(std::span<const TimedPicture> clip) {
    MemorySink sink;
    recorder::gif::EncodingThreads threads(2);
    recorder::gif::GifEncoder encoder(clip.front().picture.width(), clip.front().picture.height(),
                                      sink, threads);
    for (const auto& [picture, delay] : clip) {
        encoder.add(picture, delay);
    }
    encoder.finish();
    return std::move(sink.file);
}

}  // namespace snip::test

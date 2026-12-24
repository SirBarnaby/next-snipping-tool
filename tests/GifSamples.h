#pragma once

#include "GifReader.h"
#include "core/Image.h"
#include "recorder/PictureStore.h"
#include "recorder/Pointer.h"
#include "recorder/gif/GifEncoder.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <new>
#include <random>
#include <span>
#include <stdexcept>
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

inline Rgb colorAt(const Image& image, std::uint32_t x, std::uint32_t y) {
    return colorAt(image, std::size_t{y} * image.width() + x);
}

// Alpha gets a value that means nothing, because the screen's alpha means nothing.
inline void setColor(Image& image, std::size_t pixel, Rgb color) {
    const auto bytes = image.pixels().subspan(pixel * Image::BytesPerPixel, 4);
    bytes[0] = static_cast<std::byte>(color & 0xFF);
    bytes[1] = static_cast<std::byte>((color >> 8) & 0xFF);
    bytes[2] = static_cast<std::byte>((color >> 16) & 0xFF);
    bytes[3] = static_cast<std::byte>(pixel & 0xFF);
}

inline void setColor(Image& image, std::uint32_t x, std::uint32_t y, Rgb color) {
    setColor(image, std::size_t{y} * image.width() + x, color);
}

inline std::size_t pixelCount(const Image& image) {
    return std::size_t{image.width()} * image.height();
}

template <typename ColorOf>  // Rgb(x, y)
Image paint(std::uint32_t width, std::uint32_t height, ColorOf&& colorOf) {
    Image image(width, height);
    for (std::uint32_t y = 0; y < height; ++y) {
        for (std::uint32_t x = 0; x < width; ++x) {
            setColor(image, x, y, colorOf(x, y));
        }
    }
    return image;
}

// All of a picture, as if all of it had changed.
inline recorder::Patch patchOf(const Image& image) {
    recorder::Patch patch;
    patch.begin(recorder::TileSet::all({.width = image.width(), .height = image.height()}));
    patch.fill(image);
    return patch;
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

// A disk that is full after so many bytes.
class FullDisk final : public recorder::gif::GifSink {
public:
    explicit FullDisk(std::size_t room) : room_(room) {}
    void append(std::span<const std::byte> bytes) override {
        if (bytes.size() > room_) {
            throw std::runtime_error("full");
        }
        room_ -= bytes.size();
    }
    void replaceStart(std::span<const std::byte>) override {}

private:
    std::size_t room_;
};

// Gives a single block of that size, which can be smaller than usual.
class LittleRoom final : public recorder::BlockSource {
public:
    explicit LittleRoom(std::size_t size) : size_(size) {}
    std::span<std::byte> newBlock() override {
        if (std::exchange(used_, true)) {
            throw std::bad_alloc();
        }
        return room_.newBlock().first(size_);
    }

private:
    recorder::HeapBlocks room_;
    std::size_t size_;
    bool used_ = false;
};

inline std::shared_ptr<const recorder::PointerShape> whiteSquare(std::uint32_t side) {
    const std::vector<std::byte> white(std::size_t{side} * side * 4, std::byte{0xFF});
    return std::make_shared<const recorder::PointerShape>(
        recorder::PointerShape::fromColor(side, side, white, std::size_t{side} * 4));
}

struct TimedPicture {
    Image picture;
    Hundredths delay{2};
};

inline std::vector<std::byte> encode(const std::vector<TimedPicture>& clip, std::size_t threadCount = 2) {
    MemorySink sink;
    recorder::gif::EncodingThreads threads(threadCount);
    recorder::gif::GifEncoder encoder(clip.front().picture.width(), clip.front().picture.height(),
                                      sink, threads);
    Hundredths start{0};
    for (const auto& [picture, delay] : clip) {
        encoder.add(picture, start);
        start += delay;
    }
    encoder.finish(start);
    return std::move(sink.file);
}

}  // namespace snip::test

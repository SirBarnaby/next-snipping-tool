#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// Packs screen pixels fast and without loss, to keep a recording in memory. It uses the codes
// of the QOI image format (qoiformat.org) without its alpha: runs, colors seen shortly before,
// and small steps from the pixel to the left. The screen's alpha means nothing and is dropped.
namespace snip::recorder {

class PixelPacker {
public:
    // Appends packed pixels. They are BGRA, and can come in pieces.
    void pack(std::span<const std::byte> pixels, std::vector<std::byte>& out);
    // Ends what pack() began, so that something else can be packed.
    void finish(std::vector<std::byte>& out);

private:
    std::array<std::uint32_t, 64> seen_{};
    std::uint32_t previous_ = 0;
    std::uint32_t run_ = 0;
};

class PixelUnpacker {
public:
    // `packed` starts where a finished pack() started.
    explicit PixelUnpacker(const std::byte* packed) : next_(packed) {}

    // Fills whole BGRA pixels, with an opaque alpha.
    void unpack(std::span<std::byte> pixels);

private:
    const std::byte* next_;
    std::array<std::uint32_t, 64> seen_{};
    std::uint32_t previous_ = 0;
    std::uint32_t run_ = 0;
};

}  // namespace snip::recorder

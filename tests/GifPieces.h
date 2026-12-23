#pragma once

#include <algorithm>
#include <bit>
#include <cstddef>
#include <initializer_list>
#include <span>
#include <string_view>
#include <vector>

// GIFs made by hand, byte by byte, for what reads them.
namespace snip::test::pieces {

using Bytes = std::vector<std::byte>;

inline Bytes bytes(std::initializer_list<unsigned> values) {
    Bytes result;
    for (const unsigned value : values) {
        result.push_back(static_cast<std::byte>(value));
    }
    return result;
}

inline Bytes text(std::string_view characters) {
    const auto view = std::as_bytes(std::span(characters));
    return {view.begin(), view.end()};
}

inline Bytes join(std::initializer_list<Bytes> parts) {
    Bytes result;
    for (const Bytes& part : parts) {
        result.insert(result.end(), part.begin(), part.end());
    }
    return result;
}

// ---- Pieces of a GIF. The screen is four pixels in a row, each piece can be replaced. ----

inline const Bytes FourColors = bytes({255, 0, 0, 0, 255, 0, 0, 0, 255, 255, 255, 255});
inline Bytes screen(unsigned width, unsigned background = 0, unsigned pixelShape = 0) {
    return join({text("GIF89a"),
                 bytes({width % 256, width / 256, 1, 0, 0x81, background, pixelShape}), FourColors});
}
inline const Bytes Screen = screen(4);
inline const Bytes ScreenWithoutTable = join({text("GIF89a"), bytes({4, 0, 1, 0, 0, 0, 0})});
inline const Bytes End = bytes({0x3B});
inline const Bytes LoopStart = join({bytes({0x21, 0xFF, 11}), text("NETSCAPE2.0")});
inline const Bytes LoopForever = join({LoopStart, bytes({3, 1, 0, 0, 0})});

inline Bytes control(unsigned packedByte, unsigned delay, unsigned transparentIndex = 0) {
    return bytes({0x21, 0xF9, 4, packedByte, delay % 256, delay / 256, transparentIndex, 0});
}

// The packed byte of a control: how the frame goes away, and whether it has a transparent index.
inline constexpr unsigned Keep = 1 << 2;
inline constexpr unsigned Clear = 2 << 2;
inline constexpr unsigned Restore = 3 << 2;
inline constexpr unsigned HasTransparent = 1;

struct Code {
    unsigned value;
    unsigned bits;
};

// Writes codes lowest bit first. The tests state every code's width themselves.
inline Bytes packed(const std::vector<Code>& codes) {
    Bytes result;
    std::size_t position = 0;
    for (const Code& code : codes) {
        for (unsigned bit = 0; bit < code.bits; ++bit, ++position) {
            if (position % 8 == 0) {
                result.push_back(std::byte{0});
            }
            result.back() |= static_cast<std::byte>(((code.value >> bit) & 1U) << (position % 8));
        }
    }
    return result;
}

// Cuts data into pieces of at most 255 bytes, each after its length, and ends them.
inline Bytes pieces(const Bytes& data) {
    constexpr std::size_t MaxPiece = 255;
    Bytes result;
    for (std::size_t start = 0; start < data.size(); start += MaxPiece) {
        const std::size_t length = std::min(MaxPiece, data.size() - start);
        result.push_back(static_cast<std::byte>(length));
        const auto first = data.begin() + static_cast<std::ptrdiff_t>(start);
        result.insert(result.end(), first, first + static_cast<std::ptrdiff_t>(length));
    }
    result.push_back(std::byte{0});
    return result;
}

inline Bytes area(unsigned left, unsigned width, unsigned packedByte = 0) {
    return bytes({0x2C, left, 0, 0, 0, width % 256, width / 256, 1, 0, packedByte});
}

// How many bits the next code takes when every code so far was a single pixel.
inline unsigned nextBits(unsigned literalBits, std::size_t codesSoFar) {
    const std::size_t nextString =
        (std::size_t{1} << literalBits) + 2 + (codesSoFar > 0 ? codesSoFar - 1 : 0);
    return std::min(12U, static_cast<unsigned>(std::bit_width(nextString)));
}

// Picture data that spells out each pixel, so it holds no code that needs working out.
inline Bytes spelledOut(std::string_view colors, unsigned literalBits = 2) {
    constexpr std::string_view Names = "RGBW";
    const unsigned clear = 1U << literalBits;
    std::vector<Code> codes{{clear, literalBits + 1}};
    for (std::size_t i = 0; i < colors.size(); ++i) {
        codes.push_back({static_cast<unsigned>(Names.find(colors[i])), nextBits(literalBits, i)});
    }
    codes.push_back({clear + 1, nextBits(literalBits, colors.size())});
    return join({bytes({literalBits}), pieces(packed(codes))});
}

inline Bytes frame(unsigned left, std::string_view colors) {
    return join({area(left, static_cast<unsigned>(colors.size())), spelledOut(colors)});
}

}  // namespace snip::test::pieces

#include "recorder/gif/GifFormat.h"

#include <algorithm>
#include <array>
#include <bit>
#include <iterator>
#include <string_view>

namespace snip::recorder::gif {
namespace {

constexpr unsigned ExtensionStart = 0x21;
constexpr unsigned PlaceStart = 0x2C;
constexpr unsigned FileEnd = 0x3B;
constexpr unsigned HasTable = 0x80;

void putByte(Bytes& out, unsigned value) { out.push_back(static_cast<std::byte>(value)); }

void putNumber(Bytes& out, std::uint32_t value) {
    putByte(out, value & 0xFF);
    putByte(out, value >> 8);
}

void putText(Bytes& out, std::string_view text) {
    std::ranges::transform(text, std::back_inserter(out),
                           [](char letter) { return static_cast<std::byte>(letter); });
}

// A table's length is a power of two, written as its number of bits less one. The first place
// is for the value that leaves a pixel as it is.
constexpr unsigned MostTableBits = 8;
constexpr unsigned tableBits(std::size_t colorCount) {
    return static_cast<unsigned>(std::max(1, static_cast<int>(std::bit_width(colorCount))));
}

void putTable(Bytes& out, const ColorTable& table, unsigned bits) {
    const std::size_t end = out.size() + (std::size_t{3} << bits);
    const auto putColor = [&out](Rgb color) {
        putByte(out, static_cast<unsigned>(redOf(color)));
        putByte(out, static_cast<unsigned>(greenOf(color)));
        putByte(out, static_cast<unsigned>(blueOf(color)));
    };
    putColor(0);
    std::ranges::for_each(table.colors(), putColor);
    out.resize(end);
}

void putArea(Bytes& out, const Area& area) {
    putByte(out, PlaceStart);
    putNumber(out, area.left);
    putNumber(out, area.top);
    putNumber(out, area.width());
    putNumber(out, area.height());
}

}  // namespace

void putStart(Bytes& out, std::uint32_t width, std::uint32_t height, const ColorTable& shared) {
    constexpr unsigned EightBitChannels = 7 << 4;
    putText(out, "GIF89a");
    putNumber(out, width);
    putNumber(out, height);
    putByte(out, HasTable | EightBitChannels | (MostTableBits - 1));
    putByte(out, 0);  // background
    putByte(out, 0);  // square pixels
    putTable(out, shared, MostTableBits);
}

void putRepeatForever(Bytes& out) {
    putByte(out, ExtensionStart);
    putByte(out, 0xFF);
    putByte(out, 11);
    putText(out, "NETSCAPE2.0");
    putByte(out, 3);
    putByte(out, 1);
    putNumber(out, 0);
    putByte(out, 0);
}

void putDelay(Bytes& out, Hundredths delay) {
    constexpr unsigned KeepPicture = 1 << 2;
    constexpr unsigned HasUnchangedValue = 1;
    putByte(out, ExtensionStart);
    putByte(out, 0xF9);
    putByte(out, 4);
    putByte(out, KeepPicture | HasUnchangedValue);
    putNumber(out, static_cast<std::uint32_t>(delay.count()));
    putByte(out, 0);  // the unchanged value
    putByte(out, 0);
}

void putPlace(Bytes& out, const Area& area) {
    putArea(out, area);
    putByte(out, 0);
}

void putPlace(Bytes& out, const Area& area, const ColorTable& own) {
    const unsigned bits = tableBits(own.colors().size());
    putArea(out, area);
    putByte(out, HasTable | (bits - 1));
    putTable(out, own, bits);
}

void putPause(Bytes& out, Hundredths delay) {
    constexpr std::array<unsigned, 5> OneUnchangedPixel = {2, 2, 0x44, 1, 0};
    putDelay(out, delay);
    putPlace(out, {0, 0, 1, 1});
    std::ranges::for_each(OneUnchangedPixel, [&out](unsigned value) { putByte(out, value); });
}

void putEnd(Bytes& out) { putByte(out, FileEnd); }

std::size_t roomForTable(std::size_t colorCount) { return std::size_t{3} << tableBits(colorCount); }

}  // namespace snip::recorder::gif

#include "Check.h"
#include "GifReader.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdio>
#include <initializer_list>
#include <span>
#include <string>
#include <string_view>
#include <vector>

using snip::test::Gif;
using snip::test::GifArea;
using snip::test::GifDisposal;
using snip::test::GifError;
using snip::test::GifFrame;
using snip::test::readGif;
using snip::test::throws;

namespace {

using Bytes = std::vector<std::byte>;

Bytes bytes(std::initializer_list<unsigned> values) {
    Bytes result;
    for (const unsigned value : values) {
        result.push_back(static_cast<std::byte>(value));
    }
    return result;
}

Bytes text(std::string_view characters) {
    const auto view = std::as_bytes(std::span(characters));
    return {view.begin(), view.end()};
}

Bytes join(std::initializer_list<Bytes> parts) {
    Bytes result;
    for (const Bytes& part : parts) {
        result.insert(result.end(), part.begin(), part.end());
    }
    return result;
}

// ---- Pieces of a GIF. The screen is four pixels in a row, each piece can be replaced. ----

const Bytes FourColors = bytes({255, 0, 0, 0, 255, 0, 0, 0, 255, 255, 255, 255});
const Bytes Screen = join({text("GIF89a"), bytes({4, 0, 1, 0, 0x81, 0, 0}), FourColors});
const Bytes ScreenWithoutTable = join({text("GIF89a"), bytes({4, 0, 1, 0, 0, 0, 0})});
const Bytes End = bytes({0x3B});
const Bytes LoopForever =
    join({bytes({0x21, 0xFF, 11}), text("NETSCAPE2.0"), bytes({3, 1, 0, 0, 0})});

Bytes control(unsigned packedByte, unsigned delay, unsigned transparentIndex = 0) {
    return bytes({0x21, 0xF9, 4, packedByte, delay % 256, delay / 256, transparentIndex, 0});
}

// The packed byte of a control: how the frame goes away, and whether it has a transparent index.
constexpr unsigned Keep = 1 << 2;
constexpr unsigned Clear = 2 << 2;
constexpr unsigned Restore = 3 << 2;
constexpr unsigned HasTransparent = 1;

struct Code {
    unsigned value;
    unsigned bits;
};

// Writes codes lowest bit first. The tests state every code's width themselves.
Bytes packed(const std::vector<Code>& codes) {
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
Bytes pieces(const Bytes& data) {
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

Bytes area(unsigned left, unsigned width, unsigned packedByte = 0) {
    return bytes({0x2C, left, 0, 0, 0, width % 256, width / 256, 1, 0, packedByte});
}

// How many bits the next code takes when every code so far was a single pixel.
unsigned nextBits(unsigned literalBits, std::size_t codesSoFar) {
    const std::size_t nextString =
        (std::size_t{1} << literalBits) + 2 + (codesSoFar > 0 ? codesSoFar - 1 : 0);
    return std::min(12U, static_cast<unsigned>(std::bit_width(nextString)));
}

// Picture data that spells out each pixel, so it holds no code that needs working out.
Bytes spelledOut(std::string_view colors, unsigned literalBits = 2) {
    constexpr std::string_view Names = "RGBW";
    const unsigned clear = 1U << literalBits;
    std::vector<Code> codes{{clear, literalBits + 1}};
    for (std::size_t i = 0; i < colors.size(); ++i) {
        codes.push_back({static_cast<unsigned>(Names.find(colors[i])), nextBits(literalBits, i)});
    }
    codes.push_back({clear + 1, nextBits(literalBits, colors.size())});
    return join({bytes({literalBits}), pieces(packed(codes))});
}

Bytes frame(unsigned left, std::string_view colors) {
    return join({area(left, static_cast<unsigned>(colors.size())), spelledOut(colors)});
}

// ---- Reading results ----

char nameOf(std::span<const std::byte> pixel) {
    struct Named {
        std::array<unsigned, 4> bgra;
        char name;
    };
    static constexpr std::array<Named, 5> Known{{{{0, 0, 255, 255}, 'R'},
                                                 {{0, 255, 0, 255}, 'G'},
                                                 {{255, 0, 0, 255}, 'B'},
                                                 {{255, 255, 255, 255}, 'W'},
                                                 {{0, 0, 0, 0}, '.'}}};
    const auto toNumber = [](std::byte value) { return std::to_integer<unsigned>(value); };
    const auto found = std::ranges::find_if(Known, [&](const Named& known) {
        return std::ranges::equal(pixel, known.bgra, {}, toNumber);
    });
    return found == Known.end() ? '?' : found->name;
}

// One letter per pixel, row after row; a full stop where nothing was drawn.
std::string picture(const GifFrame& shown) {
    std::string result;
    const auto pixels = shown.picture.pixels();
    for (std::size_t i = 0; i < pixels.size(); i += snip::Image::BytesPerPixel) {
        result.push_back(nameOf(pixels.subspan(i, snip::Image::BytesPerPixel)));
    }
    return result;
}

// Why the file was refused; empty when it wasn't.
std::string refusal(const Bytes& file) {
    try {
        (void)readGif(file);
    } catch (const GifError& error) {
        return error.what();
    }
    return {};
}

// ---- Tests ----

void readsAFileWorkedOutByHand() {
    // Green four times: clear 4, green 1, then 6, which is only being defined by this very
    // code (green green), then green 1. That fills the 3-bit codes, so the end code 5 has 4.
    //   4 + 1 * 8 + 6 * 64 + 1 * 512 + 5 * 4096 = 21388 = 0x538C
    const Bytes data = bytes({0x8C, 0x53});
    const Bytes file =
        join({Screen, control(Keep, 10), area(0, 4), bytes({2, 2}), data, bytes({0}), End});

    const Gif gif = readGif(file);
    CHECK(gif.width == 4);
    CHECK(gif.height == 1);
    CHECK(gif.sharedColors == 4);
    CHECK(!gif.loopCount);
    CHECK(gif.frames.size() == 1);
    const GifFrame& only = gif.frames.front();
    const GifArea whole{0, 0, 4, 1};
    CHECK(only.delay == 10);
    CHECK(only.disposal == GifDisposal::Keep);
    CHECK(only.area == whole);
    CHECK(!only.ownColors);
    CHECK(only.transparentPixels == 0);
    CHECK(only.bytesAfterEnd == 0);
    CHECK(picture(only) == "GGGG");

    // The other tests let packed() place the bits.
    const std::vector<Code> codes{{4, 3}, {1, 3}, {6, 3}, {1, 3}, {5, 4}};
    CHECK(packed(codes) == data);
}

void readsEveryLengthAndCodeSize() {
    // Every place where codes grow by a bit, with the end code just before and after it.
    constexpr unsigned Longest = 600;
    for (unsigned literalBits = 2; literalBits <= 8; ++literalBits) {
        std::string colors;
        for (unsigned length = 1; length <= Longest; ++length) {
            colors.push_back("RRGWB"[length % 5]);
            const Bytes screen =
                join({text("GIF89a"), bytes({length % 256, length / 256, 1, 0, 0x81, 0, 0}),
                      FourColors});
            const Gif gif =
                readGif(join({screen, area(0, length), spelledOut(colors, literalBits), End}));
            CHECK(picture(gif.frames.front()) == colors);
            CHECK(gif.frames.front().bytesAfterEnd == 0);
        }
    }
}

void keepsAFullTable() {
    // 4096 strings are defined and no more. The table then stays as it is, and codes stay at
    // 12 bits, until a clear code comes, however late.
    constexpr unsigned LastCode = 4095;
    constexpr unsigned MostBits = 12;
    for (unsigned literalBits = 2; literalBits <= 8; ++literalBits) {
        const unsigned clear = 1U << literalBits;
        const unsigned firstString = clear + 2;
        const unsigned filling = LastCode + 1 - firstString + 1;
        std::vector<Code> codes{{clear, literalBits + 1}};
        std::vector<unsigned> expected;
        for (unsigned i = 0; i < filling; ++i) {
            expected.push_back(i % 7 % 4);
            codes.push_back({expected.back(), nextBits(literalBits, i)});
        }
        // String n is pixels n and n + 1. The last one must not have changed the second time.
        for (const unsigned code : {LastCode, firstString, LastCode}) {
            codes.push_back({code, MostBits});
            const unsigned start = code - firstString;
            expected.push_back(start % 7 % 4);
            expected.push_back((start + 1) % 7 % 4);
        }
        codes.push_back({clear, MostBits});
        codes.push_back({3, literalBits + 1});
        expected.push_back(3);
        codes.push_back({clear + 1, literalBits + 1});

        const auto length = static_cast<unsigned>(expected.size());
        const Bytes screen = join(
            {text("GIF89a"), bytes({length % 256, length / 256, 1, 0, 0x81, 0, 0}), FourColors});
        const Gif gif = readGif(
            join({screen, area(0, length), bytes({literalBits}), pieces(packed(codes)), End}));
        std::string colors;
        for (const unsigned color : expected) {
            colors.push_back("RGBW"[color]);
        }
        CHECK(picture(gif.frames.front()) == colors);
    }
}

void putsFramesTogether() {
    const Gif gif = readGif(join({Screen, control(Keep, 5), frame(1, "RR"), control(Clear, 6),
                                  frame(2, "GG"), control(Restore, 7), frame(0, "B"), control(0, 8),
                                  frame(1, "W"), frame(3, "R"), End}));
    CHECK(gif.frames.size() == 5);
    CHECK(picture(gif.frames[0]) == ".RR.");  // nothing drawn is clear, not black
    CHECK(picture(gif.frames[1]) == ".RGG");
    CHECK(picture(gif.frames[2]) == "BR..");  // the second frame's area was emptied first
    CHECK(picture(gif.frames[3]) == ".W..");  // the blue is gone again
    CHECK(picture(gif.frames[4]) == ".W.R");
    CHECK(gif.frames[1].disposal == GifDisposal::Clear);
    CHECK(gif.frames[2].disposal == GifDisposal::Restore);
    CHECK(gif.frames[3].disposal == GifDisposal::Unspecified);
    CHECK(gif.frames[4].delay == 0);  // a control counts for one frame only
}

void restoresABlankScreen() {
    const Gif gif = readGif(join({Screen, control(Restore, 5), frame(0, "RRRR"),
                                  control(Restore, 5), frame(1, "G"), frame(2, "B"), End}));
    CHECK(picture(gif.frames[1]) == ".G..");
    CHECK(picture(gif.frames[2]) == "..B.");
}

void leavesTransparentPixels() {
    const Gif gif = readGif(
        join({Screen, frame(0, "RRRR"), control(HasTransparent, 5, 1), frame(0, "BGGW"), End}));
    CHECK(picture(gif.frames[1]) == "BRRW");
    CHECK(gif.frames[1].transparentPixels == 2);
    CHECK(gif.frames[0].transparentPixels == 0);
}

void readsATablePerFrame() {
    // Two colors of its own: blue and white. The transparent index lies past them, as
    // Pillow writes it, which is fine because it is never looked up.
    const Bytes own =
        join({area(0, 3, 0x80), bytes({0, 0, 255, 255, 255, 255}), spelledOut("RGB")});
    const Gif gif = readGif(join({ScreenWithoutTable, control(HasTransparent, 5, 2), own, End}));
    CHECK(!gif.sharedColors);
    CHECK(gif.frames.front().ownColors == 2);
    CHECK(gif.frames.front().transparentPixels == 1);
    CHECK(picture(gif.frames.front()) == "BW..");
}

void readsLoopCountAndSkipsNotes() {
    const Bytes loopTwice =
        join({bytes({0x21, 0xFF, 11}), text("NETSCAPE2.0"), bytes({3, 1, 2, 1, 0})});
    const Bytes otherApp =
        join({bytes({0x21, 0xFF, 11}), text("SOMETHING10"), bytes({2, 7, 7, 1, 7, 0})});
    const Bytes comment = join({bytes({0x21, 0xFE, 2}), text("hi"), bytes({0})});
    CHECK(readGif(join({Screen, LoopForever, frame(0, "R"), End})).loopCount == 0);
    CHECK(readGif(join({Screen, comment, loopTwice, otherApp, frame(0, "R"), comment, End}))
              .loopCount == 258);
}

void showsWhatIsLegalButUnwanted() {
    for (const unsigned delay : {0U, 1U, 2U, 65535U}) {
        const Gif gif = readGif(join({Screen, control(Keep, delay), frame(0, "R"), End}));
        CHECK(gif.frames.front().delay == delay);
        CHECK(gif.frames.front().browsersSlowItDown() == (delay < 2));
    }
    Bytes data = packed({{4, 3}, {0, 3}, {5, 3}});
    data.push_back(std::byte{0});
    const Gif gif = readGif(join({Screen, area(0, 1), bytes({2}), pieces(data), End}));
    CHECK(gif.frames.front().bytesAfterEnd == 1);
}

void refusesBrokenPictureData() {
    constexpr std::string_view TooMany = "A frame has too many pixels or no end code";
    constexpr std::string_view NoEnd = "Picture data ends without an end code";
    constexpr std::string_view Undefined = "Picture data uses a code before it is defined";
    const auto refused = [](const std::vector<Code>& codes) {
        return refusal(join({Screen, area(0, 4), bytes({2}), pieces(packed(codes)), End}));
    };
    CHECK(refused({{4, 3}, {1, 3}, {6, 3}, {1, 3}, {5, 4}}).empty());
    CHECK(refused({{4, 3}, {1, 3}, {6, 3}, {5, 3}}) == "A frame has too few pixels");
    CHECK(refused({{4, 3}, {1, 3}, {6, 3}, {6, 3}, {5, 4}}) == TooMany);
    CHECK(refused({{4, 3}, {1, 3}, {6, 3}, {1, 3}}) == TooMany);  // the empty bits read as 0
    CHECK(refused({{4, 3}, {1, 3}}) == NoEnd);
    CHECK(refused({{4, 3}, {1, 3}, {7, 3}, {1, 3}, {5, 4}}) == Undefined);
    CHECK(refused({{4, 3}, {6, 3}, {1, 3}, {1, 3}, {5, 4}}) == Undefined);
    CHECK(refused({{4, 3}, {1, 3}, {6, 3}, {4, 3}, {6, 3}, {5, 3}}) == Undefined);  // cleared
    CHECK(refused({{1, 3}, {6, 3}, {1, 3}, {5, 4}}) ==
          "Picture data doesn't start with a clear code");
    // An end code written one bit too narrow, the classic mistake when codes grow on the last
    // pixel. It only shows when that bit would have started a new byte, hence the clear codes.
    CHECK(refused({{4, 3}, {4, 3}, {4, 3}, {4, 3}, {1, 3}, {6, 3}, {1, 3}, {5, 4}}).empty());
    CHECK(refused({{4, 3}, {4, 3}, {4, 3}, {4, 3}, {1, 3}, {6, 3}, {1, 3}, {5, 3}}) == NoEnd);
}

void refusesBrokenBlocks() {
    const Bytes one = frame(0, "R");
    const auto withData = [](unsigned literalBits) {
        return join({Screen, area(0, 1), bytes({literalBits}),
                     pieces(packed({{4, 3}, {0, 3}, {5, 3}})), End});
    };
    struct Case {
        const char* reason;
        Bytes file;
    };
    const std::vector<Case> cases{
        {"Not a GIF89a file",
         join({text("GIF87a"), bytes({4, 0, 1, 0, 0x81, 0, 0}), FourColors, one, End})},
        {"The screen has no size",
         join({text("GIF89a"), bytes({0, 0, 1, 0, 0x81, 0, 0}), FourColors, one, End})},
        {"Pixels aren't square",
         join({text("GIF89a"), bytes({4, 0, 1, 0, 0x81, 0, 50}), FourColors, one, End})},
        {"The background is outside the color table",
         join({text("GIF89a"), bytes({4, 0, 1, 0, 0x81, 4, 0}), FourColors, one, End})},
        {"A frame has no color table", join({ScreenWithoutTable, one, End})},
        {"The file has no frames", join({Screen, End})},
        {"The trailer is missing", join({Screen, one})},
        {"Bytes follow the trailer", join({Screen, one, End, bytes({0})})},
        {"Bytes follow the trailer", join({Screen, one, End, End})},
        {"A frame reaches outside the screen", join({Screen, frame(3, "RR"), End})},
        {"A frame reaches outside the screen",
         join({Screen, bytes({0x2C, 0, 0, 1, 0, 1, 0, 1, 0, 0}), spelledOut("R"), End})},
        {"A frame has no size", join({Screen, frame(0, ""), End})},
        {"Interlacing isn't supported", join({Screen, area(0, 1, 0x40), spelledOut("R"), End})},
        {"A frame uses reserved bits", join({Screen, area(0, 1, 0x08), spelledOut("R"), End})},
        {"Picture data has a code size outside 2 to 8", withData(1)},
        {"Picture data has a code size outside 2 to 8", withData(9)},
        {"A pixel uses a color outside the table",
         join({Screen, area(0, 1, 0x80), bytes({0, 0, 0, 0, 0, 0}), spelledOut("B"), End})},
        {"A graphic control has the wrong size",
         join({Screen, bytes({0x21, 0xF9, 5, 0, 0, 0, 0, 0, 0}), one, End})},
        {"A graphic control doesn't end where it should",
         join({Screen, bytes({0x21, 0xF9, 4, 0, 0, 0, 0, 1, 1, 0}), one, End})},
        {"A graphic control uses reserved bits", join({Screen, control(0x20, 5), one, End})},
        {"Unknown disposal", join({Screen, control(4 << 2, 5), one, End})},
        {"A frame that waits for a key isn't supported", join({Screen, control(2, 5), one, End})},
        {"A graphic control isn't followed by its frame",
         join({Screen, control(0, 5), control(0, 5), one, End})},
        {"A graphic control isn't followed by its frame",
         join({Screen, control(0, 5), LoopForever, one, End})},
        {"A graphic control isn't followed by its frame", join({Screen, one, control(0, 5), End})},
        {"The loop count is given twice", join({Screen, LoopForever, LoopForever, one, End})},
        {"The loop count comes after a frame", join({Screen, one, LoopForever, End})},
        {"The loop block has the wrong size",
         join({Screen, bytes({0x21, 0xFF, 11}), text("NETSCAPE2.0"), bytes({4, 1, 0, 0, 0, 0}), one,
               End})},
        {"The loop block holds something else",
         join({Screen, bytes({0x21, 0xFF, 11}), text("NETSCAPE2.0"), bytes({3, 2, 0, 0, 0}), one,
               End})},
        {"The loop block doesn't end where it should",
         join({Screen, bytes({0x21, 0xFF, 11}), text("NETSCAPE2.0"), bytes({3, 1, 0, 0, 1, 1, 0}),
               one, End})},
        {"An application block has the wrong size",
         join({Screen, bytes({0x21, 0xFF, 3, 1, 1, 1, 0}), one, End})},
        {"Plain text isn't supported", join({Screen, bytes({0x21, 0x01, 1, 1, 0}), one, End})},
        {"An extension of an unknown kind", join({Screen, bytes({0x21, 0x02, 0}), one, End})},
        {"A block of an unknown kind", join({Screen, bytes({0}), one, End})},
    };
    for (const Case& broken : cases) {
        const std::string found = refusal(broken.file);
        CHECK(found == broken.reason);
        if (found != broken.reason) {
            std::fprintf(stderr, "  expected \"%s\", got \"%s\"\n", broken.reason, found.c_str());
        }
    }
}

// Written by Pillow 13.0: 5 by 4, looping 3 times, three frames with tables of their own,
// partial frames, transparency, and a middle frame that goes back to what was before it.
const Bytes PillowFile = bytes(
    {71,  73, 70,  56,  57,  97,  5,   0,   4,   0,   129, 0,   0,   255, 0,   0,   0,   255, 0,
     0,   0,  255, 255, 255, 255, 33,  255, 11,  78,  69,  84,  83,  67,  65,  80,  69,  50,  46,
     48,  3,  1,   3,   0,   0,   33,  249, 4,   4,   10,  0,   0,   0,   44,  0,   0,   0,   0,
     5,   0,  4,   0,   0,   8,   18,  0,   1,   4,   16,  48,  64,  96,  128, 131, 3,   5,   40,
     36,  8,  160, 224, 128, 128, 0,   33,  249, 4,   13,  2,   0,   4,   0,   44,  1,   0,   1,
     0,   2,  0,   2,   0,   129, 255, 0,   0,   0,   255, 0,   0,   0,   255, 255, 255, 255, 8,
     7,   0,  5,   12,  24,  0,   32,  32,  0,   33,  249, 4,   5,   1,   0,   4,   0,   44,  1,
     0,   1,  0,   4,   0,   3,   0,   129, 255, 0,   0,   0,   255, 0,   0,   0,   255, 255, 255,
     255, 8,  13,  0,   3,   4,   32,  64,  64,  128, 0,   130, 8,   3,   4,   4,   0,   59});

// Written by gifsicle 1.92: 6 by 3, looping forever, with every kind of disposal.
const Bytes GifsicleFile = bytes(
    {71,  73,  70,  56,  57,  97,  6,   0,   3,   0,   242, 0,  0,   255, 0,  0,   0,  255, 0,
     0,   0,   255, 255, 255, 255, 128, 128, 128, 0,   0,   0,  0,   0,   0,  0,   0,  0,   33,
     255, 11,  78,  69,  84,  83,  67,  65,  80,  69,  50,  46, 48,  3,   1,  0,   0,  0,   33,
     249, 4,   5,   4,   0,   4,   0,   44,  0,   0,   0,   0,  6,   0,   3,  0,   0,  3,   10,
     8,   33,  163, 34,  132, 188, 70,  192, 8,   9,   0,   33, 249, 4,   9,  5,   0,  4,   0,
     44,  1,   0,   1,   0,   3,   0,   2,   0,   0,   3,   4,  72,  51,  65, 145, 0,  33,  249,
     4,   13,  6,   0,   4,   0,   44,  4,   0,   0,   0,   2,  0,   2,   0,  0,   3,  3,   40,
     66,  144, 0,   33,  249, 4,   1,   7,   0,   4,   0,   44, 2,   0,   2,  0,   3,  0,   1,
     0,   0,   3,   3,   56,  52,  9,   0,   33,  249, 4,   5,  8,   0,   4,  0,   44, 0,   0,
     0,   0,   1,   0,   1,   0,   0,   2,   2,   76,  1,   0,  59});

void readsFilesFromOtherPrograms() {
    const Gif pillow = readGif(PillowFile);
    CHECK(pillow.loopCount == 3);
    CHECK(pillow.frames.size() == 3);
    CHECK(picture(pillow.frames[0]) ==
          "RGBWR"
          "GGGGG"
          "BBBBB"
          "WRWRW");
    CHECK(pillow.frames[0].delay == 10);
    CHECK(pillow.frames[0].disposal == GifDisposal::Keep);
    CHECK(picture(pillow.frames[1]) ==
          "RGBWR"
          "GBWGG"
          "BWRBB"
          "WRWRW");
    CHECK(pillow.frames[1].delay == 2);
    CHECK(pillow.frames[1].disposal == GifDisposal::Restore);
    CHECK(picture(pillow.frames[2]) ==
          "RGBWR"
          "GGGGG"
          "BBBBB"
          "WRWRG");
    CHECK(pillow.frames[2].delay == 1);
    CHECK(pillow.frames[2].disposal == GifDisposal::Keep);
    const Gif gifsicle = readGif(GifsicleFile);
    CHECK(gifsicle.loopCount == 0);
    CHECK(gifsicle.frames.size() == 5);
    CHECK(picture(gifsicle.frames[0]) ==
          "RGBWRG"
          "BB..BB"
          "WR.RWG");
    CHECK(gifsicle.frames[0].delay == 4);
    CHECK(gifsicle.frames[0].disposal == GifDisposal::Keep);
    CHECK(picture(gifsicle.frames[1]) ==
          "RGBWRG"
          "BBWWBB"
          "WG.GWG");
    CHECK(gifsicle.frames[1].delay == 5);
    CHECK(gifsicle.frames[1].disposal == GifDisposal::Clear);
    CHECK(picture(gifsicle.frames[2]) ==
          "RGBWBB"
          "B...BR"
          "W...WG");
    CHECK(gifsicle.frames[2].delay == 6);
    CHECK(gifsicle.frames[2].disposal == GifDisposal::Restore);
    CHECK(picture(gifsicle.frames[3]) ==
          "RGBWRG"
          "B...BB"
          "W.W.WG");
    CHECK(gifsicle.frames[3].delay == 7);
    CHECK(gifsicle.frames[3].disposal == GifDisposal::Unspecified);
    // The white pixels of the frame before stay. gifsicle, ffmpeg and ImageMagick agree;
    // Pillow carries the disposal of an earlier frame over to one that names none.
    CHECK(picture(gifsicle.frames[4]) ==
          "GGBWRG"
          "B...BB"
          "W.W.WG");
    CHECK(gifsicle.frames[4].delay == 8);
    CHECK(gifsicle.frames[4].disposal == GifDisposal::Keep);
}

void refusesEveryCutOffFile() {
    for (const Bytes& file : {PillowFile, GifsicleFile}) {
        for (std::size_t length = 0; length < file.size(); ++length) {
            const Bytes cut(file.begin(), file.begin() + static_cast<std::ptrdiff_t>(length));
            CHECK(throws<GifError>([&] { (void)readGif(cut); }));
        }
    }
}

void survivesAnyFlippedBit() {
    // Read it or refuse it, but nothing else: no crash and no other exception.
    constexpr unsigned BitsPerByte = 8;
    for (const Bytes& file : {PillowFile, GifsicleFile}) {
        for (std::size_t bit = 0; bit < file.size() * BitsPerByte; ++bit) {
            Bytes changed = file;
            changed[bit / BitsPerByte] ^= std::byte{1} << (bit % BitsPerByte);
            (void)refusal(changed);
        }
    }
}

}  // namespace

int main() {
    readsAFileWorkedOutByHand();
    readsEveryLengthAndCodeSize();
    keepsAFullTable();
    putsFramesTogether();
    restoresABlankScreen();
    leavesTransparentPixels();
    readsATablePerFrame();
    readsLoopCountAndSkipsNotes();
    showsWhatIsLegalButUnwanted();
    refusesBrokenPictureData();
    refusesBrokenBlocks();
    readsFilesFromOtherPrograms();
    refusesEveryCutOffFile();
    survivesAnyFlippedBit();
    return snip::test::checkResult();
}

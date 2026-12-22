#include "GifReader.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace snip::test {
namespace {

using Bytes = std::span<const std::byte>;

constexpr std::string_view Signature = "GIF89a";

// What a block starts with.
constexpr std::uint32_t ExtensionStart = 0x21;
constexpr std::uint32_t FrameStart = 0x2C;
constexpr std::uint32_t Trailer = 0x3B;

// What kind of extension it is.
constexpr std::uint32_t PlainText = 0x01;
constexpr std::uint32_t GraphicControl = 0xF9;
constexpr std::uint32_t Comment = 0xFE;
constexpr std::uint32_t Application = 0xFF;

constexpr std::uint32_t GraphicControlSize = 4;
constexpr std::uint32_t ApplicationNameSize = 11;
constexpr std::string_view LoopName = "NETSCAPE2.0";
constexpr std::uint32_t LoopDataSize = 3;
constexpr std::uint32_t LoopDataKind = 1;

// The packed byte of the screen and of a frame.
constexpr std::uint32_t TableFollows = 0x80;
constexpr std::uint32_t Interlaced = 0x40;
constexpr std::uint32_t TableSizeBits = 0x07;
constexpr std::uint32_t FrameReservedBits = 0x18;

// The packed byte of a graphic control.
constexpr std::uint32_t ControlReservedBits = 0xE0;
constexpr std::uint32_t DisposalShift = 2;
constexpr std::uint32_t DisposalBits = 0x07;
constexpr std::uint32_t WaitForKey = 0x02;
constexpr std::uint32_t HasTransparentIndex = 0x01;

constexpr std::uint32_t SquarePixels = 49;  // (49 + 15) / 64 is 1
constexpr std::size_t BytesPerColor = 3;
constexpr std::byte Opaque{0xFF};

constexpr std::uint32_t BitsPerByte = 8;
constexpr std::uint32_t MinLiteralBits = 2;
constexpr std::uint32_t MaxLiteralBits = 8;
constexpr std::uint32_t MaxCodeBits = 12;
constexpr std::size_t MaxCodes = std::size_t{1} << MaxCodeBits;

[[noreturn]] void fail(const char* reason) {
    throw GifError(reason);
}

void require(bool condition, const char* reason) {
    if (!condition) {
        fail(reason);
    }
}

bool sameText(Bytes bytes, std::string_view text) {
    return std::ranges::equal(bytes, std::as_bytes(std::span(text)));
}

// Hands out the file from front to back.
class ByteSource {
public:
    explicit ByteSource(Bytes bytes) noexcept : rest_(bytes) {}

    [[nodiscard]] bool atEnd() const noexcept { return rest_.empty(); }

    Bytes take(std::size_t count) {
        require(count <= rest_.size(), "The file ends in the middle of a block");
        const Bytes taken = rest_.first(count);
        rest_ = rest_.subspan(count);
        return taken;
    }

    std::uint32_t byte() { return std::to_integer<std::uint32_t>(take(1).front()); }

    std::uint32_t word() {
        const std::uint32_t low = byte();
        const std::uint32_t high = byte();
        return low | (high << BitsPerByte);
    }

    // Data cut into pieces of 1 to 255 bytes, each after its length, up to a length of 0.
    std::vector<std::byte> pieces() {
        std::vector<std::byte> joined;
        for (std::uint32_t length = byte(); length != 0; length = byte()) {
            const Bytes piece = take(length);
            joined.insert(joined.end(), piece.begin(), piece.end());
        }
        return joined;
    }

private:
    Bytes rest_;
};

// Hands out codes, lowest bit first.
class BitSource {
public:
    explicit BitSource(Bytes bytes) noexcept : bytes_(bytes) {}

    std::uint32_t take(std::uint32_t count) {
        require(position_ + count <= bytes_.size() * BitsPerByte,
                "Picture data ends without an end code");
        std::uint32_t value = 0;
        for (std::uint32_t bit = 0; bit < count; ++bit) {
            const std::byte shifted = bytes_[position_ / BitsPerByte] >> (position_ % BitsPerByte);
            value |= std::to_integer<std::uint32_t>(shifted & std::byte{1}) << bit;
            ++position_;
        }
        return value;
    }

    // Whole bytes only: up to 7 bits are left when the last byte wasn't filled.
    [[nodiscard]] std::size_t bytesLeft() const noexcept {
        return bytes_.size() - (position_ + BitsPerByte - 1) / BitsPerByte;
    }

private:
    Bytes bytes_;
    std::size_t position_ = 0;  // in bits
};

// Turns codes into color numbers. Every string a code can stand for is the string before
// it plus one more pixel, and those lie side by side in what is already unpacked. So the
// code table only remembers where its strings are.
class Unpacker {
public:
    Unpacker(Bytes packed, std::uint32_t literalBits, std::size_t pixelCount)
        : codes_(packed),
          pixelCount_(pixelCount),
          literalBits_(literalBits),
          clearCode_(1U << literalBits),
          endCode_(clearCode_ + 1),
          firstString_(clearCode_ + 2) {
        startTable();
    }

    std::vector<std::uint8_t> unpack() {
        require(codes_.take(codeBits_) == clearCode_,
                "Picture data doesn't start with a clear code");
        for (auto code = codes_.take(codeBits_); code != endCode_; code = codes_.take(codeBits_)) {
            if (code == clearCode_) {
                startTable();
            } else {
                unpackString(code);
            }
        }
        require(pixels_.size() == pixelCount_, "A frame has too few pixels");
        return std::move(pixels_);
    }

    [[nodiscard]] std::size_t bytesAfterEnd() const noexcept { return codes_.bytesLeft(); }

private:
    struct String {
        std::size_t start = 0;
        std::size_t length = 0;
    };

    void startTable() {
        strings_.clear();
        last_.reset();
        codeBits_ = literalBits_ + 1;
    }

    void unpackString(std::uint32_t code) {
        // The new string ends with the first pixel of the one about to be written. That is
        // also right when the code asks for the new string itself.
        if (last_ && firstString_ + strings_.size() < MaxCodes) {
            strings_.push_back({last_->start, last_->length + 1});
        }
        last_ = code < clearCode_ ? writeLiteral(code) : writeCopy(code);
        if (firstString_ + strings_.size() == std::size_t{1} << codeBits_ &&
            codeBits_ < MaxCodeBits) {
            ++codeBits_;
        }
    }

    String writeLiteral(std::uint32_t code) {
        const String written{pixels_.size(), 1};
        requireRoom(written.length);
        pixels_.push_back(static_cast<std::uint8_t>(code));
        return written;
    }

    String writeCopy(std::uint32_t code) {
        const std::size_t index = code - firstString_;
        require(index < strings_.size(), "Picture data uses a code before it is defined");
        const String source = strings_[index];
        const String written{pixels_.size(), source.length};
        requireRoom(written.length);
        // One at a time: the string may run into the pixels being written.
        for (std::size_t i = 0; i < source.length; ++i) {
            const std::uint8_t pixel = pixels_[source.start + i];
            pixels_.push_back(pixel);
        }
        return written;
    }

    void requireRoom(std::size_t length) const {
        require(length <= pixelCount_ - pixels_.size(),
                "A frame has too many pixels or no end code");
    }

    BitSource codes_;
    std::size_t pixelCount_;
    std::uint32_t literalBits_;
    std::uint32_t clearCode_;
    std::uint32_t endCode_;
    std::uint32_t firstString_;
    std::uint32_t codeBits_ = 0;
    std::vector<String> strings_;
    std::optional<String> last_;
    std::vector<std::uint8_t> pixels_;
};

std::span<std::byte> pixelsAt(Image& image, std::size_t x, std::size_t y, std::size_t count) {
    return image.pixels().subspan(y * image.stride() + x * Image::BytesPerPixel,
                                  count * Image::BytesPerPixel);
}

void clearArea(Image& screen, const GifArea& area) {
    for (std::uint32_t y = 0; y < area.height; ++y) {
        std::ranges::fill(pixelsAt(screen, area.left, area.top + y, area.width), std::byte{0});
    }
}

class Reader {
public:
    explicit Reader(Bytes file) noexcept : source_(file) {}

    Gif read() {
        readScreen();
        for (auto start = nextStart(); start != Trailer; start = nextStart()) {
            readBlock(start);
        }
        require(!control_, "A graphic control isn't followed by its frame");
        require(source_.atEnd(), "Bytes follow the trailer");
        require(!gif_.frames.empty(), "The file has no frames");
        return std::move(gif_);
    }

private:
    struct Control {
        std::uint32_t delay = 0;
        GifDisposal disposal = GifDisposal::Unspecified;
        std::optional<std::uint32_t> transparentIndex;
    };

    void readScreen() {
        require(sameText(source_.take(Signature.size()), Signature), "Not a GIF89a file");
        gif_.width = source_.word();
        gif_.height = source_.word();
        require(gif_.width != 0 && gif_.height != 0, "The screen has no size");
        const std::uint32_t packed = source_.byte();
        const std::uint32_t background = source_.byte();
        const std::uint32_t pixelShape = source_.byte();
        require(pixelShape == 0 || pixelShape == SquarePixels, "Pixels aren't square");
        if ((packed & TableFollows) != 0) {
            sharedTable_ = readTable(packed);
            gif_.sharedColors = sharedTable_.size() / BytesPerColor;
            require(background < *gif_.sharedColors, "The background is outside the color table");
        }
        screen_ = Image(gif_.width, gif_.height);
    }

    Bytes readTable(std::uint32_t packed) {
        const std::size_t colors = std::size_t{2} << (packed & TableSizeBits);
        return source_.take(colors * BytesPerColor);
    }

    std::uint32_t nextStart() {
        require(!source_.atEnd(), "The trailer is missing");
        return source_.byte();
    }

    void readBlock(std::uint32_t start) {
        if (start == FrameStart) {
            readFrame();
            return;
        }
        require(!control_, "A graphic control isn't followed by its frame");
        require(start == ExtensionStart, "A block of an unknown kind");
        readExtension();
    }

    void readExtension() {
        switch (source_.byte()) {
        case GraphicControl:
            readControl();
            break;
        case Application:
            readApplication();
            break;
        case Comment:
            (void)source_.pieces();
            break;
        case PlainText:
            fail("Plain text isn't supported");
        default:
            fail("An extension of an unknown kind");
        }
    }

    void readControl() {
        require(source_.byte() == GraphicControlSize, "A graphic control has the wrong size");
        const std::uint32_t packed = source_.byte();
        const std::uint32_t delay = source_.word();
        const std::uint32_t transparentIndex = source_.byte();
        require(source_.byte() == 0, "A graphic control doesn't end where it should");

        require((packed & ControlReservedBits) == 0, "A graphic control uses reserved bits");
        require((packed & WaitForKey) == 0, "A frame that waits for a key isn't supported");
        const std::uint32_t disposal = (packed >> DisposalShift) & DisposalBits;
        require(disposal <= static_cast<std::uint32_t>(GifDisposal::Restore), "Unknown disposal");

        control_ = Control{delay, static_cast<GifDisposal>(disposal), std::nullopt};
        if ((packed & HasTransparentIndex) != 0) {
            control_->transparentIndex = transparentIndex;
        }
    }

    void readApplication() {
        require(source_.byte() == ApplicationNameSize, "An application block has the wrong size");
        if (sameText(source_.take(ApplicationNameSize), LoopName)) {
            readLoop();
        } else {
            (void)source_.pieces();
        }
    }

    void readLoop() {
        require(!gif_.loopCount, "The loop count is given twice");
        require(gif_.frames.empty(), "The loop count comes after a frame");
        require(source_.byte() == LoopDataSize, "The loop block has the wrong size");
        require(source_.byte() == LoopDataKind, "The loop block holds something else");
        gif_.loopCount = source_.word();
        require(source_.byte() == 0, "The loop block doesn't end where it should");
    }

    void readFrame() {
        const Control control = std::exchange(control_, std::nullopt).value_or(Control{});
        GifFrame frame;
        frame.delay = control.delay;
        frame.disposal = control.disposal;
        frame.area = readArea();

        const std::uint32_t packed = source_.byte();
        require((packed & Interlaced) == 0, "Interlacing isn't supported");
        require((packed & FrameReservedBits) == 0, "A frame uses reserved bits");
        Bytes table = sharedTable_;
        if ((packed & TableFollows) != 0) {
            table = readTable(packed);
            frame.ownColors = table.size() / BytesPerColor;
        }
        require(!table.empty(), "A frame has no color table");

        const std::vector<std::uint8_t> pixels = readPixels(frame);
        removeLastFrame();
        screenBefore_ = screen_;
        draw(pixels, frame.area, table, control.transparentIndex);
        if (control.transparentIndex) {
            frame.transparentPixels =
                static_cast<std::size_t>(std::ranges::count(pixels, *control.transparentIndex));
        }
        frame.picture = screen_;
        gif_.frames.push_back(std::move(frame));
    }

    GifArea readArea() {
        GifArea area;
        area.left = source_.word();
        area.top = source_.word();
        area.width = source_.word();
        area.height = source_.word();
        require(area.width != 0 && area.height != 0, "A frame has no size");
        require(area.left + area.width <= gif_.width && area.top + area.height <= gif_.height,
                "A frame reaches outside the screen");
        return area;
    }

    std::vector<std::uint8_t> readPixels(GifFrame& frame) {
        const std::uint32_t literalBits = source_.byte();
        require(literalBits >= MinLiteralBits && literalBits <= MaxLiteralBits,
                "Picture data has a code size outside 2 to 8");
        const std::vector<std::byte> packed = source_.pieces();
        Unpacker unpacker(packed, literalBits, std::size_t{frame.area.width} * frame.area.height);
        std::vector<std::uint8_t> pixels = unpacker.unpack();
        frame.bytesAfterEnd = unpacker.bytesAfterEnd();
        return pixels;
    }

    void removeLastFrame() {
        if (gif_.frames.empty()) {
            return;
        }
        const GifFrame& last = gif_.frames.back();
        if (last.disposal == GifDisposal::Clear) {
            clearArea(screen_, last.area);
        } else if (last.disposal == GifDisposal::Restore) {
            screen_ = screenBefore_;
        }
    }

    void draw(std::span<const std::uint8_t> pixels, const GifArea& area, Bytes table,
              std::optional<std::uint32_t> transparentIndex) {
        for (std::size_t i = 0; i < pixels.size(); ++i) {
            if (pixels[i] == transparentIndex) {
                continue;
            }
            const std::size_t entry = pixels[i] * BytesPerColor;
            require(entry < table.size(), "A pixel uses a color outside the table");
            const auto target =
                pixelsAt(screen_, area.left + i % area.width, area.top + i / area.width, 1);
            target[0] = table[entry + 2];
            target[1] = table[entry + 1];
            target[2] = table[entry];
            target[3] = Opaque;
        }
    }

    ByteSource source_;
    Bytes sharedTable_;
    std::optional<Control> control_;  // waits for the frame it belongs to
    Image screen_;
    Image screenBefore_;  // before the last frame was drawn
    Gif gif_;
};

}  // namespace

Gif readGif(std::span<const std::byte> file) {
    return Reader(file).read();
}

}  // namespace snip::test

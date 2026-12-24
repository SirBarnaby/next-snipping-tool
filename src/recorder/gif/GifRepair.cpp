#include "recorder/gif/GifRepair.h"

#include <cstddef>
#include <fstream>
#include <ios>
#include <optional>
#include <system_error>

namespace snip::recorder::gif {
namespace {

constexpr int ExtensionStart = 0x21;
constexpr int FrameStart = 0x2C;
constexpr int FileEnd = 0x3B;

// Reads the parts of the file one after the other. Every function returns false where the file
// ends too early.
class Parts {
public:
    explicit Parts(std::istream& in) : in_(in) {}

    [[nodiscard]] std::optional<int> next() {
        const int value = in_.get();
        if (!in_) {
            return std::nullopt;
        }
        ++position_;
        return value;
    }

    bool skip(std::uint64_t count) {
        in_.ignore(static_cast<std::streamsize>(count));
        position_ += static_cast<std::uint64_t>(in_.gcount());
        return static_cast<std::uint64_t>(in_.gcount()) == count;
    }

    // Pieces of data, each after its length, up to an empty one.
    bool skipPieces() {
        for (auto length = next(); length; length = next()) {
            if (*length == 0) {
                return true;
            }
            if (!skip(static_cast<std::uint64_t>(*length))) {
                return false;
            }
        }
        return false;
    }

    // Everything before the first block.
    bool skipStart() {
        constexpr std::uint64_t SignatureAndSize = 10;
        constexpr std::uint64_t BackgroundAndShape = 2;
        return skip(SignatureAndSize) && skipTable(BackgroundAndShape);
    }

    bool skipExtension() { return skip(1) && skipPieces(); }

    bool skipFrame() {
        constexpr std::uint64_t Place = 8;
        constexpr std::uint64_t CodeSize = 1;
        return skip(Place) && skipTable(0) && skip(CodeSize) && skipPieces();
    }

    [[nodiscard]] std::uint64_t position() const noexcept { return position_; }

private:
    // The byte that says whether there is a color table, `between` more, and the table.
    bool skipTable(std::uint64_t between) {
        constexpr int HasTable = 0x80;
        constexpr int SizeBits = 0x07;
        const auto packed = next();
        if (!packed || !skip(between)) {
            return false;
        }
        return (*packed & HasTable) == 0 || skip(std::uint64_t{6} << (*packed & SizeBits));
    }

    std::istream& in_;
    std::uint64_t position_ = 0;
};

[[noreturn]] void fail(const char* what) {
    throw std::system_error(std::make_error_code(std::errc::io_error), what);
}

struct WholeFrames {
    std::uint64_t length = 0;
    bool hasEnd = false;
};

WholeFrames wholeFramesOf(std::istream& gif) {
    Parts parts(gif);
    if (!parts.skipStart()) {
        return {};
    }
    std::uint64_t whole = 0;   // up to a frame that something sensible or nothing follows
    std::uint64_t latest = 0;  // up to the latest frame
    while (const auto start = parts.next()) {
        if (*start != ExtensionStart && *start != FrameStart && *start != FileEnd) {
            // After a power cut the end of a file can be anything, and the latest frame may
            // already be part of that.
            return {.length = whole};
        }
        whole = latest;
        if (*start == FileEnd) {
            return {.length = whole, .hasEnd = true};
        }
        if (*start == ExtensionStart ? !parts.skipExtension() : !parts.skipFrame()) {
            return {.length = whole};
        }
        if (*start == FrameStart) {
            latest = parts.position();
        }
    }
    return {.length = latest};
}

}  // namespace

std::uint64_t wholeFramesLength(std::istream& gif) { return wholeFramesOf(gif).length; }

bool isComplete(std::istream& gif) {
    const WholeFrames found = wholeFramesOf(gif);
    return found.length > 0 && found.hasEnd;
}

bool finishGif(const std::filesystem::path& file) {
    std::uint64_t length = 0;
    {
        std::ifstream in(file, std::ios::binary);
        if (!in) {
            fail("opening the unfinished GIF");
        }
        length = wholeFramesLength(in);
    }
    if (length == 0) {
        return false;
    }
    std::filesystem::resize_file(file, length);
    std::ofstream out(file, std::ios::binary | std::ios::app);
    out.put(static_cast<char>(FileEnd));
    out.close();
    if (!out) {
        fail("finishing the GIF");
    }
    return true;
}

}  // namespace snip::recorder::gif

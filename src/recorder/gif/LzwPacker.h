#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace snip::recorder::gif {

// What may be written for each pixel of a frame, in reading order.
//
// `first` is the best value. `second` looks exactly the same on screen, or repeats `first`:
// where a pixel already shows the right color, leaving it and writing it again are equal.
// `leeway` is how much further off a pixel may be if that packs smaller, in the units of the
// ValueDistances given with it. Zero means one of the two values, nothing else.
struct PixelChoices {
    std::vector<std::uint8_t> first;
    std::vector<std::uint8_t> second;
    std::vector<std::uint16_t> leeway;

    void resize(std::size_t count) {
        first.resize(count);
        second.resize(count);
        leeway.resize(count);
    }
};

// How different two values look, which is zero only for a value and itself. TooFar means one
// can never be used in place of the other.
struct ValueDistances {
    static constexpr std::uint16_t TooFar = 0xFFFF;
    static constexpr std::size_t MostValues = 256;

    std::array<std::array<std::uint16_t, MostValues>, MostValues> between{};
};

// GIF's compression. It writes one code for a whole string of pixels seen before, so among the
// values a pixel may have, the ones that make the longest known string win.
// Keep one packer per thread and reuse it: its tables are big.
class LzwPacker {
public:
    LzwPacker();

    // Appends a frame's image data: code size, blocks of codes, and the empty block at the end.
    void pack(const PixelChoices& pixels, const ValueDistances& distances,
              std::vector<std::byte>& out);

private:
    static constexpr std::size_t CodeLimit = 4096;  // GIF codes have 12 bits at most
    static constexpr std::uint16_t None = 0;        // code 0 continues nothing

    // A string of pixels is an earlier string and one more value. Strings of one value have
    // that value as their code. Strings of two are looked up in pairs_, because there can be
    // hundreds that start alike. Longer ones hang off the string they continue as a list,
    // newest first.
    struct String {
        std::uint16_t continuation = None;
        std::uint16_t sibling = None;  // the next one that continues the same string
        std::uint8_t firstValue = 0;
        std::uint8_t lastValue = 0;
    };

    // A string that fits the pixels so far, and how far off it is in total.
    struct Candidate {
        std::uint16_t code;
        std::uint32_t distance;
    };
    class Candidates {
    public:
        void clear() noexcept { count_ = 0; }
        void add(std::uint16_t code, std::uint32_t distance) noexcept {
            if (count_ < items_.size()) {
                items_[count_++] = {code, distance};
            }
        }
        [[nodiscard]] std::span<const Candidate> all() const noexcept {
            return std::span(items_).first(count_);
        }

    private:
        static constexpr std::size_t Most = 24;  // more rarely find anything longer
        std::array<Candidate, Most> items_;
        std::size_t count_ = 0;
    };

    struct Match {
        std::uint16_t code = 0;
        std::size_t length = 0;
    };

    // Values close to another one, closest first.
    struct NearValue {
        std::uint8_t value;
        std::uint16_t distance;
    };

    // One frame while it is packed.
    struct Frame {
        const PixelChoices& pixels;
        const ValueDistances& distances;
        std::uint32_t valueCount;  // the values in use are below this
    };

    void findNearValues(const Frame& frame);
    void forgetStrings(std::uint32_t valueCount);
    [[nodiscard]] Match longestMatch(const Frame& frame, std::size_t position);
    void findStarts(const Frame& frame, std::size_t position);
    void findPairs(const Frame& frame, std::size_t position);
    void extend(const Frame& frame, std::size_t position);
    [[nodiscard]] Match matchAfter(std::uint16_t previous, const Frame& frame,
                                   std::size_t position, std::uint16_t newCode);
    [[nodiscard]] bool isSingle(std::uint16_t code) const noexcept { return code < singleCount_; }
    [[nodiscard]] std::uint16_t& pairOf(std::uint16_t first, std::uint8_t second) noexcept {
        return pairs_[(std::size_t{first} << 8) | second];
    }
    [[nodiscard]] bool isKnown(std::uint16_t previous, std::uint8_t value) noexcept;
    void addString(std::uint16_t previous, std::uint8_t value, std::uint16_t code) noexcept;
    void removeNewest(std::uint16_t previous, std::uint16_t code) noexcept;

    // Calls use(value, distance) for everything that may be written for a pixel.
    template <typename Use>
    void forEachFit(const Frame& frame, std::size_t position, Use&& use) const;

    std::vector<String> strings_;
    std::vector<std::uint16_t> pairs_;  // the code of two values, or None
    std::uint32_t singleCount_ = 0;
    std::vector<std::vector<NearValue>> near_;
    Candidates candidates_;
    Candidates longer_;
};

}  // namespace snip::recorder::gif

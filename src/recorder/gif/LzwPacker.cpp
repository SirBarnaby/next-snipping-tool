#include "recorder/gif/LzwPacker.h"

#include <algorithm>
#include <bit>
#include <utility>

namespace snip::recorder::gif {
namespace {

constexpr unsigned SmallestCodeSize = 2;  // GIF's own lower limit, also for two colors
constexpr unsigned WidestCode = 12;

// Collects codes of changing width into GIF's blocks, which start with their own length.
class CodeWriter {
public:
    explicit CodeWriter(std::vector<std::byte>& out) : out_(out) {}

    void write(std::uint32_t code, unsigned width) {
        bits_ |= std::uint64_t{code} << bitCount_;
        bitCount_ += width;
        while (bitCount_ >= 8) {
            writeByte();
        }
    }

    void finish() {
        if (bitCount_ > 0) {
            bitCount_ = 8;
            writeByte();
        }
        closeBlock();
        out_.push_back(std::byte{0});
    }

private:
    static constexpr std::size_t LongestBlock = 255;

    void writeByte() {
        if (blockLength_ == 0) {
            blockStart_ = out_.size();
            out_.push_back(std::byte{0});
        }
        out_.push_back(static_cast<std::byte>(bits_ & 0xFF));
        bits_ >>= 8;
        bitCount_ -= 8;
        if (++blockLength_ == LongestBlock) {
            closeBlock();
        }
    }

    void closeBlock() {
        if (blockLength_ > 0) {
            out_[blockStart_] = static_cast<std::byte>(blockLength_);
            blockLength_ = 0;
        }
    }

    std::vector<std::byte>& out_;
    std::uint64_t bits_ = 0;
    unsigned bitCount_ = 0;
    std::size_t blockStart_ = 0;
    std::size_t blockLength_ = 0;
};

}  // namespace

LzwPacker::LzwPacker()
    : strings_(CodeLimit),
      pairs_(ValueDistances::MostValues * ValueDistances::MostValues),
      near_(ValueDistances::MostValues) {}

void LzwPacker::findNearValues(const Frame& frame) {
    const std::uint16_t mostLeeway = std::ranges::max(frame.pixels.leeway);
    for (std::uint32_t value = 0; value < frame.valueCount; ++value) {
        auto& closest = near_[value];
        closest.clear();
        if (mostLeeway == 0) {
            continue;
        }
        for (std::uint32_t other = 0; other < frame.valueCount; ++other) {
            const std::uint16_t distance = frame.distances.between[value][other];
            if (distance <= mostLeeway && other != value) {
                closest.push_back({static_cast<std::uint8_t>(other), distance});
            }
        }
        std::ranges::sort(closest, {}, &NearValue::distance);
    }
}

// Leaves only the strings of a single value.
void LzwPacker::forgetStrings(std::uint32_t valueCount) {
    singleCount_ = valueCount;
    std::ranges::fill(pairs_, None);
    for (std::uint32_t value = 0; value < valueCount; ++value) {
        const auto single = static_cast<std::uint8_t>(value);
        strings_[value] = {.firstValue = single, .lastValue = single};
    }
}

template <typename Use>
void LzwPacker::forEachFit(const Frame& frame, std::size_t position, Use&& use) const {
    const std::uint8_t first = frame.pixels.first[position];
    const std::uint8_t second = frame.pixels.second[position];
    use(first, 0);
    if (second != first) {
        use(second, 0);
    }
    const std::uint16_t leeway = frame.pixels.leeway[position];
    if (leeway == 0) {
        return;
    }
    for (const auto& [value, distance] : near_[first]) {
        if (distance > leeway) {
            break;
        }
        if (value != second) {
            use(value, distance);
        }
    }
}

void LzwPacker::findStarts(const Frame& frame, std::size_t position) {
    candidates_.clear();
    forEachFit(frame, position, [this](std::uint8_t value, std::uint32_t distance) {
        candidates_.add(value, distance);
    });
}

// Fills longer_ with the known pairs that start with a candidate and fit the next pixel.
void LzwPacker::findPairs(const Frame& frame, std::size_t position) {
    longer_.clear();
    forEachFit(frame, position, [this](std::uint8_t value, std::uint32_t distance) {
        for (const Candidate& candidate : candidates_.all()) {
            if (const std::uint16_t code = pairOf(candidate.code, value); code != None) {
                longer_.add(code, candidate.distance + distance);
            }
        }
    });
}

// Fills longer_ with the known strings that continue a candidate and fit the next pixel.
void LzwPacker::extend(const Frame& frame, std::size_t position) {
    longer_.clear();
    const std::uint8_t first = frame.pixels.first[position];
    const std::uint8_t second = frame.pixels.second[position];
    const std::uint16_t leeway = frame.pixels.leeway[position];
    const auto& distances = frame.distances.between[first];
    for (const Candidate& candidate : candidates_.all()) {
        for (std::uint16_t code = strings_[candidate.code].continuation; code != None;
             code = strings_[code].sibling) {
            const std::uint8_t value = strings_[code].lastValue;
            if (value == first || value == second) {
                longer_.add(code, candidate.distance);
            } else if (distances[value] <= leeway) {
                longer_.add(code, candidate.distance + distances[value]);
            }
        }
    }
}

LzwPacker::Match LzwPacker::longestMatch(const Frame& frame, std::size_t position) {
    findStarts(frame, position);
    std::size_t end = position + 1;
    for (; end < frame.pixels.first.size(); ++end) {
        if (end == position + 1) {
            findPairs(frame, end);
        } else {
            extend(frame, end);
        }
        if (longer_.all().empty()) {
            break;
        }
        std::swap(candidates_, longer_);
    }
    const auto best = std::ranges::min_element(candidates_.all(), {}, &Candidate::distance);
    return {best->code, end - position};
}

bool LzwPacker::isKnown(std::uint16_t previous, std::uint8_t value) noexcept {
    if (isSingle(previous)) {
        return pairOf(previous, value) != None;
    }
    std::uint16_t code = strings_[previous].continuation;
    while (code != None && strings_[code].lastValue != value) {
        code = strings_[code].sibling;
    }
    return code != None;
}

void LzwPacker::addString(std::uint16_t previous, std::uint8_t value, std::uint16_t code) noexcept {
    strings_[code] = {.firstValue = strings_[previous].firstValue, .lastValue = value};
    if (isSingle(previous)) {
        pairOf(previous, value) = code;
    } else {
        strings_[code].sibling = std::exchange(strings_[previous].continuation, code);
    }
}

void LzwPacker::removeNewest(std::uint16_t previous, std::uint16_t code) noexcept {
    if (isSingle(previous)) {
        pairOf(previous, strings_[code].lastValue) = None;
    } else {
        strings_[previous].continuation = strings_[code].sibling;
    }
}

// A reader adds a string of its own for every code: the previous string plus the first value
// of the next one. That first value is known only once the next match is found, but the match
// may already use the new string if it repeats its own start. So that string is added first,
// and replaced if the match starts with another value.
LzwPacker::Match LzwPacker::matchAfter(std::uint16_t previous, const Frame& frame,
                                       std::size_t position, std::uint16_t newCode) {
    const std::uint8_t repeated = strings_[previous].firstValue;
    const bool added = !isKnown(previous, repeated);
    if (added) {
        addString(previous, repeated, newCode);
    }
    const Match match = longestMatch(frame, position);
    const std::uint8_t next = strings_[match.code].firstValue;
    if (next == repeated) {
        return match;
    }
    if (added) {
        removeNewest(previous, newCode);
    }
    addString(previous, next, newCode);
    return match;
}

void LzwPacker::pack(const PixelChoices& pixels, const ValueDistances& distances,
                     std::vector<std::byte>& out) {
    const std::uint32_t highest =
        std::max(std::ranges::max(pixels.first), std::ranges::max(pixels.second));
    const Frame frame{pixels, distances, highest + 1};
    const std::size_t pixelCount = pixels.first.size();
    const unsigned codeSize = std::max(SmallestCodeSize, static_cast<unsigned>(std::bit_width(highest)));
    const std::uint32_t clearCode = 1U << codeSize;
    const std::uint32_t endCode = clearCode + 1;

    out.push_back(static_cast<std::byte>(codeSize));
    CodeWriter writer(out);

    unsigned width = codeSize + 1;
    std::uint32_t newCode = endCode + 1;
    findNearValues(frame);
    forgetStrings(clearCode);
    writer.write(clearCode, width);

    Match match = longestMatch(frame, 0);
    std::size_t position = 0;
    while (true) {
        writer.write(match.code, width);
        position += match.length;
        // The reader's strings are one behind, so the width grows one code later.
        if (newCode == (1U << width) && width < WidestCode) {
            ++width;
        }
        if (position == pixelCount) {
            break;
        }
        if (newCode < CodeLimit) {
            match = matchAfter(match.code, frame, position, static_cast<std::uint16_t>(newCode));
            ++newCode;
        } else {
            writer.write(clearCode, width);
            forgetStrings(clearCode);
            width = codeSize + 1;
            newCode = endCode + 1;
            match = longestMatch(frame, position);
        }
    }
    writer.write(endCode, width);
    writer.finish();
}

}  // namespace snip::recorder::gif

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
void LzwPacker::forEachFit(const Frame& frame, std::size_t position, const Use& use) const {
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

// Fills `pairs` with the known pairs that begin with one of `starts` and fit the next pixel.
void LzwPacker::findPairs(const Frame& frame, std::size_t position, const Candidates& starts,
                          Candidates& pairs) {
    pairs.clear();
    forEachFit(frame, position, [&](std::uint8_t value, std::uint32_t distance) {
        for (const Candidate& candidate : starts.all()) {
            if (const std::uint16_t code = pairOf(candidate.code, value); code != None) {
                pairs.add(code, candidate.distance + distance);
            }
        }
    });
}

// Fills `longer` with the known strings that continue one of `from` and fit the next pixel.
void LzwPacker::extend(const Frame& frame, std::size_t position, const Candidates& from,
                       Candidates& longer) const {
    longer.clear();
    const std::uint8_t first = frame.pixels.first[position];
    const std::uint8_t second = frame.pixels.second[position];
    const std::uint16_t leeway = frame.pixels.leeway[position];
    const auto& distances = frame.distances.between[first];
    for (const Candidate& candidate : from.all()) {
        for (std::uint16_t code = strings_[candidate.code].continuation; code != None;
             code = strings_[code].sibling) {
            const std::uint8_t value = strings_[code].lastValue;
            if (value == first || value == second) {
                longer.add(code, candidate.distance);
            } else if (distances[value] <= leeway) {
                longer.add(code, candidate.distance + distances[value]);
            }
        }
    }
}

LzwPacker::Match LzwPacker::longestMatch(const Frame& frame, std::size_t position) {
    std::array<Candidates, 2> lists;  // swapped by pointer, because they are copied slowly
    Candidates* fitting = &lists[0];
    Candidates* longer = &lists[1];
    forEachFit(frame, position, [fitting](std::uint8_t value, std::uint32_t distance) {
        fitting->add(value, distance);
    });
    std::size_t end = position + 1;
    for (; end < frame.pixels.first.size(); ++end) {
        if (end == position + 1) {
            findPairs(frame, end, *fitting, *longer);
        } else {
            extend(frame, end, *fitting, *longer);
        }
        if (longer->all().empty()) {
            break;
        }
        std::swap(fitting, longer);
    }
    const auto best = std::ranges::min_element(fitting->all(), {}, &Candidate::distance);
    return {best->code, end - position};
}

// A reader adds a string of its own for every code: the previous string plus the first value
// of the next one. That first value is known only once the next match is found, but the match
// may already use the new string if it repeats its own start. So that is what the new string
// ends with until the match is found.
LzwPacker::Match LzwPacker::matchAfter(std::uint16_t previous, const Frame& frame,
                                       std::size_t position, std::uint16_t newCode) {
    const std::uint8_t start = strings_[previous].firstValue;
    String& added = strings_[newCode];
    added = {.firstValue = start, .lastValue = start};
    if (isSingle(previous)) {
        const std::uint16_t known = std::exchange(pairOf(previous, start), newCode);
        const Match match = longestMatch(frame, position);
        added.lastValue = strings_[match.code].firstValue;
        pairOf(previous, start) = known;
        pairOf(previous, added.lastValue) = newCode;
        return match;
    }
    added.sibling = std::exchange(strings_[previous].continuation, newCode);
    const Match match = longestMatch(frame, position);
    added.lastValue = strings_[match.code].firstValue;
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

    findNearValues(frame);
    unsigned width = codeSize + 1;
    std::uint32_t newCode = CodeLimit;  // starts like a full table, with a clear code
    Match match;
    for (std::size_t position = 0; position < pixelCount; position += match.length) {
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
        writer.write(match.code, width);
        // The reader's strings are one behind, so the width grows one code later.
        if (newCode == (1U << width) && width < WidestCode) {
            ++width;
        }
    }
    writer.write(endCode, width);
    writer.finish();
}

}  // namespace snip::recorder::gif

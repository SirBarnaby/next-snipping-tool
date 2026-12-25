#pragma once

#include <array>
#include <cstddef>
#include <deque>
#include <unordered_set>
#include <vector>

namespace snip::recorder {

// A packed tile. Where it is also tells which one it is.
using Tile = const std::byte*;

// Keeps which tiles make up each picture. From one frame to the next hardly any are others, and an
// edit of thousands of frames changes a few in each. So a list is cut into parts, and equal parts
// are kept once.
//
// One thread adds parts. Any thread can read those it was given, as long as this is there.
class TileLists {
public:
    static constexpr std::size_t PartSize = 32;
    struct Part {
        std::array<Tile, PartSize> tiles{};  // null after the last tile of the picture

        friend bool operator==(const Part&, const Part&) = default;
    };

    [[nodiscard]] const Part* keep(const Part& part);
    // Forgets which ones are equal to a new one, but keeps them all.
    void rest() noexcept { Index().swap(known_); }

private:
    struct HashOfPart {
        std::size_t operator()(const Part* part) const noexcept;
    };
    struct SamePart {
        bool operator()(const Part* a, const Part* b) const noexcept { return *a == *b; }
    };

    using Index = std::unordered_set<const Part*, HashOfPart, SamePart>;

    std::deque<Part> parts_;  // they never move
    Index known_;
};

// A picture in a PictureStore, as its tiles in reading order. Cheap to copy, and valid as long
// as the store. Two of the same store are equal if they have the same tiles.
struct StoredPicture {
    std::vector<const TileLists::Part*> parts;

    [[nodiscard]] Tile tile(std::size_t place) const noexcept {
        return parts[place / TileLists::PartSize]->tiles[place % TileLists::PartSize];
    }

    friend bool operator==(const StoredPicture&, const StoredPicture&) = default;
};

}  // namespace snip::recorder

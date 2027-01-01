#pragma once

#include "core/Image.h"
#include "recorder/Area.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace snip::recorder {

// Makes pictures smaller or larger. Text stays readable, and a plain area keeps exactly its color.
class Resizer {
public:
    // With `isSharp` no colors are mixed: each pixel is taken as it is, once, several times or not at
    // all. Throws std::invalid_argument if a size is empty.
    Resizer(Extent from, Extent to, bool isSharp = false);
    // The same for pictures that are see-through in some places, with their colors multiplied by their alpha.
    // Otherwise every pixel becomes opaque.
    void keepAlpha() noexcept { keepsAlpha_ = true; }

    // `from` and `to` have the sizes given before. Only the rows of `from` from `top` to before
    // `bottom` are different from the last time, so the rest of `to` stays as it is. Returns the
    // rows of `to` that were made anew.
    Area resize(const Image& from, Image& to, std::uint32_t top, std::uint32_t bottom);

private:
    // The source pixels that make up one target pixel, along one side.
    struct Part {
        std::size_t first;
        std::vector<std::int32_t> weights;  // add up to One

        friend bool operator==(const Part&, const Part&) = default;
    };
    static std::vector<Part> partsOf(std::uint32_t from, std::uint32_t to, bool isSharp);
    void mixRows(const Image& from, const Part& rows);
    void mixColumns(std::span<std::byte> row) const;
    void mixAlpha(std::span<std::byte> row) const;

    std::vector<Part> columns_;
    std::vector<Part> rows_;
    bool keepsAlpha_ = false;
    std::vector<std::int32_t> mixed_;  // one row as wide as the source, more exact than 8 bits
};

}  // namespace snip::recorder

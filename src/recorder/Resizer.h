#pragma once

#include "core/Image.h"
#include "recorder/Area.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace snip::recorder {

// Makes pictures smaller. Text stays readable, and a plain area keeps exactly its color.
class Resizer {
public:
    // Throws std::invalid_argument if the new size is empty or larger than the old one.
    Resizer(std::uint32_t fromWidth, std::uint32_t fromHeight, std::uint32_t toWidth,
            std::uint32_t toHeight);

    // `from` and `to` have the sizes given before. Only the rows of `from` from `top` to before
    // `bottom` are different from the last time, so the rest of `to` stays as it is. Returns the
    // rows of `to` that were made anew.
    Area resize(const Image& from, Image& to, std::uint32_t top, std::uint32_t bottom);

private:
    // The source pixels that make up one target pixel, along one side.
    struct Part {
        std::size_t first;
        std::vector<std::int32_t> weights;  // add up to One
    };
    static std::vector<Part> partsOf(std::uint32_t from, std::uint32_t to);
    void mixRows(const Image& from, const Part& rows);
    void mixColumns(std::span<std::byte> row) const;

    std::vector<Part> columns_;
    std::vector<Part> rows_;
    std::vector<std::int32_t> mixed_;  // one row as wide as the source, more exact than 8 bits
};

}  // namespace snip::recorder

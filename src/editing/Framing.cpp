#include "editing/Framing.h"

#include <algorithm>
#include <utility>

namespace snip::editing {
namespace {

// Rounded, but never nothing. `share` out of `whole` of it.
std::uint32_t scaled(std::uint32_t size, std::uint32_t share, std::uint32_t whole) {
    return std::max<std::uint32_t>(static_cast<std::uint32_t>((std::uint64_t{size} * share + whole / 2) / whole), 1);
}

}  // namespace

std::uint32_t Framing::longestFor(std::uint32_t side) noexcept { return std::min(scaled(side, LargestPercent, 100), LongestSide); }

std::uint32_t Framing::percent() const noexcept { return scaled(100, width(), crop.width()); }

bool Framing::isPossible(Extent wanted) const noexcept {
    return wanted.width > 0 && wanted.height > 0 && wanted.width <= longestFor(crop.width()) && wanted.height <= longestFor(crop.height());
}

void Framing::resize(Extent wanted) noexcept {
    const Extent possible{.width = std::clamp(wanted.width, 1U, longestFor(crop.width())),
                          .height = std::clamp(wanted.height, 1U, longestFor(crop.height()))};
    const bool isAsCropped = possible == Extent{.width = crop.width(), .height = crop.height()};
    size = isAsCropped ? std::nullopt : std::optional(possible);
}

void Framing::scaleTo(std::uint32_t wantedPercent) noexcept {
    resize({.width = scaled(crop.width(), wantedPercent, 100), .height = scaled(crop.height(), wantedPercent, 100)});
}

void Framing::fitTo(Extent wanted) noexcept {
    const std::uint32_t width = wanted.width > 0 ? wanted.width : scaled(crop.width(), wanted.height, crop.height());
    resize({.width = width, .height = wanted.height > 0 ? wanted.height : scaled(crop.height(), wanted.width, crop.width())});
}

void Framing::cropTo(const Area& part) noexcept {
    const Extent now{.width = width(), .height = height()};
    const Area before = std::exchange(crop, part);
    if (size) {
        resize({.width = scaled(part.width(), now.width, before.width()), .height = scaled(part.height(), now.height, before.height())});
    }
}

}  // namespace snip::editing

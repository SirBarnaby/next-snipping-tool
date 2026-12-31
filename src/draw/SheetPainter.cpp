#include "draw/SheetPainter.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <variant>

namespace snip::draw {
namespace {

void divideByAlpha(Image& image) {
    const auto pixels = image.pixels();
    for (std::size_t i = 0; i < pixels.size(); i += Image::BytesPerPixel) {
        const auto alpha = std::to_integer<unsigned>(pixels[i + 3]);
        for (std::size_t color = i; alpha != 255 && color < i + 3; ++color) {
            const auto value = std::to_integer<unsigned>(pixels[color]);
            pixels[color] = static_cast<std::byte>(alpha == 0 ? 0 : std::min(255u, (value * 255 + alpha / 2) / alpha));
        }
    }
}

// The bytes of a row from one place to another.
auto partOf(auto row, int left, int width) {
    return row.subspan(static_cast<std::size_t>(left) * Image::BytesPerPixel, static_cast<std::size_t>(width) * Image::BytesPerPixel);
}

}  // namespace

SheetPainter::SheetPainter(const Image& picture)
    : picture_(picture), isOpaque_(picture.isOpaque()), page_(isOpaque_ ? Image() : multipliedByAlpha(picture)) {}

void SheetPainter::lay(const marks::Mark& mark) {
    auto& [known, picture] = painted_[mark.id];
    if (known != mark) {
        picture = painter_.paint(mark, picture_.whole());
        known = mark;
    }
    const Rect whole = picture_.whole();
    isOpaque_ ? picture.draw(shown_, {0, 0}, whole) : picture.drawSeeThrough(shown_, {0, 0}, whole);
}

void SheetPainter::lay(const Blur& blur, std::span<const Rect> all) {
    const Image hidden = blurred(picture_, blur, all);
    for (std::uint32_t y = 0; y < hidden.height(); ++y) {
        const auto row = shown_.row(static_cast<std::uint32_t>(blur.area.top) + y);
        std::ranges::copy(hidden.row(y), partOf(row, blur.area.left, blur.area.width()).begin());
    }
}

const Image& SheetPainter::shown(std::span<const Piece> pieces) {
    const std::vector<Rect> blurs = blurredPlaces(pieces);
    const std::vector<Rect> before = blurredPlaces(pieces_);
    // Most of the time only something new has come on top. Each blur depends on where all the others are.
    const bool goesOn = !shown_.empty() && pieces_.size() <= pieces.size() && std::ranges::equal(pieces_, pieces.first(pieces_.size())) &&
                        (before.empty() || before == blurs);
    if (!goesOn) {
        pieces_.clear();
        shown_ = isOpaque_ ? picture_ : page_;
    }
    for (const Piece& piece : pieces.subspan(pieces_.size())) {
        const auto* const blur = std::get_if<Blur>(&piece);
        blur ? lay(*blur, blurs) : lay(std::get<marks::Mark>(piece));
        pieces_.push_back(piece);
    }
    return shown_;
}

Image SheetPainter::drawn(const Sheet& sheet) {
    const Image& all = shown(sheet.pieces);
    const Rect& crop = sheet.crop;
    Image result(static_cast<std::uint32_t>(crop.width()), static_cast<std::uint32_t>(crop.height()));
    for (std::uint32_t y = 0; y < result.height(); ++y) {
        std::ranges::copy(partOf(all.row(static_cast<std::uint32_t>(crop.top) + y), crop.left, crop.width()), result.row(y).begin());
    }
    if (!isOpaque_) {
        divideByAlpha(result);
    }
    return result;
}

}  // namespace snip::draw

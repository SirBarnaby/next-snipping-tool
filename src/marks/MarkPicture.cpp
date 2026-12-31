#include "marks/MarkPicture.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <span>
#include <stdexcept>
#include <utility>

namespace snip::marks {
namespace {

constexpr int LongestSide = std::numeric_limits<std::uint16_t>::max();
constexpr std::uint32_t Colors = 0x00FFFFFF;

std::uint32_t load(const std::byte* pixel) noexcept {
    std::uint32_t color = 0;
    std::memcpy(&color, pixel, sizeof color);
    return color;
}

// The place of everything that isn't quite clear.
Rect paintedIn(const Image& image) {
    Rect painted;
    for (std::uint32_t y = 0; y < image.height(); ++y) {
        const auto row = image.row(y);
        int left = -1;
        int right = -1;
        for (std::uint32_t x = 0; x < image.width(); ++x) {
            if (row[x * Image::BytesPerPixel + 3] != std::byte{0}) {
                left = left < 0 ? static_cast<int>(x) : left;
                right = static_cast<int>(x) + 1;
            }
        }
        if (right > 0) {
            painted = painted.united({left, static_cast<int>(y), right, static_cast<int>(y) + 1});
        }
    }
    return painted;
}

std::uint32_t divided(std::uint32_t value) noexcept { return (value + 127) / 255; }

// One color over the other. The upper one is multiplied by its alpha already.
void over(std::byte* pixel, std::uint32_t color) noexcept {
    const std::uint32_t rest = 255 - (color >> 24);
    for (int channel = 0; channel < 3; ++channel) {
        const auto below = std::to_integer<std::uint32_t>(pixel[channel]);
        const std::uint32_t above = color >> (channel * 8) & 0xFF;
        pixel[channel] = static_cast<std::byte>(std::min(255U, above + divided(below * rest)));
    }
}

void darken(std::byte* pixel, std::uint32_t color) noexcept {
    const std::uint32_t cover = color >> 24;
    for (int channel = 0; channel < 3; ++channel) {
        const auto below = std::to_integer<std::uint32_t>(pixel[channel]);
        const std::uint32_t least = std::min(below, color >> (channel * 8) & 0xFF);
        pixel[channel] = static_cast<std::byte>(divided(below * (255 - cover) + least * cover));
    }
}

// On all of these pixels. Most of a box or of a thick line covers what is below it, which is much quicker.
void lay(std::span<std::byte> pixels, std::uint32_t color, bool isHighlighter) noexcept {
    const bool covers = !isHighlighter && color >> 24 == 255;
    for (std::size_t i = 0; i < pixels.size(); i += Image::BytesPerPixel) {
        if (covers) {
            std::memcpy(&pixels[i], &color, sizeof color);
        } else {
            isHighlighter ? darken(&pixels[i], color) : over(&pixels[i], color);
        }
    }
}

// With their alpha, which is 255 where nothing shows through.
void laySeeThrough(std::span<std::byte> pixels, std::uint32_t color, bool isHighlighter) noexcept {
    const std::uint32_t cover = color >> 24;
    for (std::size_t i = 0; i < pixels.size(); i += Image::BytesPerPixel) {
        std::byte* const pixel = &pixels[i];
        const auto alpha = std::to_integer<std::uint32_t>(pixel[3]);
        const auto mixed = [&](std::uint32_t below, std::uint32_t above) { return static_cast<std::byte>(divided(below * (255 - cover) + above * cover)); };
        if (isHighlighter) {
            for (int channel = 0; channel < 3; ++channel) {
                const auto below = std::to_integer<std::uint32_t>(pixel[channel]);
                const std::uint32_t most = color >> (channel * 8) & 0xFF;
                pixel[channel] = mixed(below, std::min(below, divided(most * alpha)) + divided(most * (255 - alpha)));
            }
        } else {
            over(pixel, color);
        }
        pixel[3] = mixed(alpha, 255);
    }
}

}  // namespace

MarkPicture::MarkPicture(Point at, const Image& painted, std::optional<std::uint32_t> highlighter) : isHighlighter_(highlighter.has_value()) {
    if (painted.width() > LongestSide || painted.height() > LongestSide) {
        throw std::invalid_argument("a mark as large as that has no place on any picture");
    }
    const Rect inside = paintedIn(painted);
    if (inside.empty()) {
        return;
    }
    place_ = inside.moved(at.x, at.y);
    for (int y = inside.top; y < inside.bottom; ++y) {
        const auto row = painted.row(static_cast<std::uint32_t>(y));
        const std::size_t begins = runs_.size();
        for (int x = inside.left; x < inside.right; ++x) {
            const std::uint32_t pixel = load(&row[static_cast<std::size_t>(x) * Image::BytesPerPixel]);
            const std::uint32_t color = highlighter && pixel >> 24 != 0 ? (pixel & ~Colors) | (*highlighter & Colors) : pixel;
            if (color >> 24 == 0) {
                continue;
            }
            const auto left = static_cast<std::uint16_t>(x - inside.left);
            if (runs_.size() > begins && runs_.back().color == color && runs_.back().left + runs_.back().width == left) {
                ++runs_.back().width;
            } else {
                runs_.push_back({.left = left, .width = 1, .color = color});
            }
        }
        rows_.push_back(static_cast<std::uint32_t>(runs_.size()));
    }
    runs_.shrink_to_fit();
}

MarkPicture::MarkPicture(const Rect& place, bool isHighlighter, std::vector<std::uint32_t> rows, std::vector<Run> runs)
    : place_(place), isHighlighter_(isHighlighter), rows_(std::move(rows)), runs_(std::move(runs)) {
    const bool hasSize = place_.width() >= 0 && place_.width() <= LongestSide && place_.height() >= 0 && place_.height() <= LongestSide;
    const bool endsRight = rows_.empty() ? runs_.empty() : rows_.back() == runs_.size() && std::ranges::is_sorted(rows_);
    const bool isInside = std::ranges::all_of(runs_, [&](const Run& run) { return run.left + run.width <= place_.width(); });
    if (!hasSize || !endsRight || !isInside || rows_.size() != static_cast<std::size_t>(place_.height())) {
        throw std::invalid_argument("these runs make no picture");
    }
}

void MarkPicture::draw(Image& picture, Point origin, const Rect& part) const { draw(picture, origin, part, lay); }

void MarkPicture::drawSeeThrough(Image& picture, Point origin, const Rect& part) const { draw(picture, origin, part, laySeeThrough); }

void MarkPicture::draw(Image& picture, Point origin, const Rect& part, Lay how) const {
    const Rect wanted = place_.intersected(part).intersected(picture.whole().moved(origin.x, origin.y));
    for (int y = wanted.top; y < wanted.bottom; ++y) {
        const auto row = picture.row(static_cast<std::uint32_t>(y - origin.y));
        const auto number = static_cast<std::size_t>(y - place_.top);
        for (std::size_t i = number > 0 ? rows_[number - 1] : 0; i < rows_[number]; ++i) {
            const Run& run = runs_[i];
            const int left = std::max(place_.left + run.left, wanted.left) - origin.x;
            const int right = std::min(place_.left + run.left + run.width, wanted.right) - origin.x;
            if (left < right) {
                how(row.subspan(static_cast<std::size_t>(left) * Image::BytesPerPixel, static_cast<std::size_t>(right - left) * Image::BytesPerPixel), run.color,
                    isHighlighter_);
            }
        }
    }
}

}  // namespace snip::marks

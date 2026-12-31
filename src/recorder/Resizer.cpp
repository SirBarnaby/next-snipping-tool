#include "recorder/Resizer.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <numeric>
#include <stdexcept>

namespace snip::recorder {
namespace {

// Weights are whole numbers, so that every PC gives the same picture.
constexpr int WeightBits = 14;
constexpr std::int32_t One = 1 << WeightBits;
// What is kept below 8 bits between the two directions.
constexpr int ExtraBits = 6;

// How much a pixel counts at some distance from the middle, in the larger pixels of both. A sinc in a
// Hamming window: sharper than averaging, without the halos of wider filters, and those halos
// would also cost bytes in a GIF.
constexpr double Reach = 1;

double weightAt(double distance) {
    const double angle = std::numbers::pi * distance;
    if (std::abs(distance) >= Reach) {
        return 0;
    }
    return angle == 0 ? 1 : std::sin(angle) / angle * (0.54 + 0.46 * std::cos(angle));
}

}  // namespace

std::vector<Resizer::Part> Resizer::partsOf(std::uint32_t from, std::uint32_t to, bool isSharp) {
    if (from == 0 || to == 0) {
        throw std::invalid_argument("A picture needs a size");
    }
    const double step = static_cast<double>(from) / to;
    const double scale = std::max(step, 1.0);
    std::vector<Part> parts;
    parts.reserve(to);
    for (std::uint32_t i = 0; i < to; ++i) {
        const double middle = (i + 0.5) * step;
        if (isSharp) {
            parts.push_back({.first = static_cast<std::size_t>(middle), .weights = {One}});
            continue;
        }
        const double first = std::max(std::floor(middle - Reach * scale), 0.0);
        const double end = std::min(std::ceil(middle + Reach * scale), static_cast<double>(from));
        std::vector<double> exact;
        for (double pixel = first; pixel < end; ++pixel) {
            exact.push_back(weightAt((pixel + 0.5 - middle) / scale));
        }
        const double sum = std::reduce(exact.begin(), exact.end());
        Part& part = parts.emplace_back(Part{.first = static_cast<std::size_t>(first), .weights = {}});
        for (const double weight : exact) {
            part.weights.push_back(static_cast<std::int32_t>(std::lround(weight / sum * One)));
        }
        // Rounding may not change how bright a plain area is.
        *std::ranges::max_element(part.weights) +=
            One - std::reduce(part.weights.begin(), part.weights.end());
    }
    return parts;
}

Resizer::Resizer(Extent from, Extent to, bool isSharp)
    : columns_(partsOf(from.width, to.width, isSharp)),
      rows_(partsOf(from.height, to.height, isSharp)),
      mixed_(std::size_t{from.width} * Image::BytesPerPixel) {}

Area Resizer::resize(const Image& from, Image& to, std::uint32_t top, std::uint32_t bottom) {
    Area made;
    for (std::uint32_t y = 0; y < to.height(); ++y) {
        const Part& rows = rows_[y];
        if (rows.first >= bottom || rows.first + rows.weights.size() <= top) {
            continue;
        }
        // A larger picture has the same row several times.
        if (y > 0 && made.bottom == y && rows == rows_[y - 1]) {
            std::ranges::copy(to.row(y - 1), to.row(y).begin());
        } else {
            mixRows(from, rows);
            mixColumns(to.row(y));
            if (keepsAlpha_) {
                mixAlpha(to.row(y));
            }
        }
        made = around(made, {.left = 0, .top = y, .right = to.width(), .bottom = y + 1});
    }
    return made;
}

void Resizer::mixRows(const Image& from, const Part& rows) {
    std::ranges::fill(mixed_, 1 << (WeightBits - ExtraBits - 1));
    // Copies, or the compiler has to expect that writing changes them, and does one at a time.
    std::int32_t* const mixed = mixed_.data();
    const std::size_t count = mixed_.size();
    for (std::size_t i = 0; i < rows.weights.size(); ++i) {
        const std::int32_t weight = rows.weights[i];
        const auto* const row =
            reinterpret_cast<const std::uint8_t*>(from.row(static_cast<std::uint32_t>(rows.first + i)).data());
        for (std::size_t x = 0; x < count; ++x) {
            mixed[x] += row[x] * weight;
        }
    }
    for (std::size_t x = 0; x < count; ++x) {
        mixed[x] >>= WeightBits - ExtraBits;
    }
}

void Resizer::mixColumns(std::span<std::byte> row) const {
    constexpr int Shift = WeightBits + ExtraBits;
    for (std::size_t x = 0; x < columns_.size(); ++x) {
        const Part& part = columns_[x];
        const std::int32_t* source = &mixed_[part.first * Image::BytesPerPixel];
        std::int32_t blue = 1 << (Shift - 1);
        std::int32_t green = blue;
        std::int32_t red = blue;
        for (const std::int32_t weight : part.weights) {
            blue += source[0] * weight;
            green += source[1] * weight;
            red += source[2] * weight;
            source += Image::BytesPerPixel;
        }
        const auto target = row.subspan(x * Image::BytesPerPixel, Image::BytesPerPixel);
        target[0] = static_cast<std::byte>(std::clamp(blue >> Shift, 0, 255));
        target[1] = static_cast<std::byte>(std::clamp(green >> Shift, 0, 255));
        target[2] = static_cast<std::byte>(std::clamp(red >> Shift, 0, 255));
        target[3] = std::byte{0xFF};
    }
}

void Resizer::mixAlpha(std::span<std::byte> row) const {
    constexpr int Shift = WeightBits + ExtraBits;
    for (std::size_t x = 0; x < columns_.size(); ++x) {
        const std::int32_t* source = &mixed_[columns_[x].first * Image::BytesPerPixel + 3];
        std::int32_t sum = 1 << (Shift - 1);
        for (const std::int32_t weight : columns_[x].weights) {
            sum += *source * weight;
            source += Image::BytesPerPixel;
        }
        const auto alpha = static_cast<std::byte>(std::clamp(sum >> Shift, 0, 255));
        const auto target = row.subspan(x * Image::BytesPerPixel, Image::BytesPerPixel);
        std::ranges::transform(target.first(3), target.begin(), [alpha](std::byte color) { return std::min(color, alpha); });
        target[3] = alpha;
    }
}

}  // namespace snip::recorder

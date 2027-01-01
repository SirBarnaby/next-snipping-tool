#include "draw/SheetPainter.h"

#include "core/Blur.h"
#include "draw/Pictures.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>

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

Extent sizeOf(const Image& image) { return {.width = image.width(), .height = image.height()}; }

}  // namespace

SheetPainter::SheetPainter(const Image& picture)
    : picture_(picture), isOpaque_(picture.isOpaque()), page_(isOpaque_ ? Image() : multipliedByAlpha(picture)) {}

const Image& SheetPainter::page(int turns) {
    if (turns != turns_) {
        page_ = isOpaque_ ? Image() : multipliedByAlpha(picture_);
        page_ = turns == 0 ? std::move(page_) : turnedPicture(isOpaque_ ? picture_ : page_, turns);
        turns_ = turns;
    }
    return page_.empty() ? picture_ : page_;
}

void SheetPainter::lay(const marks::Mark& mark) {
    const Rect whole = shown_.whole();
    auto& [known, picture] = painted_[mark.id];
    if (known != mark) {
        picture = painter_.paint(mark, whole);
        known = mark;
    }
    isOpaque_ ? picture.draw(shown_, {0, 0}, whole) : picture.drawSeeThrough(shown_, {0, 0}, whole);
}

// Always on the picture as it was snipped, or its pattern would change when that is turned.
void SheetPainter::blur(const marks::Mark& mark, const std::vector<Rect>& blurs) {
    const Rect place = marks::frameOf(mark).intersected(shown_.whole());
    if (place.empty()) {
        return;
    }
    const auto snipped = [this](const Rect& there) { return turnedPlace(there.intersected(shown_.whole()), sizeOf(shown_), (4 - shownTurns_) % 4); };
    std::vector<Rect> all;
    std::ranges::transform(blurs, std::back_inserter(all), snipped);
    const Image hidden = turnedPicture(blurred(picture_, {.area = snipped(place), .chance = std::get<marks::Shape>(mark.what).chance}, all), shownTurns_);
    for (std::uint32_t y = 0; y < hidden.height(); ++y) {
        const auto row = shown_.row(static_cast<std::uint32_t>(place.top) + y);
        std::ranges::copy(hidden.row(y), row.begin() + static_cast<std::ptrdiff_t>(place.left) * static_cast<std::ptrdiff_t>(Image::BytesPerPixel));
    }
}

// They lie behind all other marks, but a blur is as dark as what it hides was.
void SheetPainter::dim(const marks::Marks& marks, const Rect& part) {
    std::vector<Rect> bright;
    int percent = 0;
    for (const marks::Mark& mark : marks) {
        if (marks::isDim(mark)) {
            bright.push_back(marks::frameOf(mark));
            percent = mark.style.opacity;
        }
    }
    if (!bright.empty()) {
        dimAround(shown_, bright, part, percent);
    }
}

const Image& SheetPainter::shown(int turns, const marks::Marks& marks) {
    const std::vector<Rect> blurs = blurredPlaces(marks);
    const std::vector<Rect> before = blurredPlaces(marks_);
    const auto dims = [](const marks::Marks& all) { return std::ranges::count_if(all, marks::isDim); };
    // Most of the time only something new has come on top. Each blur depends on where all the others are.
    const bool goesOn = !shown_.empty() && turns == shownTurns_ && marks_.size() <= marks.size() && std::ranges::equal(marks_, std::span(marks).first(marks_.size())) &&
                        (before.empty() || before == blurs) && dims(marks_) == dims(marks);
    if (!goesOn) {
        marks_.clear();
        shown_ = page(turns);
        shownTurns_ = turns;
        dim(marks, shown_.whole());
    }
    for (const marks::Mark& mark : std::span(marks).subspan(marks_.size())) {
        if (marks::isBlur(mark)) {
            blur(mark, blurs);
            dim(marks, marks::frameOf(mark));
        } else if (!marks::isDim(mark)) {
            lay(mark);
        }
        marks_.push_back(mark);
    }
    return shown_;
}

Image SheetPainter::drawn(const Sheet& sheet) {
    const editing::Framing& framing = sheet.framing;
    Image result = partOf(shown(sheet.turns, sheet.marks), framing.crop, {.width = framing.width(), .height = framing.height()}, isOpaque_);
    if (!isOpaque_) {
        divideByAlpha(result);
    }
    return withBorder(std::move(result), sheet.border);
}

}  // namespace snip::draw

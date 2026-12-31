#include "draw/Drawing.h"

#include "marks/Grip.h"

#include <algorithm>
#include <iterator>
#include <ranges>
#include <utility>

namespace snip::draw {
namespace {

using marks::MarkId;

bool isOneOf(const Piece& piece, std::span<const MarkId> ids) {
    const auto* const mark = std::get_if<marks::Mark>(&piece);
    return mark && std::ranges::find(ids, mark->id) != ids.end();
}

bool lies(const Blur& blur, double x, double y) noexcept {
    return x >= blur.area.left && x < blur.area.right && y >= blur.area.top && y < blur.area.bottom;
}

// Whether that is so for any blur that lies before the mark.
bool isUnderBlur(std::span<const Piece> pieces, MarkId id, const auto& covers) {
    const auto mark = std::ranges::find_if(pieces, [id](const Piece& each) { return isOneOf(each, std::span(&id, 1)); });
    return std::any_of(mark, pieces.end(), [&](const Piece& each) {
        const auto* const blur = std::get_if<Blur>(&each);
        return blur && covers(*blur, std::get<marks::Mark>(*mark));
    });
}

}  // namespace

marks::Marks marksOn(const Sheet& sheet) {
    marks::Marks marks;
    for (const Piece& piece : sheet.pieces) {
        if (const auto* const mark = std::get_if<marks::Mark>(&piece)) {
            marks.push_back(*mark);
        }
    }
    return marks;
}

std::vector<Rect> blurredPlaces(std::span<const Piece> pieces) {
    std::vector<Rect> places;
    for (const Piece& piece : pieces) {
        if (const auto* const blur = std::get_if<Blur>(&piece)) {
            places.push_back(blur->area);
        }
    }
    return places;
}

std::optional<std::size_t> pieceAt(const Sheet& sheet, double x, double y, double reach) {
    for (std::size_t i = sheet.pieces.size(); i-- > 0;) {
        const auto* const blur = std::get_if<Blur>(&sheet.pieces[i]);
        if (blur ? lies(*blur, x, y) : isNear(std::get<marks::Mark>(sheet.pieces[i]), x, y, reach)) {
            return i;
        }
    }
    return std::nullopt;
}

std::optional<Blur> blurAt(const Sheet& sheet, double x, double y) {
    for (const Piece& piece : sheet.pieces | std::views::reverse) {
        if (const auto* const blur = std::get_if<Blur>(&piece); blur && lies(*blur, x, y)) {
            return *blur;
        }
    }
    return std::nullopt;
}

bool isHidden(const Sheet& sheet, MarkId id, double x, double y) {
    return isUnderBlur(sheet.pieces, id, [&](const Blur& blur, const marks::Mark&) { return lies(blur, x, y); });
}

bool isBlurred(std::span<const Piece> pieces, MarkId id) {
    return isUnderBlur(pieces, id, [](const Blur& blur, const marks::Mark& mark) { return !blur.area.intersected(marks::frameOf(mark)).empty(); });
}

void Drawing::put(const marks::Marks& marks, Series series) {
    std::vector<MarkId> ids = marks::idsOf(marks);
    Sheet next = now();
    for (const marks::Mark& mark : marks) {
        const auto known = std::ranges::find_if(next.pieces, [&](const Piece& each) { return isOneOf(each, std::span(&mark.id, 1)); });
        if (known == next.pieces.end()) {
            next.pieces.emplace_back(mark);
        } else {
            *known = mark;
        }
    }
    if (series != Series::None && series == series_ && ids == inSeries_ && !canRedo()) {
        steps_.pop_back();  // the last one goes on
        --current_;
    }
    if (change(std::move(next))) {
        series_ = series;
        inSeries_ = std::move(ids);
    }
}

void Drawing::remove(std::span<const MarkId> ids) {
    Sheet next = now();
    std::erase_if(next.pieces, [ids](const Piece& each) { return isOneOf(each, ids); });
    change(std::move(next));
}

void Drawing::remove(const Blur& blur) {
    Sheet next = now();
    std::erase(next.pieces, Piece(blur));
    change(std::move(next));
}

void Drawing::eraseAll() {
    Sheet next = now();
    std::erase_if(next.pieces, [](const Piece& each) { return !std::holds_alternative<Blur>(each); });
    change(std::move(next));
}

void Drawing::reorder(std::span<const MarkId> ids, bool toFront) {
    Sheet next = now();
    std::ranges::stable_partition(next.pieces, [&](const Piece& each) { return isOneOf(each, ids) != toFront; });
    change(std::move(next));
}

void Drawing::cropTo(const Rect& area) {
    const Rect inside = area.intersected(picture_);
    if (!inside.empty()) {
        Sheet next = now();
        next.crop = inside;
        change(std::move(next));
    }
}

void Drawing::blur(const Rect& area, std::uint64_t chance) {
    const Rect inside = area.intersected(picture_);
    if (!inside.empty()) {
        Sheet next = now();
        next.pieces.emplace_back(Blur{.area = inside, .chance = chance});
        change(std::move(next));
    }
}

void Drawing::undo() noexcept {
    current_ -= canUndo() ? 1 : 0;
    series_ = Series::None;
}

void Drawing::redo() noexcept {
    current_ += canRedo() ? 1 : 0;
    series_ = Series::None;
}

bool Drawing::change(Sheet sheet) {
    series_ = Series::None;
    if (sheet == now()) {
        return false;
    }
    steps_.resize(current_ + 1);
    steps_.push_back(std::move(sheet));
    ++current_;
    return true;
}

}  // namespace snip::draw

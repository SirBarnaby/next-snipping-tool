#include "draw/Sheet.h"

#include <algorithm>
#include <functional>
#include <iterator>
#include <utility>

namespace snip::draw {
namespace {

using marks::Mark;

bool isOneOf(const Mark& mark, std::span<const MarkId> ids) { return std::ranges::find(ids, mark.id) != ids.end(); }

}  // namespace

Extent turnedSize(Extent picture, int turns) noexcept { return turns % 2 == 0 ? picture : Extent{.width = picture.height, .height = picture.width}; }

Rect turnedPlace(Rect place, Extent picture, int turns) noexcept {
    for (int i = 0; i < turns; ++i) {
        const auto height = static_cast<std::int32_t>(turnedSize(picture, i).height);
        place = {height - place.bottom, place.left, height - place.top, place.right};
    }
    return place;
}

Extent finishedSize(const Sheet& sheet) noexcept {
    const auto around = 2 * static_cast<std::uint32_t>(sheet.border.width);
    return {.width = sheet.framing.width() + around, .height = sheet.framing.height() + around};
}

std::vector<Rect> blurredPlaces(std::span<const Mark> marks) {
    std::vector<Rect> places;
    for (const Mark& mark : marks) {
        if (marks::isBlur(mark)) {
            places.push_back(marks::frameOf(mark));
        }
    }
    return places;
}

bool isCovered(const Sheet& sheet, MarkId id, double x, double y) {
    const auto mark = std::ranges::find(sheet.marks, id, &Mark::id);
    return mark != sheet.marks.end() && std::any_of(std::next(mark), sheet.marks.end(), [x, y](const Mark& each) {
        const Rect place = marks::frameOf(each);
        return marks::isBlur(each) && x >= place.left && x < place.right && y >= place.top && y < place.bottom;
    });
}

void put(Sheet& sheet, const marks::Marks& marks) {
    for (const Mark& mark : marks) {
        if (const auto known = std::ranges::find(sheet.marks, mark.id, &Mark::id); known != sheet.marks.end()) {
            *known = mark;
        } else {
            sheet.marks.push_back(mark);
        }
    }
    std::ranges::stable_partition(sheet.marks, marks::isDim);
    if (const auto last = std::ranges::find_if(marks.rbegin(), marks.rend(), marks::isDim); last != marks.rend()) {
        for (Mark& mark : sheet.marks) {
            mark.style.opacity = marks::isDim(mark) ? last->style.opacity : mark.style.opacity;
        }
    }
}

void remove(Sheet& sheet, std::span<const MarkId> ids) {
    std::erase_if(sheet.marks, [ids](const Mark& each) { return isOneOf(each, ids); });
}

void reorder(Sheet& sheet, std::span<const MarkId> ids, bool toFront) {
    std::ranges::stable_partition(sheet.marks, [&](const Mark& each) { return isOneOf(each, ids) != toFront; });
    std::ranges::stable_partition(sheet.marks, marks::isDim);
}

void turn(Sheet& sheet, Extent picture) {
    for (Mark& mark : sheet.marks) {
        mark = marks::turned(std::move(mark), static_cast<int>(picture.height));
    }
    sheet.framing.crop = recorder::asArea(turnedPlace(recorder::asRect(sheet.framing.crop), picture, 1));
    if (sheet.framing.size) {
        std::swap(sheet.framing.size->width, sheet.framing.size->height);
    }
    sheet.turns = (sheet.turns + 1) % 4;
}

}  // namespace snip::draw

#include "recorder/Clip.h"

#include "core/Blur.h"
#include "recorder/FrameRenderer.h"
#include "recorder/Tone.h"
#include "recorder/gif/GifFormat.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <iterator>
#include <numeric>
#include <stdexcept>
#include <utility>
#include <vector>

namespace snip::recorder {
namespace {

// Rounded, but never nothing. `share` out of `whole` of it.
std::uint32_t scaled(std::uint32_t size, std::uint32_t share, std::uint32_t whole) {
    return std::max<std::uint32_t>(static_cast<std::uint32_t>((std::uint64_t{size} * share + whole / 2) / whole), 1);
}

Image filled(const Area& area, Rgb color) {
    Image image(area.width(), area.height());
    const auto pixels = image.pixels();
    for (std::size_t i = 0; i < pixels.size(); i += Image::BytesPerPixel) {
        storeColor(&pixels[i], color);
    }
    return image;
}

bool looksLike(const Image& picture, const Image& other, const Area& within, int ignored) {
    for (std::uint32_t y = within.top; y < within.bottom; ++y) {
        const auto row = picture.row(y);
        const auto otherRow = other.row(y);
        for (std::size_t i = std::size_t{within.left} * Image::BytesPerPixel; i < std::size_t{within.right} * Image::BytesPerPixel; i += Image::BytesPerPixel) {
            if (difference(loadColor(&row[i]), loadColor(&otherRow[i])) > ignored) {
                return false;
            }
        }
    }
    return true;
}

using marks::MarkId;

// Whoever has no marks shares nothing.
MarkIds listOf(std::vector<MarkId> ids) {
    return ids.empty() ? nullptr : std::make_shared<const std::vector<MarkId>>(std::move(ids));
}

enum class Likeness { Same, Different, Unknown };

// Whether both frames look the same, as far as that can be said without their pictures: equal tiles are
// stored once, so two others differ somewhere.
Likeness likenessOf(const Clip& clip, const ClipFrame& a, const ClipFrame& b) {
    const bool havePointerAlike = !clip.view.showsPointer || a.pointer == b.pointer;
    if (*a.picture == *b.picture && havePointerAlike && a.marks == b.marks) {
        return Likeness::Same;
    }
    if (a.marks || b.marks) {
        return Likeness::Unknown;  // they can cover it
    }
    const TileGrid& grid = clip.store->grid();
    const auto isCovered = [&](const Area& tile) {
        return clip.view.showsPointer && std::ranges::any_of(std::array{&a, &b}, [&](const ClipFrame* frame) {
                   return frame->pointer.shape && !overlap(frame->pointer.area(), tile).empty();
               });
    };
    for (std::size_t i = 0; i < grid.count(); ++i) {
        const Area tile = grid.areaOf(i);
        if (a.picture->tile(i) != b.picture->tile(i) && overlap(tile, clip.view.crop) == tile && !isCovered(tile)) {
            return Likeness::Different;
        }
    }
    return Likeness::Unknown;
}

}  // namespace

bool isIn(const MarkIds& ids, MarkId id) noexcept { return ids && std::ranges::find(*ids, id) != ids->end(); }

void append(std::vector<FrameRange>& ranges, FrameRange next) {
    if (ranges.empty() || next.first > ranges.back().end()) {
        ranges.push_back(next);
        return;
    }
    FrameRange& last = ranges.back();
    last.count = std::max(last.end(), next.end()) - last.first;
}

std::uint32_t View::longestFor(std::uint32_t side) noexcept { return std::min(scaled(side, LargestPercent, 100), gif::LongestSide); }

std::uint32_t View::percent() const noexcept { return scaled(100, width(), crop.width()); }

bool View::isPossible(Extent wanted) const noexcept {
    return wanted.width > 0 && wanted.height > 0 && wanted.width <= longestFor(crop.width()) && wanted.height <= longestFor(crop.height());
}

void View::resize(Extent wanted) noexcept {
    const Extent possible{.width = std::clamp(wanted.width, 1U, longestFor(crop.width())),
                          .height = std::clamp(wanted.height, 1U, longestFor(crop.height()))};
    const bool isAsCropped = possible == Extent{.width = crop.width(), .height = crop.height()};
    size = isAsCropped ? std::nullopt : std::optional(possible);
}

void View::scaleTo(std::uint32_t wantedPercent) noexcept {
    resize({.width = scaled(crop.width(), wantedPercent, 100), .height = scaled(crop.height(), wantedPercent, 100)});
}

void View::fitTo(Extent wanted) noexcept {
    const std::uint32_t width = wanted.width > 0 ? wanted.width : scaled(crop.width(), wanted.height, crop.height());
    resize({.width = width, .height = wanted.height > 0 ? wanted.height : scaled(crop.height(), wanted.width, crop.width())});
}

void View::cropTo(const Area& part) noexcept {
    const Extent now{.width = width(), .height = height()};
    const Area before = std::exchange(crop, part);
    if (size) {
        resize({.width = scaled(part.width(), now.width, before.width()), .height = scaled(part.height(), now.height, before.height())});
    }
}

Hundredths Clip::length() const {
    Hundredths sum{0};
    for (const std::size_t i : playOrder()) {
        sum += frames[i].delay;
    }
    return sum;
}

std::vector<std::size_t> Clip::playOrder() const {
    std::vector<std::size_t> order(frames.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    if (playsBackAndForth) {
        // The first and last frame are not shown twice, or the clip would stop there.
        for (std::size_t i = frames.size(); i > 2; --i) {
            order.push_back(i - 2);
        }
    }
    return order;
}

void Clip::remove(FrameRange range) {
    checkRange(range);
    if (range.count == frames.size()) {
        throw std::invalid_argument("A clip needs at least one frame");
    }
    const auto first = std::next(frames.begin(), static_cast<std::ptrdiff_t>(range.first));
    frames.erase(first, std::next(first, static_cast<std::ptrdiff_t>(range.count)));
}

void Clip::trimTo(FrameRange range) {
    checkRange(range);
    frames.resize(range.end());
    frames.erase(frames.begin(), std::next(frames.begin(), static_cast<std::ptrdiff_t>(range.first)));
}

std::vector<std::size_t> Clip::removeEveryOther() {
    std::vector<std::size_t> stays;
    std::vector<ClipFrame> next;
    for (std::size_t i = 0; i < frames.size(); ++i) {
        if (i % 2 == 1) {
            next.back().delay += frames[i].delay;
            continue;
        }
        stays.push_back(i);
        next.push_back(std::move(frames[i]));
    }
    frames = std::move(next);
    return stays;
}

void Clip::setDelay(FrameRange range, Hundredths delay) {
    checkRange(range);
    if (delay < ShortestDelay) {
        throw std::invalid_argument("Browsers don't play a frame that short");
    }
    for (std::size_t i = range.first; i < range.end(); ++i) {
        frames[i].delay = delay;
    }
}

std::vector<std::size_t> Clip::changeSpeed(std::uint32_t percent) {
    if (percent < SlowestSpeed || percent > FastestSpeed) {
        throw std::invalid_argument("Nobody could watch a clip at that speed");
    }
    return retime(std::exchange(speed, percent), percent, MostPerSecond);
}

std::vector<std::size_t> Clip::limitRate(std::uint32_t perSecond) {
    if (perSecond == 0) {
        throw std::invalid_argument("A clip has to go on");
    }
    return retime(speed, speed, std::min(perSecond, MostPerSecond));
}

// Whatever shows when the time for another frame has come is that frame. So a pause is never left out,
// however soon it begins after something else.
std::vector<std::size_t> Clip::retime(std::uint32_t from, std::uint32_t to, std::uint32_t perSecond) {
    // In parts of a hundredth that the speeds and the rate can all be written in. Rounded from the start
    // each time, so that nothing adds up over thousands of frames.
    const std::int64_t part = std::int64_t{to} * perSecond;
    const auto rounded = [part](std::int64_t time) { return Hundredths{static_cast<Hundredths::rep>((time + part / 2) / part)}; };
    const std::int64_t each = std::int64_t{100} * to;
    std::int64_t start = 0;
    std::int64_t due = 0;
    std::vector<std::size_t> stays;
    std::vector<Hundredths> starts;
    for (std::size_t i = 0; i < frames.size(); ++i) {
        const std::int64_t end = start + std::int64_t{frames[i].delay.count()} * from * perSecond;
        if (stays.empty() || due < end) {
            const std::int64_t begins = std::max(start, due);
            stays.push_back(i);
            starts.push_back(rounded(begins));
            due = begins + each;
        }
        start = end;
    }
    const Hundredths length = rounded(start);
    if (stays.size() > 1 && length - starts.back() < ShortestDelay) {
        stays.pop_back();
        starts.pop_back();
    }
    starts.push_back(std::max(length, starts.back() + ShortestDelay));
    std::vector<ClipFrame> next;
    next.reserve(stays.size());
    for (std::size_t i = 0; i < stays.size(); ++i) {
        next.push_back(std::move(frames[stays[i]]));
        next.back().delay = std::min(starts[i + 1] - starts[i], gif::LongestDelay);
    }
    frames = std::move(next);
    return stays;
}

std::uint32_t Clip::rate() const {
    if (frames.empty()) {
        return 0;
    }
    std::vector<std::int64_t> delays;
    std::ranges::transform(frames, std::back_inserter(delays), [](const ClipFrame& frame) { return std::int64_t{frame.delay.count()}; });
    const auto middle = delays.begin() + static_cast<std::ptrdiff_t>(delays.size() / 2);
    std::ranges::nth_element(delays, middle);
    const std::int64_t longest = *middle * 2;  // more is a pause
    std::int64_t sum = 0;
    std::int64_t count = 0;
    for (const std::int64_t delay : delays) {
        sum += delay <= longest ? delay : 0;
        count += delay <= longest ? 1 : 0;
    }
    return static_cast<std::uint32_t>(std::max<std::int64_t>((count * 100 + sum / 2) / sum, 1));
}

std::vector<std::size_t> Clip::removeUnchanged() {
    Clip asRecorded = *this;  // smaller, a change could be lost between the pixels
    asRecorded.view.size.reset();
    FrameRenderer renderer(asRecorded);
    const int ignored = stepsApart(view.colors.ignored);
    const bool isExact = ignored == 0 && Tone(view.colors).isNeutral();
    Image last;
    bool isLastThere = false;
    Area differs;  // where the picture can differ from `last`
    std::vector<std::size_t> stays;
    std::vector<ClipFrame> next;
    for (std::size_t i = 0; i < frames.size(); ++i) {
        // Unpacking every picture of a long video would take too long to wait for.
        Likeness likeness = i == 0 ? Likeness::Different : isExact ? likenessOf(*this, next.back(), frames[i]) : Likeness::Unknown;
        if (likeness == Likeness::Unknown) {
            if (!std::exchange(isLastThere, true)) {
                last = renderer.render(next.back());
                differs = {};
            }
            const Image& picture = renderer.render(frames[i]);
            differs = around(differs, renderer.changed());
            likeness = looksLike(picture, last, differs, ignored) ? Likeness::Same : Likeness::Different;
            if (likeness == Likeness::Different) {
                copyArea(picture, last, std::exchange(differs, {}));
            }
        } else if (likeness == Likeness::Different) {
            isLastThere = false;
        }
        if (likeness == Likeness::Same) {
            next.back().delay += frames[i].delay;
            continue;
        }
        stays.push_back(i);
        next.push_back(std::move(frames[i]));
    }
    frames = std::move(next);
    return stays;
}

void Clip::insert(std::size_t place, std::span<const ClipFrame> added) {
    if (place > frames.size()) {
        throw std::invalid_argument("There is no such place");
    }
    const std::vector<ClipFrame> copies(added.begin(), added.end());  // they may be from these frames
    frames.insert(frames.begin() + static_cast<std::ptrdiff_t>(place), copies.begin(), copies.end());
}

void Clip::reverse(std::span<const FrameRange> ranges) {
    std::vector<std::size_t> places;
    for (const FrameRange& range : ranges) {
        checkRange(range);
        for (std::size_t i = 0; i < range.count; ++i) {
            places.push_back(range.first + i);
        }
    }
    for (std::size_t i = 0; i < places.size() / 2; ++i) {
        std::swap(frames[places[i]], frames[places[places.size() - 1 - i]]);
    }
}

void Clip::freeze(FrameRange range, const Mask& mask) {
    checkRange(range);
    const std::size_t source = range.first == 0 ? 0 : range.first - 1;
    const auto stays = frames[source].picture;
    takeFrom(*stays, {.first = source + 1, .count = range.end() - source - 1}, mask);
}

void Clip::freezeTo(std::size_t stays, FrameRange range, const Mask& mask) {
    checkRange({.first = stays});
    checkRange(range);
    const auto picture = frames[stays].picture;
    takeFrom(*picture, range, mask);
}

std::vector<std::size_t> Clip::hide(std::span<const FrameRange> ranges, std::size_t shown, const Area& area, const Cover& cover) {
    checkRange({.first = shown});
    const std::vector<bool> isMeant = areIn(ranges);
    std::vector<std::size_t> stayed;
    const Area place = overlap(area, view.crop);
    if (!place.empty()) {
        hides = true;
        const StoredPicture covered = store->paint(*frames[shown].picture, place, cover.color ? filled(place, *cover.color) : blurredIn(frames[shown], place, cover.chance));
        Mask mask(store->width(), store->height());
        mask.fill(place);
        for (const FrameRange& range : ranges) {
            takeFrom(covered, range, mask);
        }
    }
    std::vector<ClipFrame> next;
    for (std::size_t i = 0; i < frames.size(); ++i) {
        ClipFrame& frame = frames[i];
        if (isMeant[i] && frame.pointer.shape && !overlap(frame.pointer.area(), place).empty()) {
            frame.pointer = {};
        }
        const bool isLikeTheLast = i > 0 && isMeant[i - 1] && isMeant[i] && frame.pointer == next.back().pointer && frame.marks == next.back().marks &&
                                   *frame.picture == *next.back().picture;
        if (isLikeTheLast && !place.empty()) {
            next.back().delay += frame.delay;
        } else {
            stayed.push_back(i);
            next.push_back(std::move(frame));
        }
    }
    frames = std::move(next);
    return stayed;
}

// Only what can be seen may lend its colors, so nothing of what was cropped away.
Image Clip::blurredIn(const ClipFrame& frame, const Area& place, std::uint64_t chance) const {
    Image seen(view.crop.width(), view.crop.height());
    store->read(*frame.picture, view.crop, seen);
    const Rect inside = asRect(place).moved(-static_cast<int>(view.crop.left), -static_cast<int>(view.crop.top));
    return blurred(seen, {.area = inside, .chance = chance}, std::span(&inside, 1));
}

void Clip::takeFrom(const StoredPicture& source, FrameRange range, const Mask& mask) {
    const std::size_t first = range.first;
    const std::size_t end = range.end();
    std::vector<const StoredPicture*> pictures;
    for (std::size_t i = first; i < end; ++i) {
        pictures.push_back(frames[i].picture.get());
    }
    std::vector<StoredPicture> frozen = store->combine(pictures, source, mask);
    for (std::size_t i = first; i < end; ++i) {
        StoredPicture& now = frozen[i - first];
        if (now == *frames[i].picture) {
            continue;  // or painting over what never moves would be an edit
        }
        const bool isLikeTheLast = i > first && now == *frames[i - 1].picture;
        frames[i].picture =
            isLikeTheLast ? frames[i - 1].picture : std::make_shared<const StoredPicture>(std::move(now));
    }
}

void Clip::checkRange(FrameRange range) const {
    if (range.count == 0 || range.first >= frames.size() ||
        range.count > frames.size() - range.first) {
        throw std::invalid_argument("There are no such frames");
    }
}

std::vector<bool> Clip::areIn(std::span<const FrameRange> ranges) const {
    std::vector<bool> areIn(frames.size());
    for (const FrameRange& range : ranges) {
        checkRange(range);
        std::fill_n(areIn.begin() + static_cast<std::ptrdiff_t>(range.first), range.count, true);
    }
    return areIn;
}

// ---- What lies over the pictures ----

void Clip::addMark(ClipMark mark, std::span<const FrameRange> ranges) {
    const MarkId id = mark.mark.id;
    marks.push_back(std::move(mark));
    showMark(id, ranges);
}

void Clip::changeMark(ClipMark mark) {
    if (const auto found = std::ranges::find(marks, mark.mark.id, [](const ClipMark& each) { return each.mark.id; }); found != marks.end()) {
        *found = std::move(mark);
    }
}

void Clip::removeMark(MarkId id) {
    showMark(id, {});
    std::erase_if(marks, [id](const ClipMark& each) { return each.mark.id == id; });
}

void Clip::bringToFront(MarkId id) {
    std::ranges::stable_partition(marks, [id](const ClipMark& each) { return each.mark.id != id; });
}

void Clip::sendToBack(MarkId id) {
    std::ranges::stable_partition(marks, [id](const ClipMark& each) { return each.mark.id == id; });
}

void Clip::showMark(MarkId id, std::span<const FrameRange> ranges) {
    const std::vector<bool> isMeant = areIn(ranges);
    // Frames that show the same go on sharing one list.
    std::vector<std::pair<MarkIds, MarkIds>> changed;
    for (std::size_t i = 0; i < frames.size(); ++i) {
        ClipFrame& frame = frames[i];
        if (isIn(frame.marks, id) == isMeant[i]) {
            continue;
        }
        auto known = std::ranges::find(changed, frame.marks, &decltype(changed)::value_type::first);
        if (known == changed.end()) {
            std::vector<MarkId> ids = frame.marks ? *frame.marks : std::vector<MarkId>{};
            if (std::erase(ids, id) == 0) {
                ids.push_back(id);
            }
            known = changed.insert(changed.end(), {frame.marks, listOf(std::move(ids))});
        }
        frame.marks = known->second;
    }
}

std::vector<FrameRange> Clip::framesWith(MarkId id) const {
    std::vector<FrameRange> ranges;
    for (std::size_t i = 0; i < frames.size(); ++i) {
        if (isIn(frames[i].marks, id)) {
            append(ranges, {.first = i});
        }
    }
    return ranges;
}

MarkId Clip::lastMark() const noexcept {
    MarkId last = 0;
    for (const ClipMark& each : marks) {
        last = std::max(last, each.mark.id);
    }
    for (const ClipFrame& frame : frames) {
        for (std::size_t i = 0; frame.marks && i < frame.marks->size(); ++i) {
            last = std::max(last, (*frame.marks)[i]);
        }
    }
    return last;
}

}  // namespace snip::recorder

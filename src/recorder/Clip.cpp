#include "recorder/Clip.h"

#include <algorithm>
#include <iterator>
#include <numeric>
#include <stdexcept>
#include <utility>
#include <vector>

namespace snip::recorder {
namespace {

std::uint32_t scaled(std::uint32_t size, std::uint32_t percent) {
    return std::max<std::uint32_t>(
        static_cast<std::uint32_t>((std::uint64_t{size} * percent + 50) / 100), 1);
}

}  // namespace

std::uint32_t View::width() const noexcept { return scaled(crop.width(), percent); }
std::uint32_t View::height() const noexcept { return scaled(crop.height(), percent); }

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
    frames.resize(range.first + range.count);
    frames.erase(frames.begin(), std::next(frames.begin(), static_cast<std::ptrdiff_t>(range.first)));
}

void Clip::removeEveryOther() {
    const std::size_t kept = (frames.size() + 1) / 2;
    for (std::size_t i = 0; i < kept; ++i) {
        ClipFrame frame = frames[i * 2];
        if (i * 2 + 1 < frames.size()) {
            frame.delay += frames[i * 2 + 1].delay;
        }
        frames[i] = std::move(frame);
    }
    frames.resize(kept);
}

void Clip::setDelay(FrameRange range, Hundredths delay) {
    checkRange(range);
    if (delay < ShortestDelay) {
        throw std::invalid_argument("Browsers don't play a frame that short");
    }
    for (std::size_t i = range.first; i < range.first + range.count; ++i) {
        frames[i].delay = delay;
    }
}

void Clip::freeze(FrameRange range, const Mask& mask) {
    checkRange(range);
    const std::size_t source = range.first == 0 ? 0 : range.first - 1;
    takeFrom(source, {.first = source + 1, .count = range.first + range.count - source - 1}, mask);
}

void Clip::freezeAll(std::size_t stays, const Mask& mask) {
    checkRange({.first = stays});
    takeFrom(stays, {.first = 0, .count = frames.size()}, mask);
}

void Clip::takeFrom(std::size_t source, FrameRange range, const Mask& mask) {
    const auto stays = frames[source].picture;
    const std::size_t first = range.first;
    const std::size_t end = range.first + range.count;
    std::vector<const StoredPicture*> pictures;
    for (std::size_t i = first; i < end; ++i) {
        pictures.push_back(frames[i].picture.get());
    }
    std::vector<StoredPicture> frozen = store->combine(pictures, *stays, mask);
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

}  // namespace snip::recorder

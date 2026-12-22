#include "recorder/Clip.h"

#include <algorithm>
#include <iterator>
#include <numeric>
#include <stdexcept>

namespace snip::recorder {
namespace {

std::uint32_t scaled(std::uint32_t size, std::uint32_t percent) {
    return std::max<std::uint32_t>(
        static_cast<std::uint32_t>((std::uint64_t{size} * percent + 50) / 100), 1);
}

}  // namespace

std::uint32_t View::width() const noexcept { return scaled(crop.width(), percent); }
std::uint32_t View::height() const noexcept { return scaled(crop.height(), percent); }

Hundredths Clip::length() const noexcept {
    const auto add = [](Hundredths sum, const ClipFrame& frame) { return sum + frame.delay; };
    const Hundredths once = std::accumulate(frames.begin(), frames.end(), Hundredths{0}, add);
    if (!playsBackAndForth || frames.size() < 3) {
        return once;
    }
    return once * 2 - frames.front().delay - frames.back().delay;
}

std::vector<std::size_t> Clip::playOrder() const {
    std::vector<std::size_t> order(frames.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    if (playsBackAndForth) {
        // The first and last frame are not shown twice, or the clip would stop there.
        for (std::size_t i = frames.size() - 1; i-- > 1;) {
            order.push_back(i);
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

void Clip::freeze(FrameRange range, const Mask& mask, PictureStore& store) {
    checkRange(range);
    const std::size_t source = range.first == 0 ? 0 : range.first - 1;
    const auto stays = frames[source].picture;
    for (std::size_t i = source + 1; i < range.first + range.count; ++i) {
        frames[i].picture = std::make_shared<const StoredPicture>(
            store.combine(*frames[i].picture, *stays, mask));
    }
}

void Clip::checkRange(FrameRange range) const {
    if (range.count == 0 || range.first >= frames.size() ||
        range.count > frames.size() - range.first) {
        throw std::invalid_argument("There are no such frames");
    }
}

}  // namespace snip::recorder

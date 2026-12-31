#include "recorder/gif/GifEncoder.h"

#include <algorithm>
#include <chrono>
#include <stdexcept>
#include <utility>

namespace snip::recorder::gif {
namespace {

std::uint32_t checkedSide(std::uint32_t side) {
    if (side == 0 || side > LongestSide) {
        throw std::invalid_argument("A GIF side is 1 to 65535 pixels");
    }
    return side;
}

// The longest delay that fits, without leaving too little for the next one.
Hundredths takeDelay(Hundredths& left) {
    Hundredths delay = std::min(left, LongestDelay);
    if (left > delay) {
        delay = std::min(delay, left - ShortestDelay);
    }
    left -= delay;
    return delay;
}

bool isReady(const std::future<Bytes>& result) {
    return result.wait_for(std::chrono::seconds{0}) == std::future_status::ready;
}

}  // namespace

GifEncoder::GifEncoder(std::uint32_t width, std::uint32_t height, GifSink& sink,
                       EncodingThreads& threads, Palette palette, std::uint32_t repeats)
    : width_(checkedSide(width)),
      height_(checkedSide(height)),
      sink_(sink),
      threads_(threads),
      palette_(std::move(palette)),
      start_{.width = width, .height = height, .mostColors = palette_.most, .repeats = repeats},
      latest_(std::make_shared<Picture>(width, height)),
      shown_(std::make_shared<Picture>(width, height)) {
    const auto noFrame = std::make_shared<RowProgress>();
    noFrame->finishRows(height);
    latestProgress_ = noFrame;
}

void GifEncoder::add(const Image& image, Hundredths start, const Area& changed) {
    if (image.width() != width_ || image.height() != height_ || around(whole(), changed) != whole()) {
        throw std::invalid_argument("Every frame needs the size of the GIF");
    }
    if (finished_) {
        throw std::logic_error("The GIF is finished");
    }
    frameSizes_.push_back(0);
    const Older used = spareOne();
    const std::shared_ptr<Picture>& picture = used.picture;
    picture->copy(image, around(used.missed, changed));
    const Area area = changedArea(*latest_, *picture, changed);
    if (area.empty()) {
        spare_.push_back({.picture = picture, .missed = {}});
        return;
    }
    checkTime(start);
    if (!sharedTable_) {
        startFile(*picture, area);
    }
    const bool sharedHasAll = shareNewColors(*picture, area);
    auto progress = std::make_shared<RowProgress>();
    for (Pending& each : pending_) {
        each.before.missed = around(each.before.missed, area);
    }
    for (Older& each : spare_) {
        each.missed = around(each.missed, area);
    }
    pending_.push_back({.number = frameSizes_.size() - 1,
                        .start = start,
                        .before = {.picture = latest_, .missed = area},
                        .frame = threads_.start({.before = latest_,
                                                 .wanted = picture,
                                                 .shown = shown_,
                                                 .area = area,
                                                 .shared = *sharedTable_,
                                                 .sharedHasAll = sharedHasAll,
                                                 .most = palette_.fixed ? 0 : palette_.most,
                                                 .closeness = palette_.closeness,
                                                 .previousFrame = latestProgress_,
                                                 .progress = progress})});
    latest_ = picture;
    latestProgress_ = std::move(progress);
    writeReady();
}

void GifEncoder::finish(Hundredths end) {
    if (pending_.empty()) {
        throw std::logic_error("A GIF needs a frame");
    }
    checkTime(end);
    writeStarted();
    writeFirst(end);
    Bytes last;
    putEnd(last);
    sink_.append(last);
    finished_ = true;
}

GifEncoder::Older GifEncoder::spareOne() {
    if (spare_.empty()) {
        return {.picture = std::make_shared<Picture>(width_, height_), .missed = whole()};
    }
    Older older = std::move(spare_.back());
    spare_.pop_back();
    return older;
}

// The first frame decides which colors come first in the table, most used first.
void GifEncoder::startFile(const Picture& first, const Area& area) {
    if (palette_.fixed) {
        sharedTable_ = palette_.fixed;
    } else {
        ColorCounter colors;
        countNewColors(*latest_, first, area, colors);
        sharedTable_ = ColorTable::forColors(colors, palette_.most);
    }
    Bytes start;
    putStart(start, start_, *sharedTable_);
    sink_.append(start);
}

// Makes room for the frame's colors in the shared table, if they fit.
bool GifEncoder::shareNewColors(const Picture& picture, const Area& area) {
    if (!findMissingColors(picture, area)) {
        return false;
    }
    if (!missingColors_.entries().empty()) {
        sharedTable_->add(missingColors_);
        Bytes start;
        putStart(start, start_, *sharedTable_);
        sink_.replaceStart(start);
    }
    return true;
}

// Gives up as soon as there are more than fit, which is right away for a photo.
bool GifEncoder::findMissingColors(const Picture& picture, const Area& area) {
    const std::size_t room = palette_.most - sharedTable_->colors().size();  // none in a fixed one
    missingColors_.clear();
    Rgb known = NothingYet;
    for (std::uint32_t y = area.top; y < area.bottom; ++y) {
        const auto before = latest_->row(y);
        const auto now = picture.row(y);
        for (std::uint32_t x = area.left; x < area.right; ++x) {
            if (now[x] == known || now[x] == before[x]) {
                continue;
            }
            if (sharedTable_->find(now[x])) {
                known = now[x];
                continue;
            }
            missingColors_.add(now[x]);
            if (missingColors_.entries().size() > room) {
                return false;
            }
        }
    }
    return true;
}

// Waits for the threads if they fall behind, because every waiting frame takes memory.
void GifEncoder::writeReady() {
    const std::size_t mostWaiting = threads_.count() + 2;
    while (pending_.size() > 1 &&
           (pending_.size() > mostWaiting || isReady(pending_.front().frame))) {
        writeFirst(pending_[1].start);
    }
}

void GifEncoder::writeStarted() {
    while (pending_.size() > 1) {
        writeFirst(pending_[1].start);
    }
}

void GifEncoder::checkTime(Hundredths time) const {
    if (!pending_.empty() && time - pending_.back().start < ShortestDelay) {
        throw std::invalid_argument("Browsers don't keep to a delay this short");
    }
}

void GifEncoder::writeFirst(Hundredths end) {
    Pending first = std::move(pending_.front());
    pending_.pop_front();
    const Bytes frame = first.frame.get();
    spare_.push_back(std::move(first.before));
    Bytes out;
    out.reserve(frame.size() + 64);
    Hundredths left = end - first.start;
    putDelay(out, takeDelay(left));
    out.insert(out.end(), frame.begin(), frame.end());
    while (left > Hundredths::zero()) {
        putPause(out, takeDelay(left));
    }
    sink_.append(out);
    frameSizes_[first.number] = out.size();
}

}  // namespace snip::recorder::gif

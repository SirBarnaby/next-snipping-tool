#include "recorder/gif/GifEncoder.h"

#include "recorder/gif/FrameEncoder.h"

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
                       EncodingThreads& threads)
    : width_(checkedSide(width)),
      height_(checkedSide(height)),
      sink_(sink),
      threads_(threads),
      latest_(std::make_shared<const Picture>(width, height)),
      shown_(std::make_shared<Picture>(width, height)) {
    const auto noFrame = std::make_shared<RowProgress>();
    noFrame->finishRows(height);
    latestProgress_ = noFrame;
}

void GifEncoder::add(const Image& image, Hundredths delay) {
    if (delay < ShortestDelay) {
        throw std::invalid_argument("Browsers don't keep to a delay this short");
    }
    if (image.width() != width_ || image.height() != height_) {
        throw std::invalid_argument("Every frame needs the size of the GIF");
    }
    if (finished_) {
        throw std::logic_error("The GIF is finished");
    }
    auto picture = std::make_shared<const Picture>(image);
    const Area area = changedArea(*latest_, *picture);
    if (area.empty()) {
        pending_.back().delay += delay;
        return;
    }
    if (!sharedTable_) {
        startFile(*picture);
    }
    const bool sharedHasAll = shareNewColors(*picture, area);
    auto progress = std::make_shared<RowProgress>();
    auto encode = [frame = FrameTask{.before = latest_,
                                     .wanted = picture,
                                     .shown = shown_,
                                     .area = area,
                                     .shared = *sharedTable_,
                                     .sharedHasAll = sharedHasAll,
                                     .previousFrame = latestProgress_,
                                     .progress = progress}](auto& workspace) {
        return encodeFrame(frame, workspace);
    };
    pending_.push_back({.delay = delay, .frame = threads_.start(std::move(encode))});
    latest_ = std::move(picture);
    latestProgress_ = std::move(progress);
    writeReady();
}

void GifEncoder::finish() {
    if (pending_.empty()) {
        throw std::logic_error("A GIF needs a frame");
    }
    while (!pending_.empty()) {
        writeFirst();
    }
    Bytes end;
    putEnd(end);
    write(end);
    finished_ = true;
}

// The first frame decides which colors come first in the table, most used first.
void GifEncoder::startFile(const Picture& first) {
    ColorCounter colors;
    for (std::uint32_t y = 0; y < height_; ++y) {
        for (const Rgb color : first.row(y)) {
            colors.add(color);
        }
    }
    sharedTable_ = ColorTable::forColors(colors);
    Bytes start;
    putStart(start, width_, height_, *sharedTable_);
    putRepeatForever(start);
    write(start);
}

// Makes room for the frame's colors in the shared table, if they fit.
bool GifEncoder::shareNewColors(const Picture& picture, const Area& area) {
    if (!findMissingColors(picture, area)) {
        return false;
    }
    if (!missingColors_.entries().empty()) {
        sharedTable_->tryAdd(missingColors_);
        Bytes start;
        putStart(start, width_, height_, *sharedTable_);
        sink_.replaceStart(start);
    }
    return true;
}

// Gives up as soon as there are more than fit, which is right away for a photo.
bool GifEncoder::findMissingColors(const Picture& picture, const Area& area) {
    const std::size_t room = ColorTable::MostColors - sharedTable_->colors().size();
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

// Leaves the newest frame, because the next picture may be the same and make it last longer.
// Waits for the threads if they fall behind, because every waiting frame takes memory.
void GifEncoder::writeReady() {
    const std::size_t mostWaiting = threads_.count() + 2;
    while (pending_.size() > 1 &&
           (pending_.size() > mostWaiting || isReady(pending_.front().frame))) {
        writeFirst();
    }
}

void GifEncoder::writeFirst() {
    Pending first = std::move(pending_.front());
    pending_.pop_front();
    const Bytes frame = first.frame.get();
    Bytes out;
    out.reserve(frame.size() + 64);
    putDelay(out, takeDelay(first.delay));
    out.insert(out.end(), frame.begin(), frame.end());
    while (first.delay > Hundredths::zero()) {
        putPause(out, takeDelay(first.delay));
    }
    write(out);
}

void GifEncoder::write(const Bytes& bytes) {
    sink_.append(bytes);
    bytesWritten_ += bytes.size();
}

}  // namespace snip::recorder::gif

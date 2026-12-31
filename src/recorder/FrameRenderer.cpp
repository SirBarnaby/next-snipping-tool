#include "recorder/FrameRenderer.h"

#include "recorder/Color.h"

#include <algorithm>
#include <cstddef>
#include <utility>

namespace snip::recorder {

FrameRenderer::FrameRenderer(const Clip& clip) : FrameRenderer(clip, {.width = clip.view.width(), .height = clip.view.height()}) {}

FrameRenderer::FrameRenderer(const Clip& clip, Extent size)
    : store_(clip.store), view_(clip.view), recorded_(view_.crop.width(), view_.crop.height()), marks_(clip.marks) {
    if (!marks_.empty()) {
        marked_ = Image(recorded_.width(), recorded_.height());
    }
    if (const Extent whole{.width = recorded_.width(), .height = recorded_.height()}; size != whole) {
        resizer_.emplace(whole, size, view_.isSharp);
        resized_ = Image(size.width, size.height);
    }
    setColors(view_.colors);
}

void FrameRenderer::setColors(const ColorChoice& colors) {
    view_.colors = colors;
    tone_.reset();
    if (const Tone tone(colors); !tone.isNeutral()) {
        tone_ = tone;
    }
    isToneNew_ = true;
}

const Image& FrameRenderer::render(const ClipFrame& frame) {
    Area changed = store_->read(*frame.picture, view_.crop, recorded_, read_.get(),
                                std::exchange(pointer_, {}));
    read_ = frame.picture;

    if (view_.showsPointer && frame.pointer.shape) {
        pointer_ = overlap(frame.pointer.area(), view_.crop);
        changed = around(changed, pointer_);
        frame.pointer.shape->draw(recorded_, frame.pointer.left - static_cast<int>(view_.crop.left),
                                  frame.pointer.top - static_cast<int>(view_.crop.top));
    }
    if (!marks_.empty()) {
        changed = layMarks(frame, changed);
    }
    const Image& whole = marks_.empty() ? recorded_ : marked_;
    changed_ = {};
    if (!changed.empty()) {
        changed_ = {.left = changed.left - view_.crop.left,
                    .top = changed.top - view_.crop.top,
                    .right = changed.right - view_.crop.left,
                    .bottom = changed.bottom - view_.crop.top};
    }
    if (resizer_ && !changed_.empty()) {
        changed_ = resizer_->resize(whole, resized_, changed_.top, changed_.bottom);
    }
    const Image& sized = resizer_ ? resized_ : whole;
    if (std::exchange(isToneNew_, false)) {
        changed_ = {.right = sized.width(), .bottom = sized.height()};
    }
    if (!tone_) {
        return sized;
    }
    if (toned_.width() != sized.width() || toned_.height() != sized.height()) {
        toned_ = Image(sized.width(), sized.height());
    }
    tone_->apply(sized, toned_, changed_);
    return toned_;
}

Area FrameRenderer::layMarks(const ClipFrame& frame, const Area& changed) {
    const Rect crop = asRect(view_.crop);
    Area area = changed;
    if (frame.marks != laid_) {
        const MarkIds before = std::exchange(laid_, frame.marks);
        for (const ClipMark& each : marks_) {
            if (isIn(frame.marks, each.mark.id) != isIn(before, each.mark.id)) {
                const Rect place = each.picture->place().intersected(crop);
                area = place.empty() ? area : around(area, asArea(place));
            }
        }
    }
    if (area.empty()) {
        return area;
    }
    const Rect part = asRect(area);
    copyArea(recorded_, marked_, asArea(part.moved(-crop.left, -crop.top)));
    for (const ClipMark& each : marks_) {
        if (isIn(frame.marks, each.mark.id)) {
            each.picture->draw(marked_, {crop.left, crop.top}, part);
        }
    }
    return area;
}

void copyArea(const Image& from, Image& to, const Area& area) {
    const std::size_t start = std::size_t{area.left} * Image::BytesPerPixel;
    for (std::uint32_t y = area.top; y < area.bottom; ++y) {
        std::ranges::copy(from.row(y).subspan(start, std::size_t{area.width()} * Image::BytesPerPixel), to.row(y).begin() + static_cast<std::ptrdiff_t>(start));
    }
}

void hideUnchanged(Image& image, const Image& before, std::uint32_t color, std::uint32_t ignored) {
    const int most = stepsApart(ignored);
    const auto pixels = image.pixels();
    const auto others = before.pixels();
    for (std::size_t i = 0; i < pixels.size(); i += Image::BytesPerPixel) {
        if (difference(loadColor(&pixels[i]), loadColor(&others[i])) <= most) {
            storeColor(&pixels[i], color);
        }
    }
}

}  // namespace snip::recorder

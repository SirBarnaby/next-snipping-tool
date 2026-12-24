#include "recorder/FrameRenderer.h"

#include "recorder/Color.h"

#include <cstddef>
#include <utility>

namespace snip::recorder {

FrameRenderer::FrameRenderer(const Clip& clip) : FrameRenderer(clip, clip.view.width(), clip.view.height()) {}

FrameRenderer::FrameRenderer(const Clip& clip, std::uint32_t width, std::uint32_t height)
    : store_(clip.store), view_(clip.view), recorded_(view_.crop.width(), view_.crop.height()) {
    if (width != recorded_.width() || height != recorded_.height()) {
        resizer_.emplace(recorded_.width(), recorded_.height(), width, height);
        resized_ = Image(width, height);
    }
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
    changed_ = {};
    if (!changed.empty()) {
        changed_ = {.left = changed.left - view_.crop.left,
                    .top = changed.top - view_.crop.top,
                    .right = changed.right - view_.crop.left,
                    .bottom = changed.bottom - view_.crop.top};
    }
    if (!resizer_) {
        return recorded_;
    }
    if (!changed_.empty()) {
        changed_ = resizer_->resize(recorded_, resized_, changed_.top, changed_.bottom);
    }
    return resized_;
}

void hideUnchanged(Image& image, const Image& before, std::uint32_t color) {
    const auto pixels = image.pixels();
    const auto others = before.pixels();
    for (std::size_t i = 0; i < pixels.size(); i += Image::BytesPerPixel) {
        if (loadColor(&pixels[i]) == loadColor(&others[i])) {
            storeColor(&pixels[i], color);
        }
    }
}

}  // namespace snip::recorder

#include "recorder/FrameRenderer.h"

#include "recorder/Color.h"

#include <cstddef>
#include <utility>

namespace snip::recorder {

FrameRenderer::FrameRenderer(const Clip& clip)
    : store_(clip.store), view_(clip.view), recorded_(view_.crop.width(), view_.crop.height()) {
    if (view_.percent != 100) {
        resizer_.emplace(view_.crop.width(), view_.crop.height(), view_.width(), view_.height());
        resized_ = Image(view_.width(), view_.height());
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
    if (!resizer_) {
        return recorded_;
    }
    if (!changed.empty()) {
        resizer_->resize(recorded_, resized_, changed.top - view_.crop.top,
                         changed.bottom - view_.crop.top);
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

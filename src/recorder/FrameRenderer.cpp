#include "recorder/FrameRenderer.h"

#include <cstddef>
#include <cstring>

namespace snip::recorder {

FrameRenderer::FrameRenderer(const PictureStore& store, const View& view)
    : store_(store), view_(view), recorded_(view.crop.width(), view.crop.height()) {
    if (view.percent != 100) {
        resizer_.emplace(view.crop.width(), view.crop.height(), view.width(), view.height());
        resized_ = Image(view.width(), view.height());
    }
}

const Image& FrameRenderer::render(const ClipFrame& frame) {
    store_.readChanges(read_.get(), *frame.picture, view_.crop, recorded_);
    read_ = frame.picture;

    const Image* picture = &recorded_;
    if (view_.showsPointer && frame.pointer.shape) {
        withPointer_ = recorded_;
        frame.pointer.shape->draw(withPointer_,
                                  frame.pointer.left - static_cast<int>(view_.crop.left),
                                  frame.pointer.top - static_cast<int>(view_.crop.top));
        picture = &withPointer_;
    }
    if (resizer_) {
        resizer_->resize(*picture, resized_);
        picture = &resized_;
    }
    return *picture;
}

void hideUnchanged(Image& image, const Image& before, std::uint32_t color) {
    constexpr std::uint32_t ColorBits = 0x00FFFFFF;
    const auto pixels = image.pixels();
    const auto others = before.pixels();
    for (std::size_t i = 0; i < pixels.size(); i += Image::BytesPerPixel) {
        std::uint32_t pixel = 0;
        std::uint32_t other = 0;
        std::memcpy(&pixel, &pixels[i], sizeof pixel);
        std::memcpy(&other, &others[i], sizeof other);
        if (((pixel ^ other) & ColorBits) == 0) {
            pixel = (pixel & ~ColorBits) | color;
            std::memcpy(&pixels[i], &pixel, sizeof pixel);
        }
    }
}

}  // namespace snip::recorder

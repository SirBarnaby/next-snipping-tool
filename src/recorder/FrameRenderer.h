#pragma once

#include "core/Image.h"
#include "recorder/Clip.h"
#include "recorder/PictureStore.h"
#include "recorder/Resizer.h"

#include <cstdint>
#include <memory>
#include <optional>

namespace snip::recorder {

// Makes the pictures of a clip as they go into the GIF. Quickest for frames one after the
// other, because it reads only what is different from the last one.
class FrameRenderer {
public:
    // Keeps using `store` until it is destroyed.
    FrameRenderer(const PictureStore& store, const View& view);

    // Valid until the next call.
    const Image& render(const ClipFrame& frame);

private:
    const PictureStore& store_;
    View view_;
    std::shared_ptr<const StoredPicture> read_;  // what is in recorded_
    Image recorded_;
    Image withPointer_;
    std::optional<Resizer> resizer_;
    Image resized_;
};

// Paints over what is the same in both pictures, so what a frame adds stands out. `color` is
// 0x00RRGGBB.
void hideUnchanged(Image& image, const Image& before, std::uint32_t color);

}  // namespace snip::recorder

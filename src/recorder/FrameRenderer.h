#pragma once

#include "core/Image.h"
#include "recorder/Area.h"
#include "recorder/Clip.h"
#include "recorder/PictureStore.h"
#include "recorder/Resizer.h"
#include "recorder/Tone.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace snip::recorder {

// Makes the pictures of a clip as they go into the GIF. Quickest for frames one after the
// other, because it reads only what is different from the last one.
class FrameRenderer {
public:
    // For the frames of `clip`, as its view is now.
    explicit FrameRenderer(const Clip& clip);
    // The same in another size.
    FrameRenderer(const Clip& clip, Extent size);

    // From the next call on. What else there is to a picture is kept.
    void setColors(const ColorChoice& colors);

    // Valid until the next call.
    const Image& render(const ClipFrame& frame);
    // Where that one can differ from the one before it, in its own pixels. The first is new everywhere.
    [[nodiscard]] const Area& changed() const noexcept { return changed_; }

private:
    // Returns the area that is new with them.
    [[nodiscard]] Area layMarks(const ClipFrame& frame, const Area& changed);

    std::shared_ptr<const PictureStore> store_;
    View view_;
    std::shared_ptr<const StoredPicture> read_;  // what is in recorded_
    Area pointer_;  // where a pointer covers it there
    Image recorded_;
    std::vector<ClipMark> marks_;
    MarkIds laid_;  // those that lie on marked_
    Image marked_;  // only if there are any
    std::optional<Resizer> resizer_;
    Image resized_;
    std::optional<Tone> tone_;
    bool isToneNew_ = false;
    Image toned_;
    Area changed_;
};

// To the same place in another picture of the same size.
void copyArea(const Image& from, Image& to, const Area& area);

// Paints over what is the same in both pictures, so what a frame adds stands out. `color` is
// 0x00RRGGBB. `ignored` are the changes that count as none, see ColorChoice.
void hideUnchanged(Image& image, const Image& before, std::uint32_t color, std::uint32_t ignored = 0);

}  // namespace snip::recorder

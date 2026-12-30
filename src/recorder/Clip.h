#pragma once

#include "recorder/Area.h"
#include "recorder/ColorChoice.h"
#include "recorder/Hundredths.h"
#include "recorder/Mask.h"
#include "recorder/PictureStore.h"
#include "recorder/Pointer.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace snip::recorder {

struct ClipFrame {
    std::shared_ptr<const StoredPicture> picture;
    PointerPlace pointer;
    Hundredths delay{ShortestDelay};

    friend bool operator==(const ClipFrame&, const ClipFrame&) = default;
};

// What part of the recorded pictures goes into the GIF, and how.
struct View {
    static constexpr std::uint32_t LargestPercent = 400;

    Area crop;
    std::optional<Extent> size;  // of the GIF, if it isn't that of the crop
    bool isSharp = false;        // no colors are mixed for another size, see Resizer
    bool showsPointer = true;
    ColorChoice colors;

    [[nodiscard]] std::uint32_t width() const noexcept { return size ? size->width : crop.width(); }
    [[nodiscard]] std::uint32_t height() const noexcept { return size ? size->height : crop.height(); }

    // How large it is compared to the crop, rounded.
    [[nodiscard]] std::uint32_t percent() const noexcept;
    // Whether a GIF can have this size, and the crop be shown in it.
    [[nodiscard]] bool isPossible(Extent wanted) const noexcept;
    // The closest that is possible.
    void resize(Extent wanted) noexcept;
    void scaleTo(std::uint32_t wantedPercent) noexcept;
    // Another part, as much larger or smaller than recorded as this one.
    void cropTo(const Area& part) noexcept;

    friend bool operator==(const View&, const View&) = default;
};

// Frames next to each other.
struct FrameRange {
    std::size_t first = 0;
    std::size_t count = 1;

    friend bool operator==(const FrameRange&, const FrameRange&) = default;
};

// A recording as the person has edited it so far. The pictures never change, so a copy is small
// and an edit can always be taken back. They are gone with the last clip that needs them.
struct Clip {
    std::shared_ptr<PictureStore> store;
    std::vector<ClipFrame> frames;
    View view;
    bool playsBackAndForth = false;
    std::uint32_t repeats = 0;  // how often it plays, and 0 is forever
    bool hides = false;  // something that nobody may find any more, see hide()

    // How long the GIF is.
    [[nodiscard]] Hundredths length() const;

    // Frames in the order they play, as places in `frames`.
    [[nodiscard]] std::vector<std::size_t> playOrder() const;

    // Takes the time of those frames out too. A clip keeps at least one frame, so this throws
    // std::invalid_argument for all of them.
    void remove(FrameRange range);
    // Leaves only those frames.
    void trimTo(FrameRange range);
    // Leaves out the second, fourth and so on. The frame before each shows for longer, so the
    // clip plays at the same speed.
    void removeEveryOther();
    void setDelay(FrameRange range, Hundredths delay);
    // Plays all of it faster or slower. A frame that would come too soon after the one before goes, and
    // the GIF is as long as it should be. Returns which frames have stayed, as they were counted before.
    std::vector<std::size_t> changeSpeed(std::uint32_t percent);

    // The painted part of those frames stays as it was in the frame before them. If the range
    // starts at the first frame, that one stays in the others.
    void freeze(FrameRange range, const Mask& mask);
    // The painted part of every frame becomes what it is in that one.
    void freezeAll(std::size_t stays, const Mask& mask);

    // Nobody can read any more what is there in these frames. All of them show the same blurred place
    // instead, made from what is around it in the frame `shown`. `chance` is for its pattern, see Blur.
    // A pointer that touches the place goes, because its way can say as much as what lies under it, and
    // frames that only differed there become one, or their times would. Returns which frames have
    // stayed, as they were counted before.
    std::vector<std::size_t> hide(std::span<const FrameRange> ranges, std::size_t shown, const Area& area, std::uint64_t chance);

    friend bool operator==(const Clip&, const Clip&) = default;

private:
    void checkRange(FrameRange range) const;
    void takeFrom(const StoredPicture& source, FrameRange range, const Mask& mask);
};

}  // namespace snip::recorder

#pragma once

#include "marks/Mark.h"
#include "marks/MarkPicture.h"
#include "recorder/Area.h"
#include "recorder/Color.h"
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

// Something that was put on the GIF. It lies over the recorded pictures and not in them, so it can be
// changed as long as they are there.
struct ClipMark {
    marks::Mark mark;
    std::shared_ptr<const marks::MarkPicture> picture;  // what it looks like, see marks::MarkPainter

    friend bool operator==(const ClipMark& a, const ClipMark& b) { return a.mark == b.mark; }
};

// Those that a frame shows. Null if none. Frames that show the same share it.
using MarkIds = std::shared_ptr<const std::vector<marks::MarkId>>;

[[nodiscard]] bool isIn(const MarkIds& ids, marks::MarkId id) noexcept;

struct ClipFrame {
    std::shared_ptr<const StoredPicture> picture;
    PointerPlace pointer;
    Hundredths delay{ShortestDelay};
    MarkIds marks;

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

    // How long a side of a GIF can be that shows this much of the recorded one.
    [[nodiscard]] static std::uint32_t longestFor(std::uint32_t side) noexcept;

    // How large it is compared to the crop, rounded.
    [[nodiscard]] std::uint32_t percent() const noexcept;
    // Whether a GIF can have this size, and the crop be shown in it.
    [[nodiscard]] bool isPossible(Extent wanted) const noexcept;
    // The closest that is possible.
    void resize(Extent wanted) noexcept;
    void scaleTo(std::uint32_t wantedPercent) noexcept;
    // This width or this height, and the other one in proportion. One of the two is 0.
    void fitTo(Extent wanted) noexcept;
    // Another part, as much larger or smaller than recorded as this one.
    void cropTo(const Area& part) noexcept;

    friend bool operator==(const View&, const View&) = default;
};

// Frames next to each other.
struct FrameRange {
    std::size_t first = 0;
    std::size_t count = 1;

    [[nodiscard]] std::size_t end() const noexcept { return first + count; }  // the one behind them

    friend bool operator==(const FrameRange&, const FrameRange&) = default;
};

// Behind those that are there, or as one with the last of them if nothing lies between.
void append(std::vector<FrameRange>& ranges, FrameRange next);

// What takes the place of something that is to be hidden: a color, or the colors around it, blurred.
// `chance` is for the pattern of those, see Blur.
struct Cover {
    std::uint64_t chance = 0;
    std::optional<Rgb> color;
};

// A recording as the person has edited it so far. The pictures never change, so a copy is small
// and an edit can always be taken back. They are gone with the last clip that needs them.
struct Clip {
    static constexpr std::uint32_t SlowestSpeed = 10;
    static constexpr std::uint32_t FastestSpeed = 1000;
    static constexpr std::uint32_t MostPerSecond = 100 / static_cast<std::uint32_t>(ShortestDelay.count());

    std::shared_ptr<PictureStore> store;
    std::vector<ClipFrame> frames;
    std::vector<ClipMark> marks;  // all that some frame shows, from the back to the front
    View view;
    bool playsBackAndForth = false;
    std::uint32_t repeats = 0;  // how often it plays, and 0 is forever
    std::uint32_t speed = 100;  // in percent. As it was recorded is 100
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
    // clip plays at the same speed. Returns which frames have stayed, as they were counted before.
    std::vector<std::size_t> removeEveryOther();
    // Leaves out frames that look like the one before, which shows for longer. What isn't in view doesn't
    // count, and neither do changes that the GIF ignores. Returns the same.
    std::vector<std::size_t> removeUnchanged();
    // Puts frames of this clip there, so that the first of them has that place.
    void insert(std::size_t place, std::span<const ClipFrame> added);
    // Those frames change places among each other, the last with the first and so on.
    void reverse(std::span<const FrameRange> ranges);
    void setDelay(FrameRange range, Hundredths delay);
    // Plays all of it at this speed. Where frames come too quickly for a GIF, some go, and it is as
    // long as it should be. Returns which frames have stayed, as they were counted before.
    std::vector<std::size_t> changeSpeed(std::uint32_t percent);
    // Leaves no more frames than this in a second, evenly spread, at the same speed. Returns the same.
    std::vector<std::size_t> limitRate(std::uint32_t perSecond);
    // How many frames there are in a second while something moves. Pauses don't count.
    [[nodiscard]] std::uint32_t rate() const;

    // The painted part of those frames stays as it was in the frame before them. If the range
    // starts at the first frame, that one stays in the others.
    void freeze(FrameRange range, const Mask& mask);
    // The painted part of those frames becomes what it is in that one.
    void freezeTo(std::size_t stays, FrameRange range, const Mask& mask);
    void freezeAll(std::size_t stays, const Mask& mask) { freezeTo(stays, {.first = 0, .count = frames.size()}, mask); }

    // Nobody can read any more what is there in these frames. All of them show the same cover instead. If
    // it is blurred, it is made from what is around the place in the frame `shown`.
    // A pointer that touches the place goes, because its way can say as much as what lies under it, and
    // frames that only differed there become one, or their times would. Returns which frames have
    // stayed, as they were counted before.
    std::vector<std::size_t> hide(std::span<const FrameRange> ranges, std::size_t shown, const Area& area, const Cover& cover);

    // ---- What lies over the pictures ----

    // In front of all others, on those frames.
    void addMark(ClipMark mark, std::span<const FrameRange> ranges);
    // The one with its id looks like this from now on. Nothing happens if there is none.
    void changeMark(ClipMark mark);
    void removeMark(marks::MarkId id);
    void bringToFront(marks::MarkId id);
    void sendToBack(marks::MarkId id);
    // On those frames, and on no others.
    void showMark(marks::MarkId id, std::span<const FrameRange> ranges);
    [[nodiscard]] std::vector<FrameRange> framesWith(marks::MarkId id) const;
    // The largest number that any of them has, or 0.
    [[nodiscard]] marks::MarkId lastMark() const noexcept;

    friend bool operator==(const Clip&, const Clip&) = default;

private:
    void checkRange(FrameRange range) const;
    [[nodiscard]] std::vector<bool> areIn(std::span<const FrameRange> ranges) const;  // for each frame
    std::vector<std::size_t> retime(std::uint32_t from, std::uint32_t to, std::uint32_t perSecond);
    [[nodiscard]] Image blurredIn(const ClipFrame& frame, const Area& place, std::uint64_t chance) const;
    void takeFrom(const StoredPicture& source, FrameRange range, const Mask& mask);
};

}  // namespace snip::recorder

#include "recorder/ScreenFollower.h"

#include <cstdint>
#include <exception>
#include <optional>
#include <stdexcept>
#include <utility>

namespace snip::recorder {

Rect partOfPicture(const Rect& area, const Rect& screen) {
    if (area.empty() || area.intersected(screen) != area) {
        throw std::invalid_argument("The recorded area isn't on the screen");
    }
    return area.moved(-screen.left, -screen.top);
}

ScreenFollower::ScreenFollower(Recorder& recorder, const Rect& part, const Rect& screen, ReadPart read,
                               std::function<bool()> isLocked)
    : recorder_(recorder),
      screen_(screen),
      part_(part),
      pointers_(part),
      read_(std::make_shared<const ReadPart>(std::move(read))),
      isLocked_(std::move(isLocked)) {}

void ScreenFollower::take(const capture::Frame& frame) noexcept {
    // In another place the area shows something else, and with another size nothing is where it
    // was. So nothing of such a picture is recorded.
    if (frame.picture->screen != screen_) {
        recorder_.endUnseen(RecordingEnd::ScreenChanged);
        return;
    }
    // The lock screen can be captured, and it can be there before Windows says that the PC is
    // locked. It is nobody's business in a GIF.
    if (std::exchange(wasLost_, false) && isLocked_()) {
        wasLost_ = true;
        recorder_.endUnseen(RecordingEnd::Locked);
        return;
    }
    try {
        const bool hasMoved = followArea();
        std::optional<Time> appeared;
        Recorder::News news{.tiles = changedTiles(frame, hasMoved), .read = {}};
        if (!news.tiles.empty()) {
            // The picture may have been there for long, but not in the recording.
            appeared = hasMoved ? Time::max() : frame.picture->appeared;
            news.read = [read = read_, part = part_, picture = frame.picture](Patch& tiles) { (*read)(*picture, part, tiles); };
        }
        recorder_.look(appeared, isLeftOut(frame.pointer) ? PointerPlace{} : pointers_.placeOf(frame.pointer), std::move(news));
    } catch (...) {  // no memory
        recorder_.fail(std::current_exception());
    }
}

void ScreenFollower::moveTo(const Rect& part) {
    const std::scoped_lock lock(mutex_);
    movedTo_ = part;
}

bool ScreenFollower::followArea() {
    const std::scoped_lock lock(mutex_);
    const std::optional<Rect> moved = std::exchange(movedTo_, std::nullopt);
    if (moved) {
        part_ = *moved;
        pointers_.moveTo(part_);
    }
    return moved.has_value();
}

void ScreenFollower::leaveOutPointerIn(const Rect& where) {
    const std::scoped_lock lock(mutex_);
    withoutPointer_ = where.moved(-screen_.left, -screen_.top);
}

bool ScreenFollower::isLeftOut(const capture::Pointer& pointer) {
    const Point tip = pointer.shape ? pointer.shape->hotspot : Point{};
    const std::scoped_lock lock(mutex_);
    return withoutPointer_.contains({pointer.corner.x + tip.x, pointer.corner.y + tip.y});
}

// In the recorded area.
TileSet ScreenFollower::changedTiles(const capture::Frame& frame, bool hasMoved) const {
    const TileGrid grid{.width = static_cast<std::uint32_t>(part_.width()), .height = static_cast<std::uint32_t>(part_.height())};
    if (hasMoved) {
        return TileSet::all(grid);
    }
    if (!frame.pictureChanged) {
        return {};
    }
    TileSet tiles(grid);
    for (const Rect& each : frame.changed) {
        const Rect inside = each.intersected(part_);
        if (!inside.empty()) {
            tiles.add(asArea(inside.moved(-part_.left, -part_.top)));
        }
    }
    return tiles;
}

void ScreenFollower::lost(capture::Loss loss) noexcept {
    wasLost_ = true;
    if (loss == capture::Loss::Graphics) {
        recorder_.fail(std::make_exception_ptr(std::runtime_error("The graphics chip was reset")));
    } else {
        recorder_.lose();
    }
}

}  // namespace snip::recorder

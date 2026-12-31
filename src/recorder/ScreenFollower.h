#pragma once

#include "capture/ScreenCapture.h"
#include "core/Rect.h"
#include "recorder/PointerTracker.h"
#include "recorder/Recorder.h"
#include "recorder/Tiles.h"

#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <span>

namespace snip::recorder {

// The part of a screen's picture that shows an area of the desktop that spans all screens. Throws
// std::invalid_argument if the area isn't on that screen.
[[nodiscard]] Rect partOfPicture(const Rect& area, const Rect& screen);

// Tells a recorder what the capture says about one part of a screen.
class ScreenFollower final : public capture::Follower {
public:
    // Brings tiles of a part of a picture into memory. The upper left one begins where the part does.
    using ReadPart = std::function<void(const capture::ScreenPicture& picture, const Rect& part, Patch& tiles)>;

    // `screen` is where the screen is on the desktop. If it gets another place or size, that ends
    // the recording. `isLocked` says whether the PC is locked. The recorder may still be reading
    // when this goes.
    ScreenFollower(Recorder& recorder, const Rect& part, const Rect& screen, ReadPart read,
                   std::function<bool()> isLocked);

    // Another part of the same size. What it shows is recorded with the next look, all of it. From any thread.
    void moveTo(const Rect& part);
    // While the pointer is there on the desktop it isn't recorded, because it is busy with the recorder
    // itself. From any thread.
    void leaveOutPointerIn(const Rect& where);

    void take(const capture::Frame& frame) noexcept override;
    void lost(capture::Loss loss) noexcept override;
    [[nodiscard]] Time nextLook(Time now) noexcept override { return recorder_.nextLook(now); }

private:
    [[nodiscard]] bool followArea();  // to where it was moved. False if it wasn't
    [[nodiscard]] TileSet changedTiles(const capture::Frame& frame, bool hasMoved) const;
    [[nodiscard]] bool isLeftOut(const capture::Pointer& pointer);

    Recorder& recorder_;
    Rect screen_;
    Rect part_;  // for the capture's thread, as the pointers are
    PointerTracker pointers_;
    std::mutex mutex_;
    std::optional<Rect> movedTo_;
    Rect withoutPointer_;  // in pixels of the screen's picture
    std::shared_ptr<const ReadPart> read_;
    std::function<bool()> isLocked_;
    bool wasLost_ = true;  // since the latest picture, or there was none yet
};

}  // namespace snip::recorder

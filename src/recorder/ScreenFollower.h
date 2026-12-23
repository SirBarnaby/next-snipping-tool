#pragma once

#include "capture/ScreenCapture.h"
#include "core/Image.h"
#include "core/Rect.h"
#include "recorder/PointerTracker.h"
#include "recorder/Recorder.h"

#include <functional>
#include <memory>

namespace snip::recorder {

// The part of a screen's picture that shows an area of the desktop that spans all screens. Throws
// std::invalid_argument if the area isn't on that screen.
[[nodiscard]] Rect partOfPicture(const Rect& area, const Rect& screen);

// Tells a recorder what the capture says about one part of a screen.
class ScreenFollower final : public capture::Follower {
public:
    // Brings a part of a picture into memory. It gets an image to use again.
    using ReadPart = std::function<Image(const capture::ScreenPicture& picture, const Rect& part, Image reuse)>;

    // `screen` is where the screen is on the desktop. If it gets another place or size, that ends
    // the recording. `isLocked` says whether the PC is locked. The recorder may still be reading
    // when this goes.
    ScreenFollower(Recorder& recorder, const Rect& part, const Rect& screen, ReadPart read,
                   std::function<bool()> isLocked);

    void take(const capture::Frame& frame) noexcept override;
    void lost(capture::Loss loss) noexcept override;
    [[nodiscard]] Time nextLook(Time now) noexcept override { return recorder_.nextLook(now); }

private:
    Recorder& recorder_;
    Rect screen_;
    Rect part_;
    PointerTracker pointers_;
    std::shared_ptr<const ReadPart> read_;
    std::function<bool()> isLocked_;
    bool wasLost_ = true;  // since the latest picture, or there was none yet
};

}  // namespace snip::recorder

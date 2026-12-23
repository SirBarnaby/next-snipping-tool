#pragma once

#include "capture/ScreenCapture.h"
#include "core/Image.h"
#include "core/Rect.h"
#include "recorder/PointerTracker.h"
#include "recorder/Recorder.h"

#include <functional>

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
    // the recording.
    ScreenFollower(Recorder& recorder, const Rect& part, const Rect& screen, ReadPart read);

    void take(const capture::Frame& frame) noexcept override;
    void lost(capture::Loss loss) noexcept override;
    [[nodiscard]] Time nextLook(Time now) noexcept override { return recorder_.nextLook(now); }

private:
    Recorder& recorder_;
    Rect screen_;
    Rect part_;
    PointerTracker pointers_;
    ReadPart read_;
};

}  // namespace snip::recorder

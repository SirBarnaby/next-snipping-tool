#pragma once

#include "capture/Pointer.h"
#include "capture/ScreenCapture.h"

#include <functional>
#include <memory>
#include <mutex>
#include <optional>

namespace snip::view {

// The frozen picture of one screen. Following starts with Win+Shift, before S, so that mostly
// there is a picture already when S comes. The snip is that newest one from before, or else the
// first one that comes after.
class SnipPicture : public capture::Follower {
public:
    using Ready = std::function<void()>;

    // `ready` is called once, from fix() or on the capture's thread, and must be quick. From then
    // on picture() stays the same.
    explicit SnipPicture(Ready ready) : ready_(std::move(ready)) {}

    // S was pressed.
    void fix();
    // Null until it is ready.
    [[nodiscard]] std::shared_ptr<const capture::ScreenPicture> picture() const;
    // As it was then. It isn't in the picture.
    [[nodiscard]] capture::Pointer pointer() const;

    void take(const capture::Frame& frame) noexcept override;
    void lost(capture::Loss loss) noexcept override;
    // Once it is ready, nothing more is of use to it.
    [[nodiscard]] Time nextLook(Time now) noexcept override;

private:
    [[nodiscard]] bool settle();  // with the lock held. True if it is ready just now

    Ready ready_;
    mutable std::mutex mutex_;
    std::shared_ptr<const capture::ScreenPicture> newest_;
    capture::Pointer pointer_;
    bool isWanted_ = false;
    bool isReady_ = false;
};

}  // namespace snip::view

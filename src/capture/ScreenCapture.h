#pragma once

#include "capture/Loss.h"
#include "capture/Pointer.h"
#include "capture/Screen.h"
#include "capture/ScreenPicture.h"
#include "core/ChangedAreas.h"
#include "graphics/Device.h"
#include "graphics/Turner.h"
#include "win/Clock.h"

#include <condition_variable>
#include <list>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <stop_token>
#include <thread>
#include <utility>
#include <vector>

namespace snip::capture {

class Duplication;

// What a follower gets. All of it is as people see the screen, also if that is turned. Keep the picture as long as you like; the rest is only lent.
struct Frame {
    std::shared_ptr<const ScreenPicture> picture;
    bool pictureChanged = false;    // if not, only the pointer did
    // Where, since your last frame, in pixels of the screen. If Windows doesn't say where, it is
    // the whole screen.
    std::span<const Rect> changed;
    const Pointer& pointer;
};

// Someone who wants pictures of a screen. All calls come on the capture's own thread and must
// be quick, because everyone else waits for them. So keep the picture and read it elsewhere.
class Follower {
public:
    virtual ~Follower() = default;

    // The first frame has a picture and names the whole screen as changed.
    virtual void take(const Frame& frame) noexcept = 0;
    // Told once until the next frame, and once more if the graphics chip is reset meanwhile. The
    // next frame names the whole screen as changed.
    virtual void lost(Loss loss) noexcept = 0;
    // When to look for the next frame. Changes until then are put together.
    [[nodiscard]] virtual Time nextLook(Time now) noexcept { return now; }
};

// Pictures of one screen, for a snip, a recording or both at once. Windows allows one
// duplication for each screen, so this owns it and shares what it gets. Without followers it
// does nothing at all.
class ScreenCapture {
    struct Entry;

public:
    // Ends the following when it goes. Waits for a call that is still running, so it must not
    // go inside one.
    class Following {
    public:
        Following(Following&& other) noexcept
            : from_(std::exchange(other.from_, nullptr)), entry_(other.entry_) {}
        Following& operator=(Following&&) = delete;
        ~Following() {
            if (from_) {
                from_->leave(entry_);
            }
        }

    private:
        friend class ScreenCapture;
        Following(ScreenCapture* from, const Entry* entry) noexcept : from_(from), entry_(entry) {}
        ScreenCapture* from_;
        const Entry* entry_;
    };

    // The device must be on the screen's own adapter.
    ScreenCapture(graphics::Device device, Screen screen);

    // Whoever comes while others follow gets the current picture at once.
    [[nodiscard]] Following follow(Follower& follower);

    // As it was when last looked at. It can change while the PC runs.
    [[nodiscard]] Screen screen() const;

private:
    struct Entry {
        Follower* follower;
        Time due;
        bool looked = false;  // whether Windows was asked since it came, so nothing old is new to it
        bool pictureChanged = true;
        bool pointerChanged = false;
        std::optional<Loss> lostTold;
        ChangedAreas changed;
    };

    void leave(const Entry* entry) noexcept;
    void run(const std::stop_token& stop);
    void capture(Duplication& duplication, const std::stop_token& stop);
    void lookAtScreenAgain();
    // Hands out what is new and waits until it is time to look at the screen again. False if
    // nobody follows any more.
    [[nodiscard]] bool waitForLook(const std::stop_token& stop);
    void handTo(Entry& entry);
    void keep(std::shared_ptr<const ScreenPicture> picture, std::span<const Rect> changed);
    void tellLost(Loss loss);
    [[nodiscard]] std::shared_ptr<ScreenPicture> freePicture();
    [[nodiscard]] Rect wholeScreen() const noexcept { return {0, 0, screen_.area.width(), screen_.area.height()}; }

    graphics::Device device_;
    Screen screen_;
    std::vector<std::shared_ptr<ScreenPicture>> pictures_;  // used again once nobody keeps them
    std::optional<graphics::Turner> turner_;                // only for a turned screen

    mutable std::mutex mutex_;  // for everything below, and for changing the screen
    std::condition_variable_any changed_;
    std::list<Entry> followers_;  // each stays where it is in memory
    bool followersChanged_ = false;
    std::shared_ptr<const ScreenPicture> latest_;
    Pointer pointer_;

    std::jthread thread_;  // last, so it ends before the rest goes
};

}  // namespace snip::capture

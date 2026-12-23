#pragma once

#include "capture/Pointer.h"
#include "capture/Screen.h"
#include "capture/ScreenPicture.h"
#include "core/ChangedAreas.h"
#include "graphics/Device.h"
#include "win/Clock.h"

#include <condition_variable>
#include <cstdint>
#include <list>
#include <memory>
#include <mutex>
#include <span>
#include <stop_token>
#include <thread>
#include <utility>
#include <vector>

namespace snip::capture {

// What a follower gets. Keep the picture as long as you like; the rest is only lent.
struct Frame {
    std::shared_ptr<const ScreenPicture> picture;
    bool pictureChanged = false;    // if not, only the pointer did
    std::span<const Rect> changed;  // where, since your last frame, in pixels of the screen
    const Pointer& pointer;
};

enum class Loss {
    Screen,    // locked, an admin prompt, another resolution. Capture goes on by itself afterwards
    Graphics,  // the graphics chip was reset. Everything on it is gone and must be made again
};

// Someone who wants pictures of a screen. All calls come on the capture's own thread and must
// be quick, because everyone else waits for them.
class Follower {
public:
    virtual ~Follower() = default;

    // The first frame has a picture and names the whole screen as changed.
    virtual void take(const Frame& frame) noexcept = 0;
    // Told once, until the next frame. That one names the whole screen as changed.
    virtual void lost(Loss loss) noexcept = 0;
    // When to look for the next frame. Changes until then are put together.
    [[nodiscard]] virtual Time nextLook(Time now) noexcept { return now; }
};

// Pictures of one screen, for a snip, a recording or both at once. Windows allows one
// duplication for each screen, so this owns it and shares what it gets. Without followers it
// does nothing at all.
class ScreenCapture {
public:
    // Ends the following when it goes. Waits for a call that is still running, so it must not
    // go inside one.
    class Following {
    public:
        Following(Following&& other) noexcept : from_(std::exchange(other.from_, nullptr)), id_(other.id_) {}
        Following& operator=(Following&&) = delete;
        ~Following() {
            if (from_) {
                from_->leave(id_);
            }
        }

    private:
        friend class ScreenCapture;
        Following(ScreenCapture* from, std::uint64_t id) noexcept : from_(from), id_(id) {}
        ScreenCapture* from_;
        std::uint64_t id_;
    };

    // The device must be on the screen's own adapter.
    ScreenCapture(graphics::Device device, Screen screen);

    // Whoever comes while others follow gets the current picture at once.
    [[nodiscard]] Following follow(Follower& follower);

    [[nodiscard]] const Screen& screen() const noexcept { return screen_; }

private:
    struct Entry {
        std::uint64_t id;
        Follower* follower;
        Time due;
        bool pictureChanged;
        bool pointerChanged;
        bool lostTold;
        ChangedAreas changed;
    };

    void leave(std::uint64_t id) noexcept;
    void run(const std::stop_token& stop);
    void capture(const std::stop_token& stop, Time& retry);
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

    std::mutex mutex_;  // for everything below
    std::condition_variable_any changed_;
    std::list<Entry> followers_;
    std::uint64_t latestId_ = 0;
    bool followersChanged_ = false;
    std::shared_ptr<const ScreenPicture> latest_;
    Pointer pointer_;

    std::jthread thread_;  // last, so it ends before the rest goes
};

}  // namespace snip::capture

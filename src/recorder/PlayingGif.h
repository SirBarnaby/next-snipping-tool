#pragma once

#include "core/Image.h"
#include "recorder/Hundredths.h"
#include "win/Clock.h"
#include "win/Handle.h"

#include <array>
#include <atomic>
#include <filesystem>
#include <functional>
#include <memory>
#include <thread>

namespace snip::recorder {

// Plays a finished GIF over and over, as a pin does. Each frame is read when it is needed, on a
// thread of its own.
class PlayingGif {
public:
    // Gets each picture when its time has come, on the thread that plays. It must not throw, and
    // must not destroy the player. Whoever keeps more than two pictures misses some.
    using Show = std::function<void(std::shared_ptr<const Image> picture)>;

    // Shows nothing if the file can't be played. The file can be moved or deleted meanwhile. One
    // that is paused from the start still shows its first picture, and no other.
    PlayingGif(std::filesystem::path file, Show show, bool isPaused = false);
    ~PlayingGif();  // nothing comes any more after this
    PlayingGif(const PlayingGif&) = delete;
    PlayingGif& operator=(const PlayingGif&) = delete;

    // While nobody can see it. It goes on where it was.
    void pause() noexcept { setPaused(true); }
    void goOn() noexcept { setPaused(false); }
    // One round. Known once the first picture is there.
    [[nodiscard]] Hundredths length() const noexcept { return Hundredths(length_.load()); }

private:
    void setPaused(bool paused) noexcept;
    void play() noexcept;
    [[nodiscard]] bool waitUntil(Time& due) const;
    [[nodiscard]] std::shared_ptr<Image> spare();

    std::filesystem::path file_;
    Show show_;
    std::array<std::shared_ptr<Image>, 3> pictures_;
    std::atomic<bool> isPaused_;
    std::atomic<bool> isOver_ = false;
    std::atomic<int> length_ = 0;
    Handle changed_;  // one of these two
    Handle timer_;
    std::thread thread_;  // last, because it uses all the others
};

}  // namespace snip::recorder

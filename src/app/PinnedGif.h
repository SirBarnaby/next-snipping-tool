#pragma once

#include "recorder/PlayingGif.h"
#include "ui/PinWindow.h"
#include "win/SeenWatch.h"

#include <filesystem>
#include <functional>
#include <memory>

namespace snip::app {

// Plays a GIF in its pin, over and over. It rests while nobody can see it.
class PinnedGif {
public:
    using Later = std::function<void(std::function<void()>)>;

    // `later` does something on the thread of the window, and may be called from any. The window has
    // to outlive this.
    PinnedGif(ui::PinWindow& window, Later later, bool isPaused);
    ~PinnedGif();
    PinnedGif(const PinnedGif&) = delete;
    PinnedGif& operator=(const PinnedGif&) = delete;

    // From its start. Also for another version of it. Its first picture shows in any case, since it
    // can be another one than before.
    void play(const std::filesystem::path& file);
    [[nodiscard]] bool isPaused() const noexcept { return isPaused_; }
    void setPaused(bool paused);  // by the person
    void setResting(bool resting);

private:
    struct Waiting;

    void show();
    [[nodiscard]] bool mayMove() const { return !isPaused_ && !isResting_ && seen_.isSeen(); }
    void update();

    ui::PinWindow& window_;
    Later later_;
    SeenWatch seen_;
    bool isPaused_;
    bool isResting_ = false;
    std::shared_ptr<Waiting> waiting_;
    std::unique_ptr<recorder::PlayingGif> gif_;  // the first to go, since it reports to the others
};

}  // namespace snip::app

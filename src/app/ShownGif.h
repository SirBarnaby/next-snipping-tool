#pragma once

#include "recorder/PlayingGif.h"
#include "win/SeenWatch.h"

#include <filesystem>
#include <functional>
#include <memory>

namespace snip::app {

// Plays a GIF in a pin or on the card, over and over. It rests while nobody can see it.
class ShownGif {
public:
    using Show = std::function<void(std::shared_ptr<const Image> picture)>;
    using Later = std::function<void(std::function<void()>)>;

    // `show` gets each picture on the thread of the window. `later` does something on that thread
    // and may be called from any. The window has to outlive this.
    ShownGif(HWND window, Show show, Later later, bool isPaused);
    ~ShownGif();
    ShownGif(const ShownGif&) = delete;
    ShownGif& operator=(const ShownGif&) = delete;

    // From its start. Also for another version of it. Its first picture shows in any case, since it
    // can be another one than before.
    void play(const std::filesystem::path& file);
    [[nodiscard]] bool isPaused() const noexcept { return isPaused_; }
    void setPaused(bool paused);  // by the person
    void setResting(bool resting);
    // How long one round takes. Known as soon as a picture has come.
    [[nodiscard]] recorder::Hundredths length() const { return gif_ ? gif_->length() : recorder::Hundredths{0}; }

private:
    struct Waiting;

    void take();
    [[nodiscard]] bool mayMove() const { return !isPaused_ && !isResting_ && seen_.isSeen(); }
    void update();

    Show show_;
    Later later_;
    SeenWatch seen_;
    bool isPaused_;
    bool isResting_ = false;
    std::shared_ptr<Waiting> waiting_;
    std::unique_ptr<recorder::PlayingGif> gif_;  // the first to go, since it reports to the others
};

}  // namespace snip::app

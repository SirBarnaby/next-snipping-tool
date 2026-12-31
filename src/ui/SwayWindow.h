#pragma once

#include "core/CardSway.h"
#include "core/Image.h"
#include "core/Rect.h"
#include "graphics/Composition.h"
#include "win/Handle.h"
#include "win/Redraws.h"

#include <windows.h>

#include <functional>
#include <limits>
#include <optional>

namespace snip::ui {

// Turns the card while it is pressed. This lies right over it with the same picture, and Windows moves that by
// itself. The card is out of sight meanwhile, but still has the pointer: clicks go through this to it.
//
// Without a graphics chip nothing turns, and the card works all the same.
class SwayWindow {
public:
    // Whether the card itself is to be seen now. It always comes at a moment when both look the same.
    using ShowCard = std::function<void(bool isSeen)>;

    // Belongs to the thread that makes it, which must handle its window messages. `unseen` for tests: it never
    // reaches the screen.
    SwayWindow(ShowCard showCard, bool unseen);
    ~SwayWindow();
    SwayWindow(const SwayWindow&) = delete;
    SwayWindow& operator=(const SwayWindow&) = delete;

    // The card may be pressed soon. What that needs takes a moment to make, on another thread.
    void getReady();

    struct Card {
        Image picture;
        Rect place;  // on the desktop
        unsigned dpi = 96;
        int edge = std::numeric_limits<int>::max();  // of its screen at the right. Beyond that nothing of it shows
        HWND window = nullptr;                       // its own, which the picture lies right above
    };
    void press(const Card& card, Point at);  // `at` is from its corner
    void letGo();
    // It was clicked, and what it was for is there. The card goes for good, which showCard hears as soon as this
    // lies over it.
    void leave(const Card& card);
    // At once, whatever it was doing. The card is to be seen again.
    void end();

    // For as long as it lies over the card
    void setPicture(const Image& picture);
    void moveTo(const Rect& place);

    [[nodiscard]] bool isShown() const noexcept { return shown_.has_value(); }
    [[nodiscard]] bool isLeaving() const noexcept { return shown_ && isLeaving_; }
    [[nodiscard]] HWND window() const noexcept { return shown_ ? shown_->window.get() : nullptr; }

private:
    struct Shown {
        Shown(const graphics::Device& device, const Card& card, bool unseen);
        [[nodiscard]] Rect area() const;  // of the window

        Rect place;  // of the card
        int edge;
        int room;  // around it, for what comes nearer than it lies
        double distance;
        Owned<HWND, DestroyWindow> window;
        graphics::Composition all;
        graphics::Composition::Group turned;
        graphics::Composition::Layer picture;
    };

    enum class Stage {
        Over,   // it has just come up, so the card under it is still to be seen
        Alone,  // it is the only one to be seen
        Under,  // the card is to be seen again, and this goes as soon as that is on the screen
    };

    template <typename Work>
    bool tryTo(Work work);  // false if there is no graphics chip for it
    bool comeUp(const Card& card);
    void draw(const Image& picture);
    void enter(Stage stage) noexcept;
    void goOff();  // it leaves, and nothing but this is to be seen any more
    void go(const CardMotion& motion);
    void redrawn();
    void goAway();

    ShowCard showCard_;
    bool isUnseen_;
    std::optional<graphics::DeviceAhead> device_;  // while it may be pressed soon
    std::optional<Shown> shown_;
    CardSway sway_;
    Stage stage_ = Stage::Over;
    int redraws_ = 0;  // since this stage began
    bool isHeld_ = false;
    bool isLeaving_ = false;
    Redraws eachRedraw_;
};

}  // namespace snip::ui

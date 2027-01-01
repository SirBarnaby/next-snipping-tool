#pragma once

#include "core/Image.h"
#include "core/PinShape.h"
#include "core/Rect.h"
#include "ui/PinFace.h"
#include "ui/PinShadow.h"
#include "win/Handle.h"
#include "win/WindowsLook.h"

#include <windows.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace snip::ui {

// A snip or GIF that stays on the screen above everything else, to look at while working. It is part of
// what is seen, so it is in later snips and recordings, unlike the rest of our windows.
class PinWindow {
public:
    // All are called on the thread of the window, and none may destroy it before it has returned.
    struct Events {
        std::function<void()> closed;
        std::function<void(POINT at)> menuWanted;  // where on the desktop
        std::function<bool(std::uint8_t key, bool isShift)> keyWithCtrl;  // false if that means nothing to it
        std::function<void()> clicked;  // without moving it, or the space bar
        std::function<void()> used = [] {};  // somebody has just begun to do any of that, or to move or zoom it
    };
    struct Options {
        std::wstring name;  // for Narrator
        bool onEveryDesktop = true;
        bool plays = false;  // its picture changes many times a second
        PinFrame frame = {};
        bool unseen = false;  // for tests: never reaches the screen
    };

    // What there is to see of it, for whoever goes on showing it.
    struct Seen {
        Rect place;  // on the desktop, without the line around it
        std::shared_ptr<const Image> picture;  // both with their alpha multiplied in
        Image shadow;                          // empty without one
        int edge = 0;                          // the line, on each side
        look::Color color;                     // of that
        int aroundIt = 0;                      // the shadow, from the line on
        double opacity = 1;
        bool isSolid = true;  // nothing shows through it
    };

    // The painter has to outlive it.
    PinWindow(PinPainter& painter, Events events, std::shared_ptr<const Image> picture, const Rect& snipped,
              const WindowsLook& look, const Options& options);
    ~PinWindow();
    PinWindow(const PinWindow&) = delete;
    PinWindow& operator=(const PinWindow&) = delete;

    // The snip was drawn on or cropped, or a GIF goes on.
    void setPicture(std::shared_ptr<const Image> picture);
    void setLook(const WindowsLook& look);
    void setOnEveryDesktop(bool onEveryDesktop);
    void setFrame(const PinFrame& frame);
    // For someone who pins it again and may have lost sight of it. It stays where it was put.
    void bringForward();
    void toRealSize();
    // It is closed, and only stays until something else has taken its place on the screen. None of its events come
    // any more.
    void stopHearing() noexcept;
    [[nodiscard]] Seen seen() const;

    [[nodiscard]] HWND window() const noexcept { return window_; }
    [[nodiscard]] const PinShape& shape() const noexcept { return shape_; }
    [[nodiscard]] bool canHaveBorder() const noexcept { return isWhole_; }
    // Null without one.
    [[nodiscard]] HWND shadow() const noexcept { return shadow_ ? shadow_->window() : nullptr; }
    [[nodiscard]] const std::shared_ptr<const Image>& picture() const noexcept { return picture_; }

private:
    [[nodiscard]] LRESULT handle(UINT message, WPARAM wide, LPARAM data);
    [[nodiscard]] bool press(WPARAM key);
    void scroll(int delta, bool fades, Point at);
    [[nodiscard]] int edge() const;  // how wide the line around it is, on each side
    [[nodiscard]] look::Color borderColor() const noexcept;
    void draw();
    void drawShadow();
    void placeWindow() const;

    PinPainter& painter_;
    std::shared_ptr<graphics::DeviceAhead> chip_;  // while it has the keys, since it is closed with those or a click
    Events events_;
    std::shared_ptr<const Image> picture_;
    bool isWhole_ = true;  // nothing of it is see-through, so it gets a line around it
    bool plays_;
    bool isUnseen_;
    PinFrame frame_;
    Rect snipped_;
    PinShape shape_;
    std::vector<Rect> screens_;  // as they were last
    WindowsLook look_;
    bool isDrawn_ = false;               // as shape_ says
    Owned<HWND, DestroyWindow> owner_;  // takes the pin with it
    HWND window_ = nullptr;
    std::unique_ptr<PinFace> face_;
    std::unique_ptr<PinShadow> shadow_;
    std::optional<Point> held_;  // where on the desktop the button went down
    std::optional<Point> dragged_;  // from its corner to the pointer, once it has moved
    int scrolled_ = 0;              // what is left of a step
};

}  // namespace snip::ui

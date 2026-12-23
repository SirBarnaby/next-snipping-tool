#pragma once

#include "core/Image.h"
#include "core/PinShape.h"
#include "core/Rect.h"
#include "ui/Canvas.h"
#include "win/Handle.h"
#include "win/WindowsLook.h"

#include <windows.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace snip::ui {

// What all pins are drawn with. Windows takes about 25 ms to make it, so they share one.
class PinPainter {
public:
    [[nodiscard]] ID2D1DCRenderTarget& target();
    [[nodiscard]] Fonts& fonts() noexcept { return fonts_; }
    // The graphics chip was reset, and everything on it is gone.
    void makeAgain() noexcept;
    // Changes with that. Pictures from before can't be used any more.
    [[nodiscard]] unsigned round() const noexcept { return round_; }

private:
    ComPtr<ID2D1DCRenderTarget> target_;
    Fonts fonts_;
    unsigned round_ = 1;
};

// A snip that stays on the screen above everything else, to look at while working. It is part of
// what is seen, so it is in later snips and recordings, unlike the rest of our windows.
class PinWindow {
public:
    // All are called on the thread of the window, and none may destroy it before it has returned.
    struct Events {
        std::function<void()> closed;
        std::function<void(POINT at)> menuWanted;  // where on the desktop
        std::function<void()> copyWanted;
    };
    struct Options {
        std::wstring name;  // for Narrator
        bool onEveryDesktop = true;
        bool unseen = false;  // for tests: never reaches the screen
    };

    // The painter has to outlive it.
    PinWindow(PinPainter& painter, Events events, std::shared_ptr<const Image> picture, const Rect& snipped,
              const WindowsLook& look, const Options& options);
    ~PinWindow();
    PinWindow(const PinWindow&) = delete;
    PinWindow& operator=(const PinWindow&) = delete;

    // The snip was drawn on or cropped.
    void setPicture(std::shared_ptr<const Image> picture);
    void setLook(const WindowsLook& look);
    void setOnEveryDesktop(bool onEveryDesktop);
    // For someone who pins it again and may have lost sight of it. It stays where it was put.
    void bringForward();
    void toRealSize();

    [[nodiscard]] HWND window() const noexcept { return window_; }
    [[nodiscard]] const PinShape& shape() const noexcept { return shape_; }
    [[nodiscard]] const std::shared_ptr<const Image>& picture() const noexcept { return picture_; }

private:
    [[nodiscard]] LRESULT handle(UINT message, WPARAM wide, LPARAM data);
    [[nodiscard]] bool press(WPARAM key);
    void scroll(int delta, bool fades, Point at);
    [[nodiscard]] int edge() const;  // how wide the line around it is, on each side
    void draw();
    void bringPicture();
    [[nodiscard]] BLENDFUNCTION blend() const;
    void placeWindow() const;
    void applyOpacity() const;

    Events events_;
    std::shared_ptr<const Image> picture_;
    bool isWhole_ = true;  // nothing of it is see-through, so it gets a line around it
    Rect snipped_;
    PinShape shape_;
    WindowsLook look_;
    PinPainter& painter_;
    // The whole picture. It stays on the graphics chip, so that zooming only has to draw it.
    ComPtr<ID2D1Bitmap> bitmap_;
    unsigned bitmapRound_ = 0;
    bool isDrawn_ = false;        // as shape_ says
    Owned<HWND, DestroyWindow> owner_;  // takes the pin with it
    HWND window_ = nullptr;
    std::optional<Point> dragged_;  // from its corner to the pointer, while it is held
    int scrolled_ = 0;              // what is left of a step
};

// What a pin looks like: the picture at this size with the line around it, or nothing around a
// freeform one.
void paintPin(const Canvas& canvas, ID2D1RenderTarget& target, ID2D1Bitmap* picture, Size size, int edge, look::Color accent);

}  // namespace snip::ui

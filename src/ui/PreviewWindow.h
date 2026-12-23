#pragma once

#include "core/Card.h"
#include "core/Image.h"
#include "core/PreviewStay.h"
#include "core/Rect.h"
#include "ui/Canvas.h"
#include "ui/Paint.h"
#include "ui/PreviewLayout.h"
#include "win/WindowsLook.h"

#include <windows.h>

#include <functional>
#include <memory>
#include <optional>

namespace snip::ui {

// The preview at the lower right. There is one, which is made once and then only shown and
// hidden. It never takes the keyboard, a place in the taskbar or one in Alt+Tab, and it is
// missing from every snip and recording.
//
// Not there yet: names for Narrator.
class PreviewWindow {
public:
    // All are called on the thread of the window.
    struct Events {
        std::function<void(Card::Button button)> pressed;
        std::function<void()> clicked;             // to draw on the snip
        std::function<void()> draggedOut;          // the button is still held down
        std::function<void(POINT at)> menuWanted;  // where on the desktop
        std::function<void()> closed;              // its time was up, or the person closed it
    };
    struct Options {
        // As long as Windows' own notifications if those stay longer.
        PreviewStay::Time leastStay = std::chrono::seconds(10);
        bool unseen = false;  // for tests: works like any other window but never reaches the screen
    };

    PreviewWindow(Events events, const Options& options);
    ~PreviewWindow();
    PreviewWindow(const PreviewWindow&) = delete;
    PreviewWindow& operator=(const PreviewWindow&) = delete;

    // `snipped` is where on the desktop the snip was, since it shows on that screen. Without a
    // picture the one before stays, so that only the words change.
    void show(Card card, std::shared_ptr<const Image> picture, const Rect& snipped);
    // Without telling anyone.
    void hide();

    void setSnipping(bool snipping);
    void setAway(bool away);
    void setLook(const WindowsLook& look, bool sizeOfWindowsOwn);

    [[nodiscard]] HWND window() const noexcept { return window_; }
    [[nodiscard]] const PreviewLayout& layout() const noexcept { return layout_; }
    [[nodiscard]] bool isVisible() const noexcept { return stay_.isVisible(); }

private:
    static LRESULT CALLBACK onMessage(HWND window, UINT message, WPARAM wide, LPARAM data) noexcept;
    [[nodiscard]] LRESULT handle(UINT message, WPARAM wide, LPARAM data);

    void layOut();
    void refresh();  // shows, hides and sets the timer as stay_ says
    void paint();
    void moveTo(int offset) const;
    void close();

    void pointerMoved(Point at);
    void pointerPressed(Point at);
    void pointerReleased(Point at);
    [[nodiscard]] std::optional<std::size_t> buttonAt(Point at) const;

    Events events_;
    Options options_;
    HWND window_ = nullptr;
    ComPtr<ID2D1DCRenderTarget> target_;
    ComPtr<ID2D1Bitmap> bitmap_;  // the picture, as large as it shows
    Fonts fonts_;

    Card card_;
    std::shared_ptr<const Image> picture_;
    Rect snipped_;
    WindowsLook look_;
    bool sizeOfWindowsOwn_ = false;
    PreviewLayout layout_;
    Rect place_;

    PreviewStay stay_;
    Pointed pointed_;
    bool isOnClose_ = false;
    std::optional<PreviewPress> press_;
    std::optional<std::size_t> pressedButton_;
    PreviewStay::Time buttonsChanged_{};  // a second click must not hit what has taken their place
};

}  // namespace snip::ui

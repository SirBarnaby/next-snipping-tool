#pragma once

#include "core/Card.h"
#include "core/Image.h"
#include "core/PreviewStay.h"
#include "core/Rect.h"
#include "theme/Motion.h"
#include "ui/Canvas.h"
#include "ui/Paint.h"
#include "ui/PreviewLayout.h"
#include "ui/SwayWindow.h"
#include "ui/Tips.h"
#include "ui/WindowAutomation.h"
#include "win/PointerOn.h"
#include "win/Redraws.h"
#include "win/WindowsLook.h"

#include <windows.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace snip::ui {

// The preview at the lower right. There is one, which is made once and then only shown and
// hidden. It never takes the keyboard, a place in the taskbar or one in Alt+Tab, and it is
// missing from every snip and recording.
//
// A GIF plays on it.
class PreviewWindow {
public:
    // All are called on the thread of the window.
    struct Events {
        std::function<void(Card::Button button)> pressed;
        std::function<void()> clicked;             // to draw on the snip
        std::function<void()> draggedOut;          // the button is still held down
        std::function<void(POINT at)> menuWanted;  // where on the desktop
        std::function<void()> closed;              // its time was up, or the person closed it
        std::function<void()> playWanted;          // the button on a GIF that stands still
    };
    struct Options {
        // As long as Windows' own notifications if those stay longer.
        PreviewStay::Time leastStay = std::chrono::seconds(10);
        bool unseen = false;  // for tests: works like any other window but never reaches the screen
        std::function<PointerPlace()> pointer = {};  // for tests, which can't move it
    };

    PreviewWindow(Events events, const Options& options);
    ~PreviewWindow();
    PreviewWindow(const PreviewWindow&) = delete;
    PreviewWindow& operator=(const PreviewWindow&) = delete;

    // `snipped` is where on the desktop the snip was, since it shows on that screen. Without a
    // picture the one before stays, so that only the words change. The same card again changes
    // nothing.
    void show(Card card, std::shared_ptr<const Image> picture, const Rect& snipped);
    // The picture is a GIF, and `name` is what Narrator calls it. One that stands still gets a button
    // to play it. show() with another picture ends this.
    void setGif(std::wstring name, bool standsStill);
    // It goes on. That is no news, so it changes nothing about how long the card stays.
    void setPicture(std::shared_ptr<const Image> picture);
    // Without telling anyone. It slides away as Windows' own notifications do, unless Windows is set to move nothing.
    void hide();

    void setSnipping(bool snipping);
    void setAway(bool away);
    // Steps aside for another window about the same thing, and then comes back for its usual time.
    void setAside(bool aside);
    void setLook(const WindowsLook& look, bool likeWindows);
    // Something that belongs to it is open, such as a menu. It waits as if the pointer was on it.
    void hold(bool on);
    // Another window of ours that has to stay in reach, or an empty place if there is none.
    void keepClearOf(const Rect& other);

    [[nodiscard]] HWND window() const noexcept { return window_; }
    [[nodiscard]] const PreviewLayout& layout() const noexcept { return isOpen_ || strips_ ? open_ : atRest_; }
    // On the desktop, once it can be pressed. Empty if there is none.
    [[nodiscard]] Rect placeOf(Card::Button button) const;
    [[nodiscard]] bool isVisible() const noexcept { return stay_.isVisible(); }
    [[nodiscard]] const std::shared_ptr<const Image>& picture() const noexcept { return picture_; }
    [[nodiscard]] const SwayWindow& sway() const noexcept { return sway_; }

private:
    [[nodiscard]] LRESULT handle(UINT message, WPARAM wide, LPARAM data);

    [[nodiscard]] bool hasToBeOpen() const noexcept;  // or only the picture with its label
    void openOrClose();                               // as that says, not at once but with a fade
    [[nodiscard]] double openness() const;            // from 0 to 1
    void layOut();
    // The pointer is on it, or not any more. Returns the same place in the window as it is now.
    Point setPointedAt(bool on, Point at = {});
    void tellNarrator();
    void setTips();
    void refresh();   // shows, hides and sets the timer as stay_ says
    void comeIn();    // once Windows has its picture for certain
    [[nodiscard]] bool isComingUp() const noexcept { return redrawsToWait_ > 0; }  // and nothing of it is to be seen yet
    void setTimer();  // no more than that
    void drawAgain(const RECT* place = nullptr);  // soon, and only that part of it if given
    void paint();
    [[nodiscard]] bool draw(HDC device);
    void drawAtRest(float opacity);          // over all the rest
    [[nodiscard]] SwayWindow::Card drawn();  // as it looks now, and where
    void see(bool isSeen);                   // or it is out of sight, but still there to be pressed

    void redrawn();  // one step of everything that moves
    void go(const motion::Path& offset);
    void slide();
    void halt();       // where it is
    void letReturn();  // from there, to its place
    void stopSliding();
    [[nodiscard]] bool isLeaving() const noexcept { return way_ && !stay_.isOpen(); }
    void moveTo(int offset);  // to the right of its place
    void cut(int offset);
    void fadeStrips();
    void endFade();  // wherever it was
    void close();
    void goAtOnce();
    void forgetPicture();
    [[nodiscard]] int offset() const;  // to the right of its place, where it is now
    [[nodiscard]] Point onDesktop(Point at) const;

    void pointerMoved(Point at);
    void pointerPressed(Point at);
    void pointerReleased(Point at);
    void waitUntilLeft();  // to hear of it when the pointer goes
    void pointerGone();    // as Windows says, which isn't always so
    [[nodiscard]] PointerPlace pointer() const;
    [[nodiscard]] bool isInFrontAt(POINT at) const;
    void noteWhereThePointerIs();
    [[nodiscard]] bool wasAlreadyThere(Point at) const;

    Events events_;
    Options options_;
    std::unique_ptr<WindowAutomation> automation_;
    HWND window_ = nullptr;
    std::optional<Tips> tips_;  // for buttons without words. None in a test, where they would reach the screen
    ComPtr<ID2D1DCRenderTarget> target_;
    ComPtr<ID2D1Bitmap> bitmap_;  // the whole picture, as Direct2D draws it
    bool isWhole_ = true;         // of that. Or parts of it can be seen through, as around a freeform snip
    Fonts fonts_;

    Card card_;
    std::shared_ptr<const Image> picture_;
    Rect snipped_;
    WindowsLook look_;
    bool likeWindows_ = false;
    PreviewLayout open_;  // with everything that can be pressed, which Narrator always hears of
    PreviewLayout atRest_;
    ComPtr<ID2D1Bitmap> faceAtRest_;  // as that looks, while the strips come or go
    bool isOpen_ = false;
    std::optional<motion::Moving> strips_;  // while they come or go
    bool isPointedAt_ = false;
    bool isHeld_ = false;
    std::wstring gifName_;  // empty for a snip
    bool standsStill_ = false;  // a GIF that can be played
    unsigned dpi_ = 96;
    std::vector<std::function<void()>> presses_;  // what Narrator can press, by its number. Empty for the rest
    Rect place_;
    int edge_ = 0;  // of its screen at the right, or of the taskbar there
    Rect shown_;  // the part of it that isn't cut off
    bool isStale_ = false;  // not all of it looks as it should, maybe only what is cut off
    Rect keepClearOf_;

    PreviewStay stay_;
    std::optional<motion::Moving> way_;  // in, out or back to its place, in pixels to the right of that
    Redraws eachRedraw_;  // while anything moves
    int redrawsToWait_ = 0;  // until what was drawn as it came up is on the screen, and not what it showed before
    SwayWindow sway_;
    Pointed pointed_;
    std::optional<PreviewPress> press_;
    int pressedAt_ = 0;  // how far to the right of its place it was then
    std::optional<std::size_t> pressedButton_;
    // When something else to press last came up here, and where on the desktop the pointer was then. The second
    // of two clicks must not hit that, but whoever goes to a button means it, however quickly.
    PreviewStay::Time cameUp_{};
    Point pointerThen_;
    bool isMeant_ = true;  // the press that is under way
};

}  // namespace snip::ui

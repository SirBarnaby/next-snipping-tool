#pragma once

#include "core/Rect.h"
#include "recorder/BarControl.h"
#include "recorder/BarLayout.h"
#include "ui/Canvas.h"
#include "ui/WindowAutomation.h"
#include "ui/Paint.h"
#include "ui/Tips.h"
#include "win/Clock.h"
#include "win/Com.h"
#include "win/WindowsLook.h"

#include <windows.h>

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace snip::recorder {

// The bar at a recording and the line around its area. They are missing from every picture, never
// take the keyboard, and exist only while something is recorded. The line and everything in the bar
// that isn't a button are handles, and the area goes where they are dragged. Only a bar that has no
// room beside the area and lies in it goes by itself. For a thread with a message loop.
class RecorderBar {
public:
    struct Place {
        Rect area;
        Rect screen;    // that the area is on
        Rect workArea;  // the same without the taskbar
        unsigned dpi = 96;
    };
    struct Facts {
        Hundredths length{0};
        std::uint64_t bytes = 0;  // of the GIF so far
        int frames = 0;           // in it
        int framesPerSecond = 0;  // of late
        bool paused = false;
    };
    struct Options {
        std::wstring stopShortcut = {};  // for the tooltip. Empty if there is none
        int updatesPerSecond = 1;        // of the numbers
    };
    // The bar may be destroyed in there. They must not throw. `pressed` is when the button went
    // down, because that is the moment the person means.
    struct Actions {
        std::function<void(BarButton button, Time pressed)> press;
        // Records that area from now on, as near to it as it gets, and says where that is. It has the
        // same size. The pointer is what drags it there.
        std::function<Place(const Rect& wanted, Point pointer)> moveArea;
        // Where the bar is on the desktop, again whenever that changes. Empty while it can't be seen,
        // but not when it is destroyed, since whoever does that knows.
        std::function<void(const Rect& place)> moved = {};
        // Where the pointer is busy with these, and so doesn't belong into the recording: on the bar,
        // and anywhere on its screen while it is on the line or drags something.
        std::function<void(const Rect& where)> usesPointer = {};
    };

    // Shows nothing until show(). `facts` is asked whenever something may have changed.
    RecorderBar(const Place& place, Options options, ui::Fonts& fonts, std::function<Facts()> facts, Actions actions);
    ~RecorderBar();
    RecorderBar(const RecorderBar&) = delete;
    RecorderBar& operator=(const RecorderBar&) = delete;

    void show();
    // After a pause or resume that didn't come from the bar, such as one from the tray menu.
    void update();
    // When Windows' settings have changed. The bar notices that by itself.
    void changeLook(const WindowsLook& look);

    [[nodiscard]] HWND window() const noexcept { return bar_; }
    [[nodiscard]] const BarLayout& layout() const noexcept { return layout_; }

private:
    struct LineWindow;
    struct Drag {
        bool movesArea;  // and not only the bar
        Point start;     // where the pointer took hold, on the desktop
        Rect area;       // where the area was then
        Point corner;    // and the bar, see rowCorner()
        Point pointer;   // where it is now
        bool isMoving = false;  // and it isn't only a click any more
    };

    static LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM first, LPARAM second) noexcept;
    [[nodiscard]] LRESULT handle(UINT message, WPARAM first, LPARAM second);
    void letGo() noexcept;

    void readLookAgain();
    void readWorkAreaAgain();
    void chooseSide();
    [[nodiscard]] BarLayout layOut(const BarFacts& facts) const;
    void layOutLineAnew();
    void putInPlace();
    void checkEverything();
    void refresh();
    void schedule();
    void setCloaked(bool cloaked);
    void draw();
    void setPointed(std::optional<std::size_t> button);
    [[nodiscard]] std::optional<std::size_t> buttonAt(LPARAM place) const;
    void release(LPARAM place);
    [[nodiscard]] bool isHandle(Point pointer) const;
    void beginDrag(bool movesArea, Point pointer);
    void dragTo(Point pointer);
    void endDrag();
    [[nodiscard]] ui::MeasureWords measure() const;
    [[nodiscard]] Rect placeNow() const;
    [[nodiscard]] bool wouldGrowUp() const;
    void tellPlace();
    void updateTooltips();
    void updateAutomation();

    Place place_;
    Options options_;
    WindowsLook look_ = readWindowsLook();
    RegistryWatch lookWatch_ = watchWindowsLook();
    ui::Fonts& fonts_;
    std::function<Facts()> facts_;
    std::shared_ptr<const Actions> actions_;
    BarSide side_;
    int tallest_ = 0;             // with a message
    std::optional<Point> corner_;  // see rowCorner(). Only once somebody has dragged the bar by itself
    bool growsUp_ = false;
    BarControl control_;
    bool wasPaused_ = false;
    BarLayout layout_;
    ui::Pointed pointed_;
    Time pressedAt_{};
    std::optional<Drag> drag_;
    bool isShown_ = false;
    bool isCloaked_ = false;
    Time nextCheck_{};  // see checkEverything()
    Rect barPlace_;
    Rect toldPlace_;
    Rect toldPointer_;

    ComPtr<ID2D1Factory> factory_;
    ComPtr<ID2D1DCRenderTarget> target_;
    HWND bar_ = nullptr;
    std::optional<ui::Tips> tips_;
    std::unique_ptr<ui::WindowAutomation> automation_;
    std::vector<std::unique_ptr<LineWindow>> line_;
};

}  // namespace snip::recorder

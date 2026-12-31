#pragma once

#include "capture/ScreenPicture.h"
#include "core/Image.h"
#include "core/Rect.h"
#include "graphics/Composition.h"
#include "theme/Look.h"
#include "theme/WindowsEdge.h"

#include <array>
#include <optional>

namespace snip::view {

// What the snip view shows on one screen, as layers that are made once and then only moved. So
// following the mouse costs next to nothing.
//
// Every place is in pixels of the desktop. Nothing reaches the screen before show().
class ScreenLayers {
public:
    struct Lines {
        look::Color line;
        look::Color edge;  // beside it, so that it can be seen on every background
        int width = 1;    // of the line. Its edge is always as thin as it can be
        int likeWindows = 0;  // around an area the edge of Windows' own tool instead, for this scaling in percent
    };
    // `window` covers `screen` and nothing else. The device must be the one that takes the
    // pictures of that screen.
    ScreenLayers(graphics::Device device, HWND window, const Rect& screen);

    // The frozen picture. Without one the screen itself shows, as it goes on behind the window.
    void setPicture(const capture::ScreenPicture* picture);
    void setLines(const Lines& lines);

    // All of the screen is dimmed except for the area. With `isOutlined` there is a line around it. Windows'
    // own lies on the last pixels of a window at the right and the bottom, and just beyond any other area.
    void dim(const std::optional<Rect>& area, bool isOutlined, bool isWindow = false);
    void guide(const std::optional<Point>& crossing);
    // Goes over everything so far. Drawn once, it can be moved. The picture stays until another.
    void drawToolbar(const Image& picture) { layers_.drawWhole(toolbar_, picture, false); }
    void placeToolbar(std::optional<Point> corner) { place(toolbar_, corner); }
    void drawPanel(const Image& picture) { layers_.drawWhole(panel_, picture, false); }
    void placePanel(std::optional<Point> corner) { place(panel_, corner); }
    void drawHelp(const Image& picture) { layers_.drawWhole(help_, picture, false); }
    void placeHelp(std::optional<Point> corner) { place(help_, corner); }
    void drawTip(const Image& picture) { layers_.drawWhole(tip_, picture, false); }
    void placeTip(std::optional<Point> corner) { place(tip_, corner); }
    void drawNote(const Image& picture) { layers_.drawWhole(note_, picture, false); }
    void placeNote(std::optional<Point> corner) { place(note_, corner); }
    // Part of a line that is drawn by hand, see-through around it. It replaces what was there and
    // leaves the rest as it is.
    void drawFreeform(const Image& part, Point corner);
    void removeFreeform() { layers_.remove(freeform_); }

    // Shows all of that at once, with the next redraw. Costs nothing if there is nothing new.
    void show() { layers_.show(); }
    // Takes everything off. show() comes after it too.
    void clear();

    // ---- motion, as motion::view has it. It begins with the next show(), and Windows does the rest.
    void fadeDimming(const motion::Path& path) { layers_.fade(dimming_, path); }
    void fadeEdge(const motion::Path& path) { layers_.fade(areaEdge_, path); }  // of the area, and a line by hand
    // From its place, which it must have already.
    void moveToolbar(const motion::Path& way, const motion::Path& opacity);
    void fadeTip(const motion::Path& path) { layers_.fade(tipFades_, path); }
    // Lights up the area for a moment, with an edge that is `width` pixels wide.
    void flash(const Rect& area, int width);
    [[nodiscard]] Time restsAt() const noexcept { return layers_.restsAt(); }  // when all of it is over
    // Takes off what never goes slowly, so that all the rest can go by itself: the picture, the guide lines, the
    // panel and whatever there is to read.
    void clearStill();

    [[nodiscard]] const Rect& screen() const noexcept { return screen_; }

private:
    using Layer = graphics::Composition::Layer;
    using Group = graphics::Composition::Group;
    // The part of it on this screen, in pixels of the window.
    [[nodiscard]] Rect here(const Rect& place) const noexcept;
    void fill(Layer& layer, const graphics::Composition::Surface& color, const Rect& place);
    void place(Layer& layer, std::optional<Point> corner);
    void outline(const std::optional<Rect>& area);
    void drawWindowsEdge(int percent);
    void placeWindowsEdge(const std::optional<Rect>& area);

    Rect screen_;
    graphics::Composition layers_;
    graphics::Composition::Surface dimColor_;
    graphics::Composition::Surface lineColor_;
    graphics::Composition::Surface edgeColor_;
    graphics::Composition::Surface flashColor_;
    Lines lines_;
    look::WindowsEdge edge_;

    // From the bottom to the top
    Layer picture_;
    Group dimming_;
    std::array<Layer, 4> dimmed_;
    std::array<Layer, 4> guides_;  // the two edges, and then the two lines
    Group areaEdge_;
    std::array<Layer, 8> outline_;  // four sides, and their edges
    std::array<Layer, 8> windowsEdge_;  // as look::windowsEdgeAround() has them
    Layer freeform_;
    Layer help_;
    Layer panel_;
    Group tipFades_;
    Layer tip_;
    Layer note_;
    Group light_;
    Layer flash_;
    Group lightEdge_;
    std::array<Layer, 4> flashEdge_;
    Group bar_;
    Layer toolbar_;
};

// What is left of `whole` around `hole`: above, below, left and right. Any of them may be empty.
[[nodiscard]] std::array<Rect, 4> around(const Rect& whole, const Rect& hole) noexcept;

}  // namespace snip::view

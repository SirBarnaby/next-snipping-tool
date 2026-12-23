#pragma once

#include "capture/ScreenPicture.h"
#include "core/Image.h"
#include "core/Rect.h"
#include "graphics/Device.h"
#include "theme/Look.h"
#include "ui/Measure.h"

#include <windows.h>
#include <dcomp.h>

#include <array>
#include <optional>

namespace snip::view {

// What the snip view shows on one screen, as layers that Windows puts together by itself. They are
// made once and then only moved, so following the mouse costs next to nothing.
//
// Every place is in pixels of the desktop. Nothing reaches the screen before show().
class ScreenLayers {
public:
    struct Lines {
        look::Color line;
        look::Color edge;  // beside it, so that it can be seen on every background
        int width = 1;
    };
    // `window` covers `screen` and nothing else. The device must be the one that takes the
    // pictures of that screen.
    ScreenLayers(graphics::Device device, HWND window, const Rect& screen);

    // The frozen picture. Without one the screen itself shows, as it goes on behind the window.
    void setPicture(const capture::ScreenPicture* picture);
    void setLines(const Lines& lines);

    // All of the screen is dimmed except for the area. With `isOutlined` there is a line around it.
    void dim(const std::optional<Rect>& area, bool isOutlined);
    void guide(const std::optional<Point>& crossing);
    // Goes over everything so far. Drawn once, it can be moved. The picture stays until another.
    void drawToolbar(const Image& picture);
    void placeToolbar(std::optional<Point> corner);
    void drawPanel(const Image& picture);
    void placePanel(std::optional<Point> corner);
    // A line drawn by hand, as a see-through picture of the whole screen of which only `changed`
    // is new. Nothing takes it away.
    void drawFreeform(const Image& picture, const Rect& changed);
    void removeFreeform();

    // Shows all of that at once, with the next redraw. Costs nothing if there is nothing new.
    void show();
    // Takes everything off. show() comes after it too.
    void clear();

    [[nodiscard]] const Rect& screen() const noexcept { return screen_; }

private:
    struct Layer {
        ComPtr<IDCompositionVisual> visual;
        ComPtr<IDCompositionSurface> surface;  // its own, unless it is of one color
        ui::Size size{};
        IDCompositionSurface* shown = nullptr;
        Rect place;
    };
    [[nodiscard]] ComPtr<IDCompositionSurface> makeSurface(int width, int height, bool isOpaque) const;
    [[nodiscard]] ComPtr<IDCompositionSurface> makeColor(look::Color color) const;
    void add(Layer& layer);
    void fill(Layer& layer, IDCompositionSurface* color, const Rect& place);
    void put(Layer& layer, std::optional<Point> corner);
    void draw(Layer& layer, const Image& picture, const Rect& changed);
    void setContent(Layer& layer, IDCompositionSurface* surface);
    void outline(const std::optional<Rect>& area);

    graphics::Device device_;
    Rect screen_;
    ComPtr<IDCompositionDevice> composition_;
    ComPtr<IDCompositionTarget> target_;
    ComPtr<IDCompositionVisual> root_;
    ComPtr<IDCompositionSurface> dimColor_;
    ComPtr<IDCompositionSurface> lineColor_;
    ComPtr<IDCompositionSurface> edgeColor_;
    Lines lines_;
    bool isNew_ = false;

    // From the bottom to the top
    Layer picture_;
    std::array<Layer, 4> dimmed_;
    std::array<Layer, 4> guides_;   // across, its edge, down, its edge
    std::array<Layer, 8> outline_;  // four sides, and their edges
    Layer freeform_;
    Layer panel_;
    Layer toolbar_;
};

// What is left of `whole` around `hole`: above, below, left and right. Any of them may be empty.
[[nodiscard]] std::array<Rect, 4> around(const Rect& whole, const Rect& hole) noexcept;

}  // namespace snip::view

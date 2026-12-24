#pragma once

#include "core/Image.h"
#include "core/Rect.h"
#include "graphics/Device.h"
#include "theme/Look.h"

#include <windows.h>
#include <dcomp.h>

#include <optional>

namespace snip::graphics {

// Colors and pictures that Windows puts together by itself in a window of ours, one above the
// other. Once drawn they are only moved, which costs next to nothing. The window must have
// WS_EX_NOREDIRECTIONBITMAP. All places are in pixels from its corner, and nothing shows before
// show().
class Composition {
public:
    using Surface = ComPtr<IDCompositionSurface>;
    struct Layer {
        ComPtr<IDCompositionVisual> visual;
        Surface surface;  // its own picture, if it has one
        int width = 0;    // of that
        int height = 0;
        IDCompositionSurface* shown = nullptr;
        Rect place;
        std::optional<Rect> part;
    };

    Composition(Device device, HWND window);

    void add(Layer& layer);  // above all others so far

    // ---- a color
    [[nodiscard]] Surface makeColor(look::Color color) const;
    // `color` stays the caller's, since many layers have the same. An empty place takes it away.
    void fill(Layer& layer, IDCompositionSurface* color, const Rect& place);

    // ---- a picture
    void makeRoom(Layer& layer, int width, int height, bool isOpaque);  // forgets what was drawn
    // Only this part is new. `part` has the size of `place`, or is larger and only its start counts.
    void draw(Layer& layer, const Image& part, const Rect& place);
    void draw(Layer& layer, ID3D11Texture2D* picture, const Rect& place);
    // `corner` is where its corner goes, and as many pixels wide and high as `shownAs`, if given.
    void put(Layer& layer, Point corner, std::optional<Rect> shownAs = std::nullopt);
    // Only this part of its picture shows from now on, or all of it.
    void crop(Layer& layer, const std::optional<Rect>& part);
    void remove(Layer& layer);
    void setSmooth(Layer& layer, bool isSmooth);  // for a picture that isn't shown at its own size

    void setOpacity(double opacity);  // of everything together

    // The graphics chip was reset, and nothing of this shows any more.
    [[nodiscard]] bool isLost() const;

    // With the next redraw, all at once. Costs nothing if there is nothing new.
    void show();

private:
    [[nodiscard]] Surface makeSurface(int width, int height, bool isOpaque) const;
    void setContent(Layer& layer, IDCompositionSurface* surface);

    Device device_;
    ComPtr<IDCompositionDevice> composition_;
    ComPtr<IDCompositionTarget> target_;
    ComPtr<IDCompositionVisual> root_;
    ComPtr<IDCompositionEffectGroup> effect_;
    bool isNew_ = false;
};

}  // namespace snip::graphics

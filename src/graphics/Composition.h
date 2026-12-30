#pragma once

#include "core/CardSway.h"
#include "core/Image.h"
#include "core/Rect.h"
#include "graphics/Device.h"
#include "theme/Look.h"
#include "theme/Motion.h"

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
    // Layers that fade and slide together.
    struct Group {
        ComPtr<IDCompositionVisual> visual;
        ComPtr<IDCompositionEffectGroup> effect;
        motion::Moving opacity;
        motion::Moving offset;
    };

    Composition(Device device, HWND window);

    // Above all others so far
    void add(Layer& layer) { place(layer, *root_.Get()); }
    void add(Group& group);
    void add(Layer& layer, const Group& group) { place(layer, *group.visual.Get()); }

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

    // ---- motion. Windows does all of it by itself from the next show() on, evenly and however busy we are. One
    // that is still on its way goes on from where it is.
    void fade(Group& group, const motion::Path& opacity);
    void slide(Group& group, const motion::Path& down);  // in pixels

    void setOpacity(double opacity);  // of everything together

    // Everything together turns as a card at this place, which somebody sees from `distance` pixels away. It
    // begins with show(). Windows moves it by itself with every redraw, however busy this program is.
    void move(const CardMotion& motion, const Rect& card, double distance);

    // The graphics chip was reset, and nothing of this shows any more.
    [[nodiscard]] bool isLost() const;

    // With the next redraw, all at once. Costs nothing if there is nothing new.
    void show();

private:
    [[nodiscard]] Surface makeSurface(int width, int height, bool isOpaque) const;
    void place(Layer& layer, IDCompositionVisual& parent);
    void setContent(Layer& layer, IDCompositionSurface* surface);
    // Hands it to `set`, as an animation or, if nothing moves, as a number.
    template <typename Set>
    void send(const motion::Path& path, Set&& set);
    void needEffect();

    Device device_;
    ComPtr<IDCompositionDevice> composition_;
    ComPtr<IDCompositionTarget> target_;
    ComPtr<IDCompositionVisual> root_;
    ComPtr<IDCompositionEffectGroup> effect_;
    struct Turning {
        ComPtr<IDCompositionScaleTransform3D> scale;
        ComPtr<IDCompositionRotateTransform3D> tilt;
        ComPtr<IDCompositionRotateTransform3D> turn;
        ComPtr<IDCompositionMatrixTransform3D> eye;
        ComPtr<IDCompositionTransform3D> all;
    };
    std::optional<Turning> turning_;  // from the first move() on
    bool isNew_ = false;
};

}  // namespace snip::graphics

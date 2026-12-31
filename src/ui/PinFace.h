#pragma once

#include "core/Image.h"
#include "core/PinShape.h"
#include "core/Rect.h"
#include "graphics/Composition.h"
#include "ui/Canvas.h"

#include <windows.h>

#include <memory>
#include <optional>

namespace snip::ui {

// What all pins are drawn with. Windows takes about 25 ms to make it, so they share one.
class PinPainter {
public:
    [[nodiscard]] ID2D1DCRenderTarget& target();
    [[nodiscard]] Fonts& fonts() noexcept { return fonts_; }
    // For those that play, or may leave soon. They all have the same one, for as long as any of them holds it.
    [[nodiscard]] std::shared_ptr<graphics::DeviceAhead> chip();
    // The graphics chip was reset, and everything on it is gone.
    void makeAgain() noexcept;
    // Changes with that. Pictures from before can't be used any more.
    [[nodiscard]] unsigned round() const noexcept { return round_; }

private:
    ComPtr<ID2D1DCRenderTarget> target_;
    std::weak_ptr<graphics::DeviceAhead> chip_;
    Fonts fonts_;
    unsigned round_ = 1;
};

// How a pin gets its picture onto the screen.
class PinFace {
public:
    PinFace() = default;
    virtual ~PinFace() = default;
    PinFace(const PinFace&) = delete;
    PinFace& operator=(const PinFace&) = delete;

    // Comes with the next draw(), and at once if the window stays as it is.
    virtual void setPicture(std::shared_ptr<const Image> picture) = 0;
    // Puts the window where the pin is. `edge` is how wide the line around it is, on each side.
    virtual void draw(const PinShape& shape, int edge, look::Color color) = 0;
    virtual void fade(const PinShape& shape) = 0;
    // Windows asks for the window to be drawn again.
    virtual void repair() {}
};

// For a picture that seldom changes. Windows keeps it as it was drawn, so it costs nothing while
// it is only there, and words stay readable at every size.
class StillFace : public PinFace {
public:
    static constexpr DWORD Style = WS_EX_LAYERED;

    StillFace(PinPainter& painter, HWND window) : painter_(painter), window_(window) {}

    void setPicture(std::shared_ptr<const Image> picture) override;
    void draw(const PinShape& shape, int edge, look::Color color) override;
    void fade(const PinShape& shape) override;

private:
    void bringPicture();

    PinPainter& painter_;
    HWND window_;
    std::shared_ptr<const Image> picture_;
    // The whole picture. It stays on the graphics chip, so that zooming only has to draw it.
    ComPtr<ID2D1Bitmap> bitmap_;
    unsigned bitmapRound_ = 0;
};

// A pin as the graphics chip puts it together: the picture, and what shows around it as a line.
struct PinLayers {
    // On top of what is there already, and maybe in a group.
    template <typename... Group>
    void addTo(graphics::Composition& all, const Group&... group) {
        all.add(line, group...);
        all.add(picture, group...);
    }
    // Once the picture is drawn
    void place(graphics::Composition& all, const Rect& inside, int edge, look::Color color);

    graphics::Composition::Layer line;
    graphics::Composition::Layer picture;
    graphics::Composition::Surface surface;  // for the line
    std::optional<look::Color> colorNow;     // of that
};

// For one that changes many times a second. Only the new picture goes to the graphics chip, and
// the chip does the rest.
class PlayingFace : public PinFace {
public:
    static constexpr DWORD Style = WS_EX_NOREDIRECTIONBITMAP;

    PlayingFace(PinPainter& painter, HWND window) : painter_(painter), window_(window) {}

    void setPicture(std::shared_ptr<const Image> picture) override;
    void draw(const PinShape& shape, int edge, look::Color color) override;
    void fade(const PinShape& shape) override;
    void repair() override;

private:
    struct Layers {
        Layers(std::shared_ptr<graphics::DeviceAhead> ahead, HWND window);

        std::shared_ptr<graphics::DeviceAhead> chip;
        graphics::Composition all;
        PinLayers pin;
    };
    template <typename Work>
    void onChip(Work work);
    void bringPicture();
    void place();

    PinPainter& painter_;
    HWND window_;
    std::shared_ptr<const Image> picture_;
    bool isOpaque_ = true;
    std::optional<Layers> layers_;
    unsigned round_ = 0;  // of the painter, when they were made
    std::optional<PinShape> shape_;
    int edge_ = 0;
    look::Color color_;
};

// What a pin looks like: the picture at this size with the line around it, or nothing around a
// freeform one.
void paintPin(const Canvas& canvas, ID2D1RenderTarget& target, ID2D1Bitmap* picture, Size size, int edge, look::Color color);

}  // namespace snip::ui

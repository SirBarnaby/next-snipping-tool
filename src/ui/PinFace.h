#pragma once

#include "core/Image.h"
#include "core/PinShape.h"
#include "core/Rect.h"
#include "graphics/Composition.h"
#include "ui/Canvas.h"

#include <windows.h>

#include <array>
#include <memory>
#include <optional>

namespace snip::ui {

// What all pins are drawn with. Windows takes about 25 ms to make it, so they share one.
class PinPainter {
public:
    [[nodiscard]] ID2D1DCRenderTarget& target();
    [[nodiscard]] Fonts& fonts() noexcept { return fonts_; }
    [[nodiscard]] graphics::DeviceAhead& chip() noexcept { return chip_; }  // for those that play, or leave
    // The graphics chip was reset, and everything on it is gone.
    void makeAgain() noexcept;
    // Changes with that. Pictures from before can't be used any more.
    [[nodiscard]] unsigned round() const noexcept { return round_; }

private:
    ComPtr<ID2D1DCRenderTarget> target_;
    graphics::DeviceAhead chip_;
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
    virtual void draw(const PinShape& shape, int edge, look::Color accent) = 0;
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
    void draw(const PinShape& shape, int edge, look::Color accent) override;
    void fade(const PinShape& shape) override;

private:
    [[nodiscard]] ID2D1Bitmap* bringPicture();

    PinPainter& painter_;
    HWND window_;
    std::shared_ptr<const Image> picture_;
    // The whole picture. It stays on the graphics chip, so that zooming only has to draw it.
    ComPtr<ID2D1Bitmap> bitmap_;
    unsigned bitmapRound_ = 0;
};

// For one that changes many times a second. Only the new picture goes to the graphics chip, and
// the chip does the rest.
class PlayingFace : public PinFace {
public:
    static constexpr DWORD Style = WS_EX_NOREDIRECTIONBITMAP;

    PlayingFace(PinPainter& painter, HWND window) : painter_(painter), window_(window) {}

    void setPicture(std::shared_ptr<const Image> picture) override;
    void draw(const PinShape& shape, int edge, look::Color accent) override;
    void fade(const PinShape& shape) override;
    void repair() override;

private:
    struct Layers {
        Layers(const graphics::Device& chip, HWND window);

        graphics::Composition all;
        graphics::Composition::Surface white;
        graphics::Composition::Surface black;
        graphics::Composition::Surface accent;
        std::optional<look::Color> accentColor;
        graphics::Composition::Layer picture;
        std::array<graphics::Composition::Layer, 12> outline;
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
    look::Color accent_;
};

// The same as any face shows it, in memory and with its alpha multiplied in. `edge` is part of its size.
[[nodiscard]] Image drawnPin(PinPainter& painter, const Image& picture, Size size, int edge, look::Color accent);

// What a pin looks like: the picture at this size with the line around it, or nothing around a
// freeform one.
void paintPin(const Canvas& canvas, ID2D1RenderTarget& target, ID2D1Bitmap* picture, Size size, int edge, look::Color accent);

}  // namespace snip::ui

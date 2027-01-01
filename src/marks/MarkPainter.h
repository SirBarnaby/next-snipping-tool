#pragma once

#include "core/Image.h"
#include "core/Rect.h"
#include "marks/Mark.h"
#include "marks/MarkPicture.h"
#include "ui/Canvas.h"
#include "win/Com.h"

#include <windows.h>

#include <unknwn.h>

#include <d2d1_1.h>
#include <inkrenderer.h>

#include <functional>

namespace snip::marks {

// Turns marks into pictures. A window keeps one, because getting ready takes longer than painting. Only for
// one thread, on which COM must be initialized.
class MarkPainter {
public:
    // Else the first mark waits for it.
    void getReady();
    // With the room that its words take.
    [[nodiscard]] Mark measured(Mark mark);
    // What it looks like in a picture of this size. What lies outside is left out, since nobody ever sees it.
    [[nodiscard]] MarkPicture paint(const Mark& mark, const Rect& picture);

private:
    using Draw = std::function<void()>;

    // The colors are multiplied by their alpha.
    [[nodiscard]] Image painted(const Rect& part, const Draw& draw);
    [[nodiscard]] MarkPicture paintInk(const Ink& ink, const Style& style, const Rect& picture);
    void draw(const Shape& shape, const Style& style);
    void draw(const Words& words, const Style& style);
    void draw(const Step& step, const Style& style);
    void draw(const Photo& photo, const Style& style);
    [[nodiscard]] ComPtr<ID2D1SolidColorBrush> brush(std::uint32_t color);

    ui::Fonts fonts_;
    ComPtr<ID2D1DeviceContext> context_;
    ComPtr<ID2D1StrokeStyle> round_;
    ComPtr<IInkD2DRenderer> ink_;
};

}  // namespace snip::marks

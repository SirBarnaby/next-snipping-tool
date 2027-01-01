#include "marks/InkStrokes.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>
#include <vector>

#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.Numerics.h>
#include <winrt/Windows.UI.h>

namespace snip::marks {

using winrt::Windows::UI::Input::Inking::InkDrawingAttributes;
using winrt::Windows::UI::Input::Inking::InkDrawingAttributesKind;
using winrt::Windows::UI::Input::Inking::InkPoint;
using winrt::Windows::UI::Input::Inking::InkStroke;
using winrt::Windows::UI::Input::Inking::InkStrokeBuilder;
using winrt::Windows::UI::Input::Inking::PenTipShape;

InkDrawingAttributes attributesOf(const Pen& pen) {
    const bool isPencil = pen.kind == Pen::Kind::Pencil;
    InkDrawingAttributes look = isPencil ? InkDrawingAttributes::CreateForPencil() : InkDrawingAttributes();
    if (isPencil) {
        look.PencilProperties().Opacity(pen.pencilOpacity);
    } else {
        look.PenTip(pen.isSquare ? PenTipShape::Rectangle : PenTipShape::Circle);
        look.PenTipTransform({pen.tilt.across1, pen.tilt.across2, pen.tilt.down1, pen.tilt.down2, 0, 0});
    }
    look.Size({pen.width, pen.height});
    look.FitToCurve(pen.isSmooth);
    look.IgnorePressure(pen.ignoresPressure);
    look.IgnoreTilt(pen.ignoresTilt);
    return look;
}

InkStroke strokeOf(const Ink& ink) {
    const auto spots = winrt::single_threaded_vector<InkPoint>();
    for (const InkSpot& spot : *ink.spots) {
        spots.Append(InkPoint({spot.x, spot.y}, spot.pressure, spot.tiltX, spot.tiltY, spot.time));
    }
    InkStrokeBuilder builder;
    builder.SetDefaultDrawingAttributes(attributesOf(ink.pen));
    const Shift& to = ink.shift;
    return builder.CreateStrokeFromInkPoints(spots, {to.acrossX, to.acrossY, to.downX, to.downY, to.byX, to.byY});
}

std::vector<InkSpot> spotsOf(const InkStroke& stroke) {
    std::vector<InkSpot> spots;
    for (const InkPoint& point : stroke.GetInkPoints()) {
        const auto at = point.Position();
        spots.push_back({.x = at.X, .y = at.Y, .pressure = point.Pressure(), .tiltX = point.TiltX(), .tiltY = point.TiltY(), .time = point.Timestamp()});
    }
    return spots;
}

Mark markOf(const InkStroke& stroke) {
    const InkDrawingAttributes look = stroke.DrawingAttributes();
    const bool isPencil = look.Kind() == InkDrawingAttributesKind::Pencil;
    const auto size = look.Size();
    Pen pen{.kind = isPencil ? Pen::Kind::Pencil : look.DrawAsHighlighter() ? Pen::Kind::Highlighter : Pen::Kind::Pen,
            .width = size.Width,
            .height = size.Height,
            .isSmooth = look.FitToCurve(),
            .ignoresPressure = look.IgnorePressure(),
            .ignoresTilt = look.IgnoreTilt()};
    if (isPencil) {
        pen.pencilOpacity = static_cast<float>(look.PencilProperties().Opacity());
    } else {
        const auto tip = look.PenTipTransform();
        pen.isSquare = look.PenTip() == PenTipShape::Rectangle;
        pen.tilt = {.across1 = tip.m11, .across2 = tip.m12, .down1 = tip.m21, .down2 = tip.m22};
    }

    const auto to = stroke.PointTransform();
    const auto color = look.Color();
    return {.style = {.color = static_cast<std::uint32_t>(color.R) << 16 | static_cast<std::uint32_t>(color.G) << 8 | color.B,
                      .width = std::max(1, static_cast<int>(std::lround(std::max(size.Width, size.Height))))},
            .what = inkOf(spotsOf(stroke), pen, {.acrossX = to.m11, .acrossY = to.m12, .downX = to.m21, .downY = to.m22, .byX = to.m31, .byY = to.m32})};
}

}  // namespace snip::marks

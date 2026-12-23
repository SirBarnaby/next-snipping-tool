#include "controls/CropFrameView.h"

#include "controls/Parts.h"

#include <utility>

namespace snip::controls {

namespace {

using winrt::Windows::Foundation::Rect;
using winrt::Windows::UI::Core::CoreCursorType;

constexpr double GripSize = 12;
constexpr double GripEdge = 2;

// Dimmed as when an area is chosen. White and black lie on the picture, whatever the colors of the
// window are, and the accent color follows Windows.
constexpr wchar_t Layer[] = LR"(
<Canvas xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation">
  <Path Fill="#99000000"/>
  <Rectangle Stroke="White"/>
  <Ellipse Stroke="White" Fill="{ThemeResource SystemControlHighlightAccentBrush}"/>
  <Ellipse Stroke="White" Fill="{ThemeResource SystemControlHighlightAccentBrush}"/>
  <Ellipse Stroke="White" Fill="{ThemeResource SystemControlHighlightAccentBrush}"/>
  <Ellipse Stroke="White" Fill="{ThemeResource SystemControlHighlightAccentBrush}"/>
  <Ellipse Stroke="White" Fill="{ThemeResource SystemControlHighlightAccentBrush}"/>
  <Ellipse Stroke="White" Fill="{ThemeResource SystemControlHighlightAccentBrush}"/>
  <Ellipse Stroke="White" Fill="{ThemeResource SystemControlHighlightAccentBrush}"/>
  <Ellipse Stroke="White" Fill="{ThemeResource SystemControlHighlightAccentBrush}"/>
</Canvas>)";

void place(const xaml::FrameworkElement& element, double left, double top, double width, double height) {
    xaml::Controls::Canvas::SetLeft(element, left);
    xaml::Controls::Canvas::SetTop(element, top);
    element.Width(width);
    element.Height(height);
}

xaml::Media::RectangleGeometry shapeOf(const Rect& rect) {
    xaml::Media::RectangleGeometry shape;
    shape.Rect(rect);
    return shape;
}

}  // namespace

CropFrameView::CropFrameView(xaml::Controls::Canvas layer)
    : layer_(std::move(layer)), cutOff_(nullptr), edge_(nullptr), grips_{nullptr, nullptr, nullptr, nullptr,
                                                                         nullptr, nullptr, nullptr, nullptr} {
    const auto parts = xaml::Markup::XamlReader::Load(Layer).as<xaml::Controls::Canvas>();
    layer_.Children().Append(parts);
    cutOff_ = parts.Children().GetAt(0).as<xaml::Shapes::Path>();
    edge_ = parts.Children().GetAt(1).as<xaml::Shapes::Rectangle>();
    for (std::uint32_t i = 0; i < grips_.size(); ++i) {
        grips_[i] = parts.Children().GetAt(2 + i).as<xaml::Shapes::Ellipse>();
    }
    hide();
}

void CropFrameView::show(const Rect& picture, const Rect& frame, double unit) {
    xaml::Media::GeometryGroup outside;
    outside.FillRule(xaml::Media::FillRule::EvenOdd);
    outside.Children().Append(shapeOf(picture));
    outside.Children().Append(shapeOf(frame));
    cutOff_.Data(outside);
    place(edge_, frame.X, frame.Y, frame.Width, frame.Height);
    edge_.StrokeThickness(unit);

    const double size = GripSize * unit;
    std::size_t next = 0;
    for (const double down : {0.0, 0.5, 1.0}) {
        for (const double right : {0.0, 0.5, 1.0}) {
            if (right == 0.5 && down == 0.5) {
                continue;  // the middle has none
            }
            const auto& grip = grips_[next++];
            place(grip, frame.X + frame.Width * right - size / 2, frame.Y + frame.Height * down - size / 2, size, size);
            grip.StrokeThickness(GripEdge * unit);
        }
    }
    layer_.Visibility(xaml::Visibility::Visible);
}

void CropFrameView::hide() { layer_.Visibility(xaml::Visibility::Collapsed); }

void showCropCursor(std::optional<CropGrip> grip) {
    if (!grip) {
        showCursor(CoreCursorType::Arrow);
        return;
    }
    switch (*grip) {
        case CropGrip::Whole: showCursor(CoreCursorType::SizeAll); break;
        case CropGrip::Left:
        case CropGrip::Right: showCursor(CoreCursorType::SizeWestEast); break;
        case CropGrip::Top:
        case CropGrip::Bottom: showCursor(CoreCursorType::SizeNorthSouth); break;
        case CropGrip::TopLeft:
        case CropGrip::BottomRight: showCursor(CoreCursorType::SizeNorthwestSoutheast); break;
        default: showCursor(CoreCursorType::SizeNortheastSouthwest); break;
    }
}

}  // namespace snip::controls

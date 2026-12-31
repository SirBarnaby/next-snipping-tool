#include "draw/CropCorners.h"

#include "controls/ArrowKeys.h"
#include "controls/CropFrameView.h"
#include "controls/Parts.h"
#include "text/Text.h"

#include <winrt/Windows.UI.Input.h>

#include <cmath>
#include <cstdint>
#include <string>
#include <utility>

namespace snip::draw {
namespace {

namespace xaml = controls::xaml;
using editing::Area;
using xaml::Automation::AutomationProperties;
using xaml::Controls::ContentControl;

constexpr double Field = 48;  // of a corner, around the dot in its middle
constexpr int KeyMoves = 5;   // pixels of the snip

constexpr wchar_t Layer[] = LR"(
<Canvas xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation">
  <Path Fill="#99000000" IsHitTestVisible="False"/>
  <Rectangle Stroke="White" IsHitTestVisible="False"/>
</Canvas>)";

constexpr wchar_t CornerMarkup[] = LR"(
<ContentControl xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation" Width="48" Height="48" IsTabStop="True"
                UseSystemFocusVisuals="True" ManipulationMode="None" RenderTransformOrigin="0.5,0.5">
  <Grid Width="48" Height="48" Background="Transparent">
    <Ellipse Width="20" Height="20" Fill="White"/>
  </Grid>
</ContentControl>)";

constexpr std::pair<CropGrip, Text> Names[] = {
    {CropGrip::TopLeft, Text::CropTopLeft},
    {CropGrip::TopRight, Text::CropTopRight},
    {CropGrip::BottomLeft, Text::CropBottomLeft},
    {CropGrip::BottomRight, Text::CropBottomRight},
};

xaml::Media::RectangleGeometry shapeOf(const Area& area) {
    xaml::Media::RectangleGeometry shape;
    shape.Rect({static_cast<float>(area.left), static_cast<float>(area.top), static_cast<float>(area.width()), static_cast<float>(area.height())});
    return shape;
}

ContentControl newCorner() { return xaml::Markup::XamlReader::Load(CornerMarkup).as<ContentControl>(); }

}  // namespace

CropCorners::CropCorners(const xaml::Controls::Canvas& layer, Doors doors)
    : layer_(layer), doors_(std::move(doors)), outside_(nullptr), edge_(nullptr),
      corners_{Corner{Names[0].first, newCorner()}, Corner{Names[1].first, newCorner()}, Corner{Names[2].first, newCorner()}, Corner{Names[3].first, newCorner()}} {
    const auto parts = xaml::Markup::XamlReader::Load(Layer).as<xaml::Controls::Canvas>();
    outside_ = parts.Children().GetAt(0).as<xaml::Shapes::Path>();
    edge_ = parts.Children().GetAt(1).as<xaml::Shapes::Rectangle>();
    for (std::size_t i = 0; i < corners_.size(); ++i) {
        AutomationProperties::SetName(corners_[i].part, winrt::hstring(text(Names[i].second)));
        parts.Children().Append(corners_[i].part);
        bind(corners_[i]);
    }
    layer_.Children().Append(parts);
    hide();
}

editing::Spot CropCorners::spotOf(const xaml::Input::PointerRoutedEventArgs& pointer) const {
    const auto at = pointer.GetCurrentPoint(layer_).Position();
    return {.x = at.X, .y = at.Y};
}

void CropCorners::bind(const Corner& corner) {
    const CropGrip grip = corner.grip;
    const ContentControl part = corner.part;
    const auto letGo = [this](const auto&, const auto&) { drag_.reset(); };
    part.PointerPressed([this, part](const auto&, const auto& pointer) {
        drag_ = {.from = doors_.frame(), .start = spotOf(pointer)};
        part.CapturePointer(pointer.Pointer());
        pointer.Handled(true);  // or the picture would move under it
    });
    part.PointerMoved([this, grip](const auto&, const auto& pointer) {
        controls::showCropCursor(grip);
        if (drag_) {
            const editing::Spot now = spotOf(pointer);
            doors_.drag(drag_->from, grip, static_cast<int>(std::lround(now.x - drag_->start.x)), static_cast<int>(std::lround(now.y - drag_->start.y)));
        }
    });
    part.PointerReleased([this, part](const auto&, const auto& pointer) {
        drag_.reset();
        part.ReleasePointerCapture(pointer.Pointer());
    });
    part.PointerCaptureLost(letGo);
    part.PointerExited([this](const auto&, const auto&) {
        if (!drag_) {
            controls::showCropCursor(std::nullopt);
        }
    });
    part.KeyDown([this, part, grip](const auto&, const auto& key) {
        if (controls::isArrow(key.Key())) {
            const auto [right, down] = controls::directionOf(key.Key());
            doors_.drag(doors_.frame(), grip, right * KeyMoves, down * KeyMoves);
            const Area frame = doors_.frame();
            controls::announce(part, text(Text::AreaSize, {std::to_wstring(frame.width()), std::to_wstring(frame.height())}));
            key.Handled(true);
        }
    });
}

void CropCorners::show(const Area& picture, double unit) {
    const Area frame = doors_.frame();
    xaml::Media::GeometryGroup outside;
    outside.FillRule(xaml::Media::FillRule::EvenOdd);
    outside.Children().Append(shapeOf(picture));
    outside.Children().Append(shapeOf(frame));
    outside_.Data(outside);
    controls::place(edge_, frame.left, frame.top, frame.width(), frame.height());
    edge_.StrokeThickness(unit);
    for (const auto& [grip, part] : corners_) {
        const bool isLeft = grip == CropGrip::TopLeft || grip == CropGrip::BottomLeft;
        const bool isTop = grip == CropGrip::TopLeft || grip == CropGrip::TopRight;
        xaml::Media::ScaleTransform size;
        size.ScaleX(unit);
        size.ScaleY(unit);
        part.RenderTransform(size);
        controls::place(part, static_cast<double>(isLeft ? frame.left : frame.right) - Field / 2,
                        static_cast<double>(isTop ? frame.top : frame.bottom) - Field / 2, Field, Field);
    }
    layer_.Visibility(xaml::Visibility::Visible);
}

void CropCorners::hide() {
    drag_.reset();
    layer_.Visibility(xaml::Visibility::Collapsed);
    controls::showCropCursor(std::nullopt);
}

}  // namespace snip::draw

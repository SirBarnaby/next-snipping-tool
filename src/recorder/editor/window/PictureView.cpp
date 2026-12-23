#include "recorder/editor/window/PictureView.h"

#include "recorder/DecimalPoint.h"
#include "recorder/editor/EditorWords.h"
#include "text/Text.h"

#include <cmath>
#include <utility>
#include <vector>

namespace snip::recorder::editor {
namespace {

using winrt::Windows::Foundation::Point;
using winrt::Windows::Foundation::Rect;
using winrt::Windows::UI::Core::CoreCursor;
using winrt::Windows::UI::Core::CoreCursorType;
using winrt::Windows::UI::Core::CoreWindow;

constexpr std::size_t PicturesKept = 2;
constexpr double GripSize = 12;
constexpr int MouseReach = 10;
constexpr int TouchReach = 22;

void placeAt(const xaml::FrameworkElement& element, const Box& box) {
    xaml::Controls::Canvas::SetLeft(element, box.left);
    xaml::Controls::Canvas::SetTop(element, box.top);
    element.Width(std::max(box.width, 0.0));
    element.Height(std::max(box.height, 0.0));
}

Rect rectOf(const Box& box) {
    return {static_cast<float>(box.left), static_cast<float>(box.top), static_cast<float>(box.width),
            static_cast<float>(box.height)};
}

// Closer to an edge with a mouse, further with a finger.
int reachOf(const xaml::Input::PointerRoutedEventArgs& pointer) {
    return pointer.Pointer().PointerDeviceType() == winrt::Windows::Devices::Input::PointerDeviceType::Touch ? TouchReach
                                                                                                            : MouseReach;
}

CoreCursorType cursorFor(CropGrip grip) {
    switch (grip) {
        case CropGrip::Whole: return CoreCursorType::SizeAll;
        case CropGrip::Left:
        case CropGrip::Right: return CoreCursorType::SizeWestEast;
        case CropGrip::Top:
        case CropGrip::Bottom: return CoreCursorType::SizeNorthSouth;
        case CropGrip::TopLeft:
        case CropGrip::BottomRight: return CoreCursorType::SizeNorthwestSoutheast;
        default: return CoreCursorType::SizeNortheastSouthwest;
    }
}

// Tells Narrator that this is a picture. Windows 10 takes no other way to say so.
struct PicturePeer : xaml::Automation::Peers::FrameworkElementAutomationPeerT<PicturePeer> {
    explicit PicturePeer(const xaml::FrameworkElement& picture) : FrameworkElementAutomationPeerT(picture) {}
    [[nodiscard]] xaml::Automation::Peers::AutomationControlType GetAutomationControlTypeCore() const {
        return xaml::Automation::Peers::AutomationControlType::Image;
    }
};

struct PictureControl : xaml::Controls::UserControlT<PictureControl> {
    [[nodiscard]] xaml::Automation::Peers::AutomationPeer OnCreateAutomationPeer() const {
        return winrt::make<PicturePeer>(*this);
    }
};

xaml::Controls::UserControl putIntoControl(const xaml::Controls::Border& place) {
    const auto inside = place.Child().as<xaml::Controls::Grid>();
    place.Child(nullptr);
    const xaml::Controls::UserControl control = winrt::make<PictureControl>();
    control.IsTabStop(true);
    control.UseSystemFocusVisuals(true);
    control.FocusVisualMargin({2, 2, 2, 2});
    control.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
    control.VerticalContentAlignment(xaml::VerticalAlignment::Stretch);
    control.Content(inside);
    place.Child(control);
    return control;
}

}  // namespace

PictureView::PictureView(const xaml::FrameworkElement& window, EditorModel& model, Edit edit, const Later& later)
    : model_(model),
      edit_(std::move(edit)),
      whole_(nullptr),
      ground_(part<xaml::Controls::Grid>(window, L"Ground")),
      room_(part<xaml::Controls::Canvas>(window, L"Room")),
      image_(part<xaml::Controls::Image>(window, L"Shown")),
      stroke_(part<xaml::Shapes::Polyline>(window, L"Stroke")),
      brush_{part<xaml::Shapes::Ellipse>(window, L"BrushEdge"), part<xaml::Shapes::Ellipse>(window, L"BrushOuterEdge")},
      cropFrame_(part<xaml::Controls::Canvas>(window, L"CropFrame")),
      cutOff_(part<xaml::Shapes::Path>(window, L"CutOff")),
      frameEdge_(part<xaml::Shapes::Rectangle>(window, L"FrameEdge")),
      maker_(PicturesKept, [this, later] { later([this] { showLatest(); }); }) {
    whole_ = putIntoControl(part<xaml::Controls::Border>(window, L"PicturePlace"));
    for (auto& grip : grips_) {
        grip = xaml::Markup::XamlReader::Load(
                   LR"(<Ellipse xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation" Width="12" Height="12"
                        Stroke="White" StrokeThickness="2" Fill="{ThemeResource SystemControlHighlightAccentBrush}"/>)")
                   .as<xaml::Shapes::Ellipse>();
        cropFrame_.Children().Append(grip);
    }
    room_.SizeChanged([this](const auto&, const auto&) { fit(); });
    ground_.PointerPressed([this](const auto&, const auto& pointer) { press(pointer); });
    ground_.PointerMoved([this](const auto&, const auto& pointer) { move(pointer); });
    ground_.PointerReleased([this](const auto&, const auto& pointer) {
        release(true);
        ground_.ReleasePointerCapture(pointer.Pointer());
    });
    ground_.PointerCaptureLost([this](const auto&, const auto&) { release(false); });
    ground_.PointerExited([this](const auto&, const auto&) {
        showBrush(std::nullopt);
        setPointer(std::nullopt);
    });
}

void PictureView::focus() const { whole_.Focus(xaml::FocusState::Programmatic); }

bool PictureView::hasFocus() const { return whole_.FocusState() != xaml::FocusState::Unfocused; }

void PictureView::fit() {
    place_.reset();
    refresh();
}

void PictureView::refresh() {
    const View view = model_.shownView();
    if (!place_ || view != placedView_) {
        const double scale = room_.XamlRoot() ? room_.XamlRoot().RasterizationScale() : 1.0;
        const bool isSameShape = view == placedView_;
        place_.emplace(view, room_.ActualWidth(), room_.ActualHeight(), 1 / scale);
        placedView_ = view;
        if (isSameShape) {
            placePicture();  // the old picture will do until the new one is there
        }
    }
    const auto& frames = model_.clip().frames;
    const std::optional<std::size_t> before = model_.comparedWith();
    maker_.want({.store = model_.clip().store, .view = view, .size = place_->pixels()},
                {{.frame = frames[model_.current()],
                  .before = before ? std::optional(frames[*before]) : std::nullopt}});
    showLatest();  // it may have been made before

    nameIt();
    showCropFrame();
    showStroke();
    if (model_.mode() != Mode::Freezing) {
        showBrush(std::nullopt);
    }
}

// Whoever steps through the frames, or moves the crop frame, hears where they are.
void PictureView::nameIt() {
    const auto& frames = model_.clip().frames;
    const std::wstring name =
        model_.mode() == Mode::Cropping
            ? text(Text::CropArea, {std::to_wstring(model_.cropFrame().width()), std::to_wstring(model_.cropFrame().height())})
            : frameName(model_.current(), frames.size(), frames[model_.current()].delay, decimalPoint());
    if (AutomationProperties::GetName(whole_) == name) {
        return;
    }
    AutomationProperties::SetName(whole_, name);
    if (hasFocus() && !model_.isPlaying()) {
        announce(whole_, name);
    }
}

void PictureView::placePicture() { placeAt(image_, place_->box()); }

void PictureView::showLatest() {
    const PictureMaker::Picture latest = maker_.latest();
    if (!latest || latest == shown_ || !place_) {
        return;
    }
    shown_ = latest;
    copyInto(bitmap_, *latest);
    if (image_.Source() != bitmap_) {
        image_.Source(bitmap_);
    }
    placePicture();
}

void PictureView::showCropFrame() {
    const bool isCropping = model_.mode() == Mode::Cropping;
    cropFrame_.Visibility(visibleIf(isCropping));
    if (!isCropping) {
        return;
    }
    const Box frame = place_->ofRecorded(model_.cropFrame());
    xaml::Media::GeometryGroup shape;
    shape.FillRule(xaml::Media::FillRule::EvenOdd);
    for (const Box& box : {place_->box(), frame}) {
        xaml::Media::RectangleGeometry rectangle;
        rectangle.Rect(rectOf(box));
        shape.Children().Append(rectangle);
    }
    cutOff_.Data(shape);
    placeAt(frameEdge_, frame);

    std::size_t next = 0;
    for (const double down : {0.0, 0.5, 1.0}) {
        for (const double right : {0.0, 0.5, 1.0}) {
            if (right == 0.5 && down == 0.5) {
                continue;
            }
            placeAt(grips_[next++], {.left = frame.left + frame.width * right - GripSize / 2,
                                     .top = frame.top + frame.height * down - GripSize / 2,
                                     .width = GripSize,
                                     .height = GripSize});
        }
    }
}

// The mask itself is as exact as the picture. This line shows the same while the brush moves.
void PictureView::showStroke() {
    if (!model_.stroke()) {
        stroke_.Points().Clear();
    }
    stroke_.StrokeThickness(model_.brushSize() * place_->scale());
}

void PictureView::showBrush(std::optional<xaml::Input::PointerRoutedEventArgs> at) {
    const bool shows = at && model_.mode() == Mode::Freezing;
    double size = model_.brushSize() * (place_ ? place_->scale() : 1);
    for (const auto& edge : brush_) {
        edge.Visibility(visibleIf(shows));
        if (shows) {
            const Point place = placeOf(*at);
            placeAt(edge, {.left = place.X - size / 2, .top = place.Y - size / 2, .width = size, .height = size});
        }
        size += 2;
    }
}

void PictureView::setPointer(std::optional<CropGrip> grip) const {
    if (const CoreWindow window = CoreWindow::GetForCurrentThread()) {
        window.PointerCursor(CoreCursor(grip ? cursorFor(*grip) : CoreCursorType::Arrow, 0));
    }
}

std::optional<CropGrip> PictureView::gripUnder(const xaml::Input::PointerRoutedEventArgs& pointer) const {
    const Box frame = place_->ofRecorded(model_.cropFrame());
    const Point at = placeOf(pointer);
    const auto whole = [](double place) { return static_cast<int>(std::lround(place)); };
    return gripAt({whole(frame.left), whole(frame.top), whole(frame.left + frame.width), whole(frame.top + frame.height)},
                  {whole(at.X), whole(at.Y)}, reachOf(pointer));
}

Point PictureView::placeOf(const xaml::Input::PointerRoutedEventArgs& pointer) const {
    return pointer.GetCurrentPoint(room_).Position();
}

void PictureView::press(const xaml::Input::PointerRoutedEventArgs& pointer) {
    whole_.Focus(xaml::FocusState::Pointer);
    const auto point = pointer.GetCurrentPoint(room_);
    if (!place_ || point.Properties().IsRightButtonPressed() || point.Properties().IsMiddleButtonPressed()) {
        return;
    }
    const Point at = point.Position();
    if (model_.mode() == Mode::Cropping) {
        if (const auto grip = gripUnder(pointer)) {
            cropDrag_ = {.from = model_.cropFrame(), .grip = *grip, .start = place_->toRecorded(at.X, at.Y)};
            ground_.CapturePointer(pointer.Pointer());
        }
    } else if (model_.mode() == Mode::Freezing) {
        model_.beginStroke(place_->toRecorded(at.X, at.Y));
        stroke_.Points().Clear();
        stroke_.Points().Append(at);
        stroke_.Points().Append({at.X + 0.01F, at.Y});  // a line without length wouldn't show
        ground_.CapturePointer(pointer.Pointer());
    }
}

void PictureView::move(const xaml::Input::PointerRoutedEventArgs& pointer) {
    if (!place_) {
        return;
    }
    if (model_.stroke()) {
        // Everywhere the brush has been since, or a quick one would leave corners.
        const auto points = pointer.GetIntermediatePoints(room_);
        for (std::uint32_t i = points.Size(); i-- > 0;) {
            const Point at = points.GetAt(i).Position();
            model_.moveStroke(place_->toRecorded(at.X, at.Y));
            stroke_.Points().Append(at);
        }
    }
    const Point at = placeOf(pointer);
    if (cropDrag_) {
        const Mask::Point now = place_->toRecorded(at.X, at.Y);
        edit_([&] {
            model_.dragCrop(cropDrag_->from, cropDrag_->grip, static_cast<int>(std::lround(now.x - cropDrag_->start.x)),
                            static_cast<int>(std::lround(now.y - cropDrag_->start.y)));
        });
    } else if (model_.mode() == Mode::Cropping) {
        setPointer(gripUnder(pointer));
    }
    showBrush(pointer);
}

void PictureView::release(bool counts) {
    cropDrag_.reset();
    if (model_.stroke()) {
        edit_([&] { model_.endStroke(counts); });
    }
}

}  // namespace snip::recorder::editor

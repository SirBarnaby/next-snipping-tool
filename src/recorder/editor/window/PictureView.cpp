#include "recorder/editor/window/PictureView.h"

#include "recorder/DecimalPoint.h"
#include "recorder/editor/EditorWords.h"
#include "text/Text.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <random>
#include <utility>

namespace snip::recorder::editor {
namespace {

using winrt::Windows::Foundation::Rect;

constexpr std::size_t PicturesKept = 2;
// How far from an edge it can still be taken hold of. A finger isn't as exact as a mouse.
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

bool isFinger(const xaml::Input::PointerRoutedEventArgs& pointer) {
    return pointer.Pointer().PointerDeviceType() == winrt::Windows::Devices::Input::PointerDeviceType::Touch;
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

PictureView::PictureView(const xaml::FrameworkElement& window, EditorModel& model, Change change, const Later& later)
    : model_(model),
      change_(std::move(change)),
      whole_(nullptr),
      ground_(part<xaml::Controls::Grid>(window, L"Ground")),
      room_(part<xaml::Controls::Canvas>(window, L"Room")),
      image_(part<xaml::Controls::Image>(window, L"Shown")),
      stroke_(part<xaml::Shapes::Polyline>(window, L"Stroke")),
      hiding_(part<xaml::Controls::Canvas>(window, L"Hiding")),
      brush_{part<xaml::Shapes::Ellipse>(window, L"BrushEdge"), part<xaml::Shapes::Ellipse>(window, L"BrushOuterEdge")},
      cropFrame_(part<xaml::Controls::Canvas>(window, L"CropFrame")),
      maker_(PicturesKept, [this, later] { later([this] { showLatest(); }); }) {
    whole_ = putIntoControl(part<xaml::Controls::Border>(window, L"PicturePlace"));
    // The keys are for the frames from the start. Before this moment nothing can take the focus.
    whole_.Loaded([this](const auto&, const auto&) { focus(); });
    room_.SizeChanged([this](const auto&, const auto&) { fit(accent_); });
    ground_.PointerPressed([this](const auto&, const auto& pointer) { press(pointer); });
    ground_.PointerMoved([this](const auto&, const auto& pointer) { move(pointer); });
    ground_.PointerReleased([this](const auto&, const auto& pointer) {
        release(true);
        ground_.ReleasePointerCapture(pointer.Pointer());
    });
    ground_.PointerCaptureLost([this](const auto&, const auto&) { release(false); });
    ground_.PointerExited([this](const auto&, const auto&) {
        showBrush(std::nullopt);
        if (!cropDrag_ && !model_.isDragging()) {
            controls::showCropCursor(std::nullopt);
        }
    });
}

// The line around it is for people who go through the window with the keyboard. Nobody else needs it.
void PictureView::focus() const {
    const auto before = xaml::Input::FocusManager::GetFocusedElement(whole_.XamlRoot()).try_as<xaml::Controls::Control>();
    const bool usesKeys = before && before.FocusState() == xaml::FocusState::Keyboard;
    whole_.Focus(usesKeys ? xaml::FocusState::Keyboard : xaml::FocusState::Pointer);
}

void PictureView::fit(look::Color accent) {
    accent_ = accent;
    if (place_ && room_.ActualWidth() <= 0) {
        return;  // minimized
    }
    place_.reset();
    refresh();
}

// ---- What shows ----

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
    showCropFrame();
    showStroke();
    showHiding();
    if (model_.mode() != Mode::Freezing) {
        showBrush(std::nullopt);
    }
    if (const std::wstring now = name(); AutomationProperties::GetName(whole_) != now) {
        AutomationProperties::SetName(whole_, now);
    }
}

std::wstring PictureView::name() const {
    if (model_.mode() == Mode::Cropping) {
        const Area& frame = model_.cropFrame();
        return text(Text::CropAreaPlace, {std::to_wstring(frame.width()), std::to_wstring(frame.height()),
                                          std::to_wstring(frame.left), std::to_wstring(frame.top)});
    }
    const auto& frames = model_.clip().frames;
    return frameName(model_.current(), frames.size(), frames[model_.current()].delay, decimalPoint());
}

void PictureView::placePicture() { placeAt(image_, place_->box()); }

void PictureView::showLatest() {
    const PictureMaker::Picture latest = maker_.latest();
    if (!latest || latest == shown_ || !place_) {
        return;
    }
    shown_ = latest;
    controls::copyInto(bitmap_, *latest);
    if (image_.Source() != bitmap_) {
        image_.Source(bitmap_);
    }
    placePicture();
}

void PictureView::showCropFrame() {
    if (model_.mode() == Mode::Cropping) {
        isCropping_ = true;
        cropFrame_.show(rectOf(place_->box()), rectOf(place_->ofRecorded(model_.cropFrame())));
    } else if (std::exchange(isCropping_, false)) {
        cropDrag_.reset();
        cropFrame_.hide();
        controls::showCropCursor(std::nullopt);
    }
}

// The mask itself is as exact as the picture. This line shows the same while the brush moves.
void PictureView::showStroke() {
    if (!model_.stroke()) {
        stroke_.Points().Clear();
    }
    stroke_.StrokeThickness(model_.brushSize() * place_->scale());
}

// What is about to be hidden. The arrow comes back with the end of the mode, wherever the pointer is.
void PictureView::showHiding() {
    const std::optional<Area> area = model_.hiding();
    hiding_.Visibility(visibleIf(area.has_value()));
    if (area) {
        const auto lines = place_->linesAround(*area);
        for (std::uint32_t i = 0; i < lines.size(); ++i) {
            const auto line = hiding_.Children().GetAt(i).as<xaml::Shapes::Rectangle>();
            placeAt(line, lines[i].box);
            line.StrokeThickness(lines[i].thickness);
        }
    }
    if (std::exchange(isBlurring_, model_.mode() == Mode::Blurring) && !isBlurring_) {
        controls::showCropCursor(std::nullopt);
    }
}

void PictureView::showBrush(std::optional<Point> at) {
    double size = model_.brushSize() * (place_ ? place_->scale() : 1);
    for (const auto& edge : brush_) {
        edge.Visibility(visibleIf(at.has_value()));
        if (at) {
            placeAt(edge, {.left = at->X - size / 2, .top = at->Y - size / 2, .width = size, .height = size});
        }
        size += 2;  // one around the other, so that one of them shows on any picture
    }
}

// ---- What the person does with the mouse, a finger or a pen ----

std::optional<CropGrip> PictureView::gripUnder(Point at, bool isFinger) const {
    const Box frame = place_->ofRecorded(model_.cropFrame());
    const auto whole = [](double place) { return static_cast<int>(std::lround(place)); };
    return gripAt({whole(frame.left), whole(frame.top), whole(frame.left + frame.width), whole(frame.top + frame.height)},
                  {whole(at.X), whole(at.Y)}, isFinger ? TouchReach : MouseReach);
}

void PictureView::press(const xaml::Input::PointerRoutedEventArgs& pointer) {
    whole_.Focus(xaml::FocusState::Pointer);
    pointer.Handled(true);  // or whatever is around it would want the focus too
    const auto point = pointer.GetCurrentPoint(room_);
    if (!place_ || point.Properties().IsRightButtonPressed() || point.Properties().IsMiddleButtonPressed()) {
        return;
    }
    const Point at = point.Position();
    if (model_.mode() == Mode::Cropping) {
        if (const auto grip = gripUnder(at, isFinger(pointer))) {
            cropDrag_ = {.from = model_.cropFrame(), .grip = *grip, .start = place_->toRecorded(at.X, at.Y)};
            ground_.CapturePointer(pointer.Pointer());
        }
    } else if (model_.mode() == Mode::Freezing) {
        model_.beginStroke(place_->toRecorded(at.X, at.Y));
        stroke_.Points().Clear();
        stroke_.Points().Append(at);
        stroke_.Points().Append({at.X + 0.01F, at.Y});  // a line without length wouldn't show
        ground_.CapturePointer(pointer.Pointer());
    } else if (model_.mode() == Mode::Blurring) {
        model_.beginStroke(place_->toRecorded(at.X, at.Y));
        ground_.CapturePointer(pointer.Pointer());
    }
}

void PictureView::move(const xaml::Input::PointerRoutedEventArgs& pointer) {
    if (!place_) {
        return;
    }
    const Point at = pointer.GetCurrentPoint(room_).Position();
    if (model_.stroke()) {
        // Everywhere the brush has been since, or a quick one would leave corners.
        const auto points = pointer.GetIntermediatePoints(room_);
        for (std::uint32_t i = points.Size(); i-- > 0;) {
            const Point each = points.GetAt(i).Position();
            model_.moveStroke(place_->toRecorded(each.X, each.Y));
            stroke_.Points().Append(each);
        }
    }
    if (cropDrag_) {
        const Mask::Point now = place_->toRecorded(at.X, at.Y);
        const Area before = model_.cropFrame();
        model_.dragCrop(cropDrag_->from, cropDrag_->grip, static_cast<int>(std::lround(now.x - cropDrag_->start.x)),
                        static_cast<int>(std::lround(now.y - cropDrag_->start.y)));
        if (model_.cropFrame() != before) {
            change_([] {});
        }
    } else if (model_.mode() == Mode::Cropping) {
        controls::showCropCursor(gripUnder(at, isFinger(pointer)));
    } else if (model_.mode() == Mode::Freezing) {
        showBrush(at);
    } else if (model_.mode() == Mode::Blurring) {
        controls::showCross(accent_);
        if (model_.isDragging()) {
            model_.moveStroke(place_->toRecorded(at.X, at.Y));
            showHiding();
        }
    }
}

void PictureView::release(bool counts) {
    cropDrag_.reset();
    if (model_.isDragging()) {
        std::random_device chance;
        change_([&] { model_.endStroke(counts, std::uint64_t{chance()} << 32 | chance()); });
    }
}

}  // namespace snip::recorder::editor

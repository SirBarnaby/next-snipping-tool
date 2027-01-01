#include "editing/window/PictureRoom.h"

#include "controls/ArrowKeys.h"
#include "editing/Magnified.h"
#include "marks/MarkName.h"
#include "recorder/Color.h"
#include "text/Text.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>
#include <vector>

namespace snip::editing {
namespace {

using recorder::asRect;
using recorder::loadColor;
using winrt::Windows::Foundation::Rect;
using winrt::Windows::System::VirtualKey;
using winrt::Windows::System::VirtualKeyModifiers;

constexpr double WheelStep = 48;  // for one click of the wheel
// How far from an edge it can still be taken hold of. A finger isn't as exact as a mouse.
constexpr int MouseReach = 10;
constexpr int TouchReach = 22;
constexpr int MarkReach = 6;  // of a mouse, since marks can lie close to each other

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
    xaml::Controls::UserControl control = winrt::make<PictureControl>();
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

void placeAt(const xaml::FrameworkElement& element, const Box& box) {
    controls::place(element, box.left, box.top, std::max(box.width, 0.0), std::max(box.height, 0.0));
}

bool isHeld(const xaml::Input::PointerRoutedEventArgs& pointer, VirtualKeyModifiers key) { return (pointer.KeyModifiers() & key) == key; }

PictureRoom::PictureRoom(const xaml::FrameworkElement& window, Model& model, Doors doors)
    : model_(model),
      doors_(std::move(doors)),
      whole_(nullptr),
      ground_(part<xaml::Controls::Grid>(window, L"Ground")),
      room_(part<xaml::Controls::Canvas>(window, L"Room")),
      image_(part<xaml::Controls::Image>(window, L"Shown")),
      brush_{part<xaml::Shapes::Ellipse>(window, L"BrushEdge"), part<xaml::Shapes::Ellipse>(window, L"BrushOuterEdge")},
      layer_(part<xaml::Controls::Canvas>(window, L"Marks"),
             {.changed = [this] { doors_.typed(); },
              .ended = [this] { doors_.later([this] { endWriting(); focus(); }); },
              .left = [this] { whole_.Focus(xaml::FocusState::Pointer); }}),
      cropFrame_(part<xaml::Controls::Canvas>(window, L"CropFrame")),
      around_(room_.Margin().Left) {
    whole_ = putIntoControl(part<xaml::Controls::Border>(window, L"PicturePlace"));
    // The keys are for what is in the picture from the start. Before this moment nothing can take the focus.
    whole_.Loaded([this](const auto&, const auto&) { focus(); });
    room_.SizeChanged([this](const auto&, const auto&) { fit(accent_); });
    // A picture that is larger than its room goes on up to the edge, and no further.
    ground_.SizeChanged([this](const auto&, const xaml::SizeChangedEventArgs& change) {
        xaml::Media::RectangleGeometry edge;
        edge.Rect({0, 0, change.NewSize().Width, change.NewSize().Height});
        ground_.Clip(edge);
    });
    bindPointer();
}

void PictureRoom::bindPointer() {
    ground_.PointerPressed([this](const auto&, const auto& pointer) { press(pointer); });
    ground_.PointerMoved([this](const auto&, const auto& pointer) { hear(pointer); });
    ground_.PointerWheelChanged([this](const auto&, const auto& pointer) { turnWheel(pointer); });
    ground_.PointerReleased([this](const auto&, const auto& pointer) {
        if (isHeldBy(pointer)) {
            release(true);
            ground_.ReleasePointerCapture(pointer.Pointer());
        }
    });
    ground_.PointerCaptureLost([this](const auto&, const auto& pointer) {
        if (isHeldBy(pointer)) {
            release(false);
        }
    });
    ground_.PointerExited([this](const auto&, const auto&) {
        showBrush(std::nullopt);
        showPointed(std::nullopt);
        if (!isBusy()) {
            controls::showCropCursor(std::nullopt);
        }
    });
    ground_.DoubleTapped([this](const auto&, const xaml::Input::DoubleTappedRoutedEventArgs& tap) {
        const Point at = tap.GetPosition(room_);
        if (place_ && model_.tool() == Tool::Select && model_.isMarking() && !layer_.isInWriting(at)) {
            const Spot recorded = place_->toRecorded(at.X, at.Y);
            doors_.change([&] { (void)model_.hand().write(recorded.x, recorded.y, markReach(false)); });
        }
    });
    whole_.ContextRequested([this](const auto&, const xaml::Input::ContextRequestedEventArgs& request) {
        Point at{};
        const bool isPointer = request.TryGetPosition(room_, at);
        request.Handled(true);
        openMenu(isPointer ? std::optional(at) : std::nullopt);
    });
}

void PictureRoom::openMenu(std::optional<Point> at) {
    if (isBusy()) {
        return;
    }
    endWriting();
    if (at) {
        chooseUnder(*at);
    }
    const Point middle{static_cast<float>(room_.ActualWidth() / 2), static_cast<float>(room_.ActualHeight() / 2)};
    doors_.menu(room_.TransformToVisual(nullptr).TransformPoint(at.value_or(middle)));
}

// The line around it is for people who go through the window with the keyboard. Nobody else needs it.
void PictureRoom::focus() const {
    if (layer_.isWriting()) {
        layer_.focus();
        return;
    }
    const auto before = xaml::Input::FocusManager::GetFocusedElement(whole_.XamlRoot()).try_as<xaml::Controls::Control>();
    const bool usesKeys = before && before.FocusState() == xaml::FocusState::Keyboard;
    whole_.Focus(usesKeys ? xaml::FocusState::Keyboard : xaml::FocusState::Pointer);
}

bool PictureRoom::hasFocus() const { return whole_.FocusState() != xaml::FocusState::Unfocused; }

void PictureRoom::fit(look::Color accent) {
    accent_ = accent;
    if (place_ && room_.ActualWidth() <= 0) {
        return;  // minimized
    }
    place_.reset();
    refresh();
    doors_.looked();
}

// The room gets another size then, and with it the picture.
void PictureRoom::setAround(double around) {
    if (around != around_) {
        around_ = around;
        room_.Margin({around, around, around, around});
    }
}

void PictureRoom::show(const Zoom& zoom) {
    if (zoom == zoom_) {
        return;
    }
    zoom_ = zoom;
    fit(accent_);
}

void PictureRoom::zoomTo(std::uint32_t percent) {
    if (percent == Zoom::Fit) {
        show({});
    } else if (place_) {
        show(place_->zoomedAt(room_.ActualWidth() / 2, room_.ActualHeight() / 2, percent));
    }
}

void PictureRoom::zoomBy(bool isLarger) {
    if (place_) {
        zoomTo(place_->nextPercent(isLarger));
    }
}

bool PictureRoom::move(double right, double down) {
    if (!place_ || place_->hasRoom()) {
        return false;
    }
    show(place_->moved(right, down));
    return true;
}

// ---- What shows ----

void PictureRoom::refresh() {
    const Framing now = model_.shownFraming();
    if (!place_ || now != placed_) {
        const double scale = room_.XamlRoot() ? room_.XamlRoot().RasterizationScale() : 1.0;
        place_.emplace(now, room_.ActualWidth(), room_.ActualHeight(), 1 / scale, zoom_);
        placed_ = now;
    }
    makePicture();
    showCropFrame();
    showTool();
    showMarks();
    if (brushSize() <= 0) {
        showBrush(std::nullopt);
    }
    if (const Tool tool = model_.tool(); std::exchange(tool_, tool) != tool) {
        controls::showCropCursor(std::nullopt);  // the arrow, wherever the pointer is
    }
    if (const std::wstring words = name(); AutomationProperties::GetName(whole_) != words) {
        AutomationProperties::SetName(whole_, words);
    }
}

std::wstring PictureRoom::name() const {
    if (model_.tool() == Tool::Crop) {
        const Area& frame = model_.cropFrame();
        return text(Text::CropAreaPlace, {std::to_wstring(frame.width()), std::to_wstring(frame.height()),
                                          std::to_wstring(frame.left), std::to_wstring(frame.top)});
    }
    const marks::Marks chosen = model_.hand().chosenMarks();
    return chosen.size() == 1 ? marks::nameOf(chosen.front()) : pictureName();
}

void PictureRoom::take(std::shared_ptr<const Image> picture) {
    shown_ = std::move(picture);
    draw();
    showMarks();
}

// The old picture will do until the one of the right size is there.
void PictureRoom::draw() {
    const bool isRight = shown_->width() == place_->made().width && shown_->height() == place_->made().height;
    const std::uint32_t times = isRight ? place_->times() : 1;
    const PicturePlace::Part inView = place_->inView(around_);
    const Drawn now{.picture = shown_, .part = times > 1 ? inView.area : Area{}, .times = times};
    if (now != drawn_) {
        drawn_ = now;
        controls::copyInto(bitmap_, times > 1 ? magnified(*shown_, now.part, times) : *shown_);
        if (image_.Source() != bitmap_) {
            image_.Source(bitmap_);
        }
    }
    placeAt(image_, times > 1 ? inView.box : place_->box());
}

void PictureRoom::showCropFrame() {
    if (model_.tool() == Tool::Crop) {
        cropFrame_.show(rectOf(place_->box()), rectOf(place_->ofRecorded(model_.cropFrame())));
    } else if (tool_ == Tool::Crop) {  // until now
        cropDrag_.reset();
        cropFrame_.hide();
    }
}

// Those that are in the hand, and those that were until the picture has them.
void PictureRoom::showMarks() {
    const Box& box = place_->box();
    const Area& crop = placed_.crop;
    const double across = box.width / crop.width();
    const double down = box.height / crop.height();
    layer_.fit({.left = box.left - crop.left * across, .top = box.top - crop.top * down, .across = across, .down = down});
    const marks::MarkHand& hand = model_.hand();
    if (!hand.held().empty()) {
        marks::Marks over;
        std::ranges::remove_copy_if(hand.held(), std::back_inserter(over), [this](const marks::Mark& mark) { return isInPicture(mark); });
        layer_.show(over);
    } else if (hasAllMarks()) {
        layer_.show({});
    }
    layer_.write(hand.writing());
    const bool isMaking = hand.isBusy() && hand.chosen().empty();
    const bool showsThem = model_.isMarking() || hand.tool() != marks::Tool::Choose || !hand.chosen().empty();
    if (hand.writing() || isMaking || !showsChosen() || !showsThem) {
        layer_.showChosen({});
    } else {
        layer_.showChosen(hand.held().empty() ? hand.chosenMarks() : hand.held());
    }
}

void PictureRoom::endWriting() {
    if (model_.hand().writing()) {
        doors_.change([this] { model_.hand().endWriting(layer_.written()); });
    }
}

void PictureRoom::showBrush(std::optional<Point> at) {
    double size = brushSize();
    for (const auto& edge : brush_) {
        edge.Visibility(visibleIf(at.has_value()));
        if (at) {
            placeAt(edge, {.left = at->X - size / 2, .top = at->Y - size / 2, .width = size, .height = size});
        }
        size += 2;  // one around the other, so that one of them shows on any picture
    }
}

void PictureRoom::showCursor(Point at, bool isFinger) {
    using winrt::Windows::UI::Core::CoreCursorType;
    if (move_ || model_.tool() == Tool::Hand) {
        controls::showCursor(CoreCursorType::SizeAll);
    } else if (brushSize() > 0) {
        showBrush(at);
    } else if (model_.tool() == Tool::Crop) {
        controls::showCropCursor(gripUnder(at, isFinger));
    } else if (model_.tool() == Tool::Zoom) {
        controls::showCursor(CoreCursorType::Cross);
    } else {
        showMarkCursor(at, isFinger);
    }
}

void PictureRoom::showMarkCursor(Point at, bool isFinger) {
    using winrt::Windows::UI::Core::CoreCursorType;
    const Spot recorded = place_->toRecorded(at.X, at.Y);
    if (model_.hand().isBusy()) {
        return;  // it stays what it was when the button went down
    }
    const auto grip = model_.isMarking() ? model_.hand().gripAt(recorded.x, recorded.y, markReach(isFinger)) : std::nullopt;
    const auto whole = [](double place) { return static_cast<int>(std::lround(place)); };
    const bool isBeside = !asRect(placed_.crop).contains({whole(recorded.x), whole(recorded.y)});
    // A click on words is for writing in them.
    if (grip && !(model_.tool() == Tool::Words && grip == marks::Grip::Whole)) {
        marks::showGripCursor(*grip);
    } else if (model_.tool() == Tool::Select || (model_.tool() == Tool::Words && isBeside)) {
        controls::showCropCursor(std::nullopt);
    } else if (model_.tool() == Tool::Words) {
        controls::showCursor(CoreCursorType::IBeam);
    } else {
        controls::showCross(accent_);
    }
}

std::optional<PictureRoom::Pointed> PictureRoom::under(Point at) const {
    if (!place_ || !shown_ || isOutdated()) {
        return std::nullopt;
    }
    const Box& box = place_->box();
    const double across = (at.X - box.left) / box.width;
    const double along = (at.Y - box.top) / box.height;
    if (across < 0 || across >= 1 || along < 0 || along >= 1) {
        return std::nullopt;
    }
    const auto place = [](double share, std::uint32_t length) { return static_cast<std::uint32_t>(share * length); };
    const std::uint32_t x = place(across, shown_->width());
    const auto row = shown_->row(place(along, shown_->height()));
    return Pointed{.x = place(across, placed_.width()), .y = place(along, placed_.height()), .color = loadColor(&row[x * Image::BytesPerPixel])};
}

void PictureRoom::showPointed(std::optional<Point> at) {
    const std::optional<Pointed> now = at ? under(*at) : std::nullopt;
    if (now != pointed_) {
        pointed_ = now;
        doors_.looked();
    }
}

// ---- What the person does with the mouse, a finger or a pen ----

bool PictureRoom::isBusy() const { return move_ || cropDrag_ || isUsingTool() || model_.hand().isBusy(); }

std::optional<CropGrip> PictureRoom::gripUnder(Point at, bool isFinger) const {
    const Box frame = place_->ofRecorded(model_.cropFrame());
    const auto whole = [](double place) { return static_cast<int>(std::lround(place)); };
    return gripAt({whole(frame.left), whole(frame.top), whole(frame.left + frame.width), whole(frame.top + frame.height)},
                  controls::toPoint(at), isFinger ? TouchReach : MouseReach);
}

void PictureRoom::press(const PointerEvent& pointer) {
    whole_.Focus(xaml::FocusState::Pointer);
    pointer.Handled(true);  // or whatever is around it would want the focus too
    const auto point = pointer.GetCurrentPoint(room_);
    if (!place_ || point.Properties().IsRightButtonPressed() || isBusy()) {
        return;
    }
    const Point at = point.Position();
    if (point.Properties().IsMiddleButtonPressed() || model_.tool() == Tool::Hand) {
        if (!place_->hasRoom()) {
            move_.emplace(Move{.from = *place_, .start = at});
            hold(pointer);
            showCursor(at, false);
        }
        return;
    }
    if (isForTool(pointer)) {
        if (useTool(at, pointer)) {
            hold(pointer);
        }
    } else if (model_.isMarking()) {
        pressMarks(pointer);
    } else {
        pressTool(at, pointer);
    }
}

// A palm that touches the screen beside the pen would bend the line, and end it.
void PictureRoom::hold(const PointerEvent& pointer) {
    heldBy_ = pointer.Pointer().PointerId();
    ground_.CapturePointer(pointer.Pointer());
}

void PictureRoom::pressTool(Point at, const PointerEvent& pointer) {
    switch (model_.tool()) {
        case Tool::Zoom: show(place_->zoomedAt(at.X, at.Y, place_->nextPercent(!isHeld(pointer, VirtualKeyModifiers::Shift)))); return;
        case Tool::PickColor:
            if (const std::optional<Pointed> there = under(at)) {
                doors_.picked(there->color);
            }
            return;
        case Tool::Crop:
            if (const auto grip = gripUnder(at, isFinger(pointer))) {
                cropDrag_ = {.from = model_.cropFrame(), .grip = *grip, .start = place_->toRecorded(at.X, at.Y)};
                hold(pointer);
            }
            return;
        default:
            if (useTool(at, pointer)) {
                hold(pointer);
            }
    }
}

// ---- Marks ----

marks::InkSpot PictureRoom::spotOf(const winrt::Windows::UI::Input::PointerPoint& point) const {
    const Spot at = place_->toRecorded(point.Position().X, point.Position().Y);
    const auto properties = point.Properties();
    return {.x = static_cast<float>(at.x),
            .y = static_cast<float>(at.y),
            .pressure = properties.Pressure(),
            .tiltX = properties.XTilt(),
            .tiltY = properties.YTilt(),
            .time = point.Timestamp()};
}

double PictureRoom::markReach(bool isFinger) const { return (isFinger ? TouchReach : MarkReach) / place_->scale(); }

void PictureRoom::pressMarks(const PointerEvent& pointer) {
    const bool wasWriting = model_.hand().writing() != nullptr;
    endWriting();
    const auto spot = spotOf(pointer.GetCurrentPoint(room_));
    const double reach = markReach(isFinger(pointer));
    // Beside the words it only ends them, or the next click would always begin new ones.
    if (wasWriting && !model_.hand().gripAt(spot.x, spot.y, reach)) {
        return;
    }
    const bool extends = model_.tool() == Tool::Select && (isHeld(pointer, VirtualKeyModifiers::Shift) || isHeld(pointer, VirtualKeyModifiers::Control));
    hold(pointer);
    doors_.change([&] { model_.pressMarks(spot, 1 / place_->scale(), reach, extends); });
}

void PictureRoom::dragMarks(const PointerEvent& pointer) {
    marks::MarkHand& hand = model_.hand();
    const bool isEven = isHeld(pointer, VirtualKeyModifiers::Shift);
    const bool heldAny = !hand.held().empty();
    const auto points = pointer.GetIntermediatePoints(room_);
    const bool isByHand = hand.tool() == marks::Tool::Pen || hand.tool() == marks::Tool::Highlighter;
    // Of a line by hand every place counts, and of everything else only where the pointer is now. The newest comes first.
    std::vector<marks::InkSpot> spots;
    for (std::uint32_t i = isByHand && !isEven ? points.Size() : std::min(points.Size(), 1u); i-- > 0;) {
        spots.push_back(spotOf(points.GetAt(i)));
    }
    if (spots.empty()) {
        return;
    }
    hand.move(spots, isEven);
    if (hand.held().empty() == heldAny || std::ranges::any_of(hand.held(), [this](const marks::Mark& mark) { return isInPicture(mark); })) {
        refresh();  // the picture has to lose what is in the hand, or to show it
    } else {
        showMarks();
    }
}

// What the menu will be about.
void PictureRoom::chooseUnder(Point at) {
    if (!place_ || !model_.isMarking()) {
        return;
    }
    const Spot recorded = place_->toRecorded(at.X, at.Y);
    doors_.change([&] { model_.chooseMarkAt(recorded.x, recorded.y, markReach(false)); });
}

void PictureRoom::hear(const PointerEvent& pointer) {
    if (!place_ || (isBusy() && !isHeldBy(pointer))) {
        return;
    }
    const Point at = pointer.GetCurrentPoint(room_).Position();
    if (layer_.isInWriting(at) && !model_.hand().isBusy()) {
        return;  // the box has a pointer of its own
    }
    drag(at, pointer);
    showPointed(at);
    showCursor(at, isFinger(pointer));
}

void PictureRoom::drag(Point at, const PointerEvent& pointer) {
    if (move_) {
        show(move_->from.moved(at.X - move_->start.X, at.Y - move_->start.Y));
    } else if (cropDrag_) {
        dragCrop(at);
    } else if (model_.hand().isBusy()) {
        dragMarks(pointer);
    } else {
        moveTool(at, pointer);
    }
}

void PictureRoom::dragCrop(Point at) {
    const Spot now = place_->toRecorded(at.X, at.Y);
    const Area before = model_.cropFrame();
    model_.dragCrop(cropDrag_->from, cropDrag_->grip, static_cast<int>(std::lround(now.x - cropDrag_->start.x)),
                    static_cast<int>(std::lround(now.y - cropDrag_->start.y)));
    if (model_.cropFrame() != before) {
        doors_.change([] {});
    }
}

void PictureRoom::turnWheel(const PointerEvent& pointer) {
    const auto point = pointer.GetCurrentPoint(room_);
    const int turned = point.Properties().MouseWheelDelta();
    if (!place_ || turned == 0 || isBusy()) {
        return;
    }
    pointer.Handled(true);
    if (isHeld(pointer, VirtualKeyModifiers::Control)) {
        show(place_->zoomedAt(point.Position().X, point.Position().Y, place_->nextPercent(turned > 0)));
    } else {
        const double by = turned * WheelStep / WHEEL_DELTA;
        const bool isAcross = point.Properties().IsHorizontalMouseWheel();
        const bool isMeantAcross = isAcross || isHeld(pointer, VirtualKeyModifiers::Shift);
        (void)move(isMeantAcross ? (isAcross ? -by : by) : 0, isMeantAcross ? 0 : by);
    }
    showPointed(point.Position());
}

void PictureRoom::release(bool counts) {
    heldBy_.reset();
    cropDrag_.reset();
    move_.reset();
    if (model_.hand().isBusy()) {
        doors_.change([&] { model_.hand().release(counts); });
    }
    if (isUsingTool()) {
        endTool(counts);
    }
}

// ---- Keys ----

bool PictureRoom::pressToZoom(VirtualKey key) {
    switch (static_cast<int>(key)) {
        case '0':
        case VK_NUMPAD0: zoomTo(Zoom::Fit); return true;
        case '1':
        case VK_NUMPAD1: zoomTo(100); return true;
        case VK_OEM_PLUS:
        case VK_ADD: zoomBy(true); return true;
        case VK_OEM_MINUS:
        case VK_SUBTRACT: zoomBy(false); return true;
        default: return false;
    }
}

// While the picture has the focus. Tab goes from one to the next, and after the last one on as usual.
bool PictureRoom::pressForMarks(VirtualKey key, bool shift) {
    marks::MarkHand& hand = model_.hand();
    if (hand.writing() && key != VirtualKey::Escape) {
        // Only the box has lost the keys, and nobody means the marks or the frames with them.
        return key == VirtualKey::Delete || (hasFocus() && (key == VirtualKey::Enter || controls::isArrow(key)));
    }
    if (key == VirtualKey::Escape && (hand.isBusy() || !hand.chosen().empty())) {
        doors_.change([&] { hand.isBusy() ? hand.release(false) : hand.letGo(); });
        return true;
    }
    if (!model_.isMarking() || !hasFocus() || hand.isBusy()) {
        return false;
    }
    if (key == VirtualKey::Tab) {
        bool isThere = false;
        doors_.change([&] { isThere = model_.chooseNextMark(!shift); });
        return isThere;
    }
    if (hand.chosen().empty()) {
        return false;
    }
    if (key == VirtualKey::Enter) {
        doors_.change([&] { hand.writeInChosen(); });
        return hand.writing() != nullptr;
    }
    if (!controls::isArrow(key)) {
        return false;
    }
    const auto [right, down] = controls::directionOf(key);
    const int by = shift ? marks::FarNudge : 1;
    doors_.change([&] { hand.nudge(right * by, down * by); });
    return true;
}

}  // namespace snip::editing

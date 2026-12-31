#include "recorder/editor/window/PictureView.h"

#include "recorder/DecimalPoint.h"
#include "recorder/editor/EditorWords.h"
#include "recorder/editor/Magnified.h"
#include "text/Text.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <memory>
#include <random>
#include <utility>
#include <vector>

namespace snip::recorder::editor {
namespace {

using winrt::Windows::Foundation::Rect;

constexpr std::size_t PicturesKept = 2;
constexpr double Around = 16;  // the picture, see Markup.h
constexpr double WheelStep = 48;  // for one click of the wheel
// How far from an edge it can still be taken hold of. A finger isn't as exact as a mouse.
constexpr int MouseReach = 10;
constexpr int TouchReach = 22;
constexpr int MarkReach = 6;  // of a mouse, since marks can lie close to each other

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

// The usual pointer for a grip is the one for the same place of the crop frame.
void showGripCursor(marks::Grip grip) {
    using marks::Grip;
    switch (grip) {
        case Grip::Left: controls::showCropCursor(CropGrip::Left); break;
        case Grip::Right: controls::showCropCursor(CropGrip::Right); break;
        case Grip::Top: controls::showCropCursor(CropGrip::Top); break;
        case Grip::Bottom: controls::showCropCursor(CropGrip::Bottom); break;
        case Grip::TopLeft: controls::showCropCursor(CropGrip::TopLeft); break;
        case Grip::TopRight: controls::showCropCursor(CropGrip::TopRight); break;
        case Grip::BottomLeft: controls::showCropCursor(CropGrip::BottomLeft); break;
        case Grip::BottomRight: controls::showCropCursor(CropGrip::BottomRight); break;
        default: controls::showCropCursor(CropGrip::Whole); break;
    }
}

bool isHeld(winrt::Windows::System::VirtualKeyModifiers keys, winrt::Windows::System::VirtualKeyModifiers key) { return (keys & key) == key; }

// They show by themselves, see MarkLayer.
ClipFrame withoutHeld(ClipFrame frame, const marks::MarkHand& hand) {
    std::vector<marks::MarkId> held;
    std::ranges::transform(hand.held(), std::back_inserter(held), &marks::Mark::id);
    if (hand.writing()) {
        held.push_back(hand.writing()->id);
    }
    const auto isHere = [&](marks::MarkId id) { return std::ranges::find(held, id) != held.end(); };
    if (frame.marks && std::ranges::any_of(*frame.marks, isHere)) {
        std::vector<marks::MarkId> others;
        std::ranges::remove_copy_if(*frame.marks, std::back_inserter(others), isHere);
        frame.marks = std::make_shared<const std::vector<marks::MarkId>>(std::move(others));
    }
    return frame;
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

PictureView::PictureView(const xaml::FrameworkElement& window, EditorModel& model, Doors doors)
    : model_(model),
      doors_(std::move(doors)),
      whole_(nullptr),
      ground_(part<xaml::Controls::Grid>(window, L"Ground")),
      room_(part<xaml::Controls::Canvas>(window, L"Room")),
      image_(part<xaml::Controls::Image>(window, L"Shown")),
      stroke_(part<xaml::Shapes::Polyline>(window, L"Stroke")),
      hiding_(part<xaml::Controls::Canvas>(window, L"Hiding")),
      brush_{part<xaml::Shapes::Ellipse>(window, L"BrushEdge"), part<xaml::Shapes::Ellipse>(window, L"BrushOuterEdge")},
      layer_(part<xaml::Controls::Canvas>(window, L"Marks"),
             {.changed = [this] { doors_.typed(); },
              .ended = [this] { doors_.later([this] { endWriting(); focus(); }); },
              .left = [this] { whole_.Focus(xaml::FocusState::Pointer); }}),
      cropFrame_(part<xaml::Controls::Canvas>(window, L"CropFrame")),
      maker_(PicturesKept, [this, later = doors_.later] { later([this] { showLatest(); }); }) {
    whole_ = putIntoControl(part<xaml::Controls::Border>(window, L"PicturePlace"));
    // The keys are for the frames from the start. Before this moment nothing can take the focus.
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

void PictureView::bindPointer() {
    ground_.PointerPressed([this](const auto&, const auto& pointer) { press(pointer); });
    ground_.PointerMoved([this](const auto&, const auto& pointer) { hear(pointer); });
    ground_.PointerWheelChanged([this](const auto&, const auto& pointer) { turnWheel(pointer); });
    ground_.PointerReleased([this](const auto&, const auto& pointer) {
        release(true);
        ground_.ReleasePointerCapture(pointer.Pointer());
    });
    ground_.PointerCaptureLost([this](const auto&, const auto&) { release(false); });
    ground_.PointerExited([this](const auto&, const auto&) {
        showBrush(std::nullopt);
        showPointed(std::nullopt);
        if (!cropDrag_ && !move_ && !model_.isDragging() && !model_.marks().hand().isBusy()) {
            controls::showCropCursor(std::nullopt);
        }
    });
    ground_.DoubleTapped([this](const auto&, const xaml::Input::DoubleTappedRoutedEventArgs& tap) {
        const Point at = tap.GetPosition(room_);
        if (place_ && model_.tool() == Tool::Select && model_.isMarking() && !layer_.isInWriting(at)) {
            const Mask::Point recorded = place_->toRecorded(at.X, at.Y);
            doors_.change([&] { (void)model_.marks().hand().write(recorded.x, recorded.y, markReach(false)); });
        }
    });
    whole_.ContextRequested([this](const auto&, const xaml::Input::ContextRequestedEventArgs& request) {
        Point at{static_cast<float>(ground_.ActualWidth() / 2), static_cast<float>(ground_.ActualHeight() / 2)};  // with a key
        const bool isPointer = request.TryGetPosition(ground_, at);
        request.Handled(true);
        if (!model_.isDragging() && !cropDrag_ && !model_.marks().hand().isBusy()) {
            endWriting();
            if (isPointer) {
                chooseUnder(ground_.TransformToVisual(room_).TransformPoint(at));
            }
            doors_.menu(ground_.TransformToVisual(nullptr).TransformPoint(at));
        }
    });
}

// The line around it is for people who go through the window with the keyboard. Nobody else needs it.
void PictureView::focus() const {
    if (layer_.isWriting()) {
        layer_.focus();
        return;
    }
    const auto before = xaml::Input::FocusManager::GetFocusedElement(whole_.XamlRoot()).try_as<xaml::Controls::Control>();
    const bool usesKeys = before && before.FocusState() == xaml::FocusState::Keyboard;
    whole_.Focus(usesKeys ? xaml::FocusState::Keyboard : xaml::FocusState::Pointer);
}

bool PictureView::hasFocus() const { return whole_.FocusState() != xaml::FocusState::Unfocused; }

void PictureView::fit(look::Color accent) {
    accent_ = accent;
    if (place_ && room_.ActualWidth() <= 0) {
        return;  // minimized
    }
    place_.reset();
    refresh();
    doors_.looked();
}

// ---- How large it shows ----

void PictureView::show(const Zoom& zoom) {
    if (zoom == zoom_) {
        return;
    }
    zoom_ = zoom;
    fit(accent_);
}

void PictureView::zoomTo(std::uint32_t percent) {
    if (percent == Zoom::Fit) {
        show({});
    } else if (place_) {
        show(place_->zoomedAt(room_.ActualWidth() / 2, room_.ActualHeight() / 2, percent));
    }
}

void PictureView::zoomBy(bool isLarger) {
    if (place_) {
        zoomTo(place_->nextPercent(isLarger));
    }
}

bool PictureView::move(double right, double down) {
    if (!place_ || place_->hasRoom()) {
        return false;
    }
    show(place_->moved(right, down));
    return true;
}

// ---- What shows ----

void PictureView::refresh() {
    const View view = model_.shownView();
    if (!place_ || view != placedView_) {
        const double scale = room_.XamlRoot() ? room_.XamlRoot().RasterizationScale() : 1.0;
        waits_ = waits_ || view.crop != placedView_.crop;
        place_.emplace(view, room_.ActualWidth(), room_.ActualHeight(), 1 / scale, zoom_);
        placedView_ = view;
    }
    const auto& frames = model_.clip().frames;
    const std::optional<std::size_t> before = model_.comparedWith();
    wanted_ = {.frame = withoutHeld(frames[model_.current()], model_.marks().hand()), .before = before ? std::optional(frames[*before]) : std::nullopt};
    maker_.want({.store = model_.clip().store,
                 .marks = model_.clip().marks,
                 .view = view,
                 .size = place_->made(),
                 .palette = before ? nullptr : palette()},
                {wanted_});
    showLatest();  // it may have been made before
    showCropFrame();
    showStroke();
    showHiding();
    showMarks();
    if (model_.tool() != Tool::Freeze) {
        showBrush(std::nullopt);
    }
    if (const Tool now = model_.tool(); std::exchange(tool_, now) != now) {
        controls::showCropCursor(std::nullopt);  // the arrow, wherever the pointer is
    }
    if (const std::wstring now = name(); AutomationProperties::GetName(whole_) != now) {
        AutomationProperties::SetName(whole_, now);
    }
}

// The colors that the GIF can have, unless they are close enough to those that were recorded.
std::shared_ptr<const gif::Palette> PictureView::palette() {
    const ColorChoice& colors = model_.clip().view.colors;
    if (colors.mode == ColorMode::EachFrame && colors.most == ColorChoice::MostColors) {
        return nullptr;
    }
    // One table for all frames is only known once all of them have been looked at.
    if (gif::needsAllColors(colors)) {
        const auto written = doors_.written();
        if (written && written->written.palette && written->clip.view.colors == colors) {
            return written->written.palette;
        }
    }
    if (!palette_ || paletteOf_ != colors) {
        palette_ = std::make_shared<const gif::Palette>(gif::paletteFor(colors));
        paletteOf_ = colors;
    }
    return palette_;
}

std::wstring PictureView::name() const {
    if (model_.tool() == Tool::Crop) {
        const Area& frame = model_.cropFrame();
        return text(Text::CropAreaPlace, {std::to_wstring(frame.width()), std::to_wstring(frame.height()),
                                          std::to_wstring(frame.left), std::to_wstring(frame.top)});
    }
    const marks::Marks chosen = model_.marks().hand().chosenMarks();
    if (chosen.size() == 1) {
        return markName(chosen.front(), model_.look(MarkDesk::toolOf(marks::toolOf(chosen.front()))).words);
    }
    const auto& frames = model_.clip().frames;
    return frameName(model_.current(), frames.size(), frames[model_.current()].delay, decimalPoint());
}

void PictureView::showLatest() {
    const PictureMaker::Picture latest = maker_.latest();
    if (!latest || !place_ || (latest == shown_ && waits_)) {
        return;
    }
    waits_ = false;
    shown_ = latest;
    draw();
    showMarks();
}

// The old picture will do until the one of the right size is there.
void PictureView::draw() {
    const bool isRight = shown_->width() == place_->made().width && shown_->height() == place_->made().height;
    const std::uint32_t times = isRight ? place_->times() : 1;
    const PicturePlace::Part inView = place_->inView(Around);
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

void PictureView::showCropFrame() {
    if (model_.tool() == Tool::Crop) {
        isCropping_ = true;
        cropFrame_.show(rectOf(place_->box()), rectOf(place_->ofRecorded(model_.cropFrame())));
    } else if (std::exchange(isCropping_, false)) {
        cropDrag_.reset();
        cropFrame_.hide();
    }
}

// The mask itself is as exact as the picture. This line shows the same while the brush moves.
void PictureView::showStroke() {
    if (!model_.stroke()) {
        stroke_.Points().Clear();
    }
    stroke_.StrokeThickness(model_.value(Setting::Brush).value_or(1) * place_->scale());
}

// What is about to be hidden.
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
}

// Those that are in the hand, and those that were until the picture has them.
void PictureView::showMarks() {
    const Box& box = place_->box();
    const Area& crop = placedView_.crop;
    const double across = box.width / crop.width();
    const double down = box.height / crop.height();
    layer_.fit({.left = box.left - crop.left * across, .top = box.top - crop.top * down, .across = across, .down = down});
    const marks::MarkHand& hand = model_.marks().hand();
    if (!hand.held().empty()) {
        layer_.show(hand.held());
    } else if (maker_.find(wanted_)) {
        layer_.show({});
    }
    layer_.write(hand.writing());
    const bool isMaking = hand.isBusy() && hand.chosen().empty();
    const bool showsThem = model_.isMarking() || hand.tool() != marks::Tool::Choose || !hand.chosen().empty();
    if (hand.writing() || isMaking || model_.isPlaying() || !showsThem) {
        layer_.showChosen({});
    } else {
        layer_.showChosen(hand.held().empty() ? hand.chosenMarks() : hand.held());
    }
}

void PictureView::endWriting() {
    if (model_.marks().hand().writing()) {
        doors_.change([this] { model_.marks().hand().endWriting(layer_.written()); });
    }
}

void PictureView::showBrush(std::optional<Point> at) {
    double size = model_.value(Setting::Brush).value_or(1) * (place_ ? place_->scale() : 1);
    for (const auto& edge : brush_) {
        edge.Visibility(visibleIf(at.has_value()));
        if (at) {
            placeAt(edge, {.left = at->X - size / 2, .top = at->Y - size / 2, .width = size, .height = size});
        }
        size += 2;  // one around the other, so that one of them shows on any picture
    }
}

void PictureView::showCursor(Point at, bool isFinger) {
    using winrt::Windows::UI::Core::CoreCursorType;
    if (move_) {
        controls::showCursor(CoreCursorType::SizeAll);
        return;
    }
    switch (model_.tool()) {
        case Tool::Hand: controls::showCursor(CoreCursorType::SizeAll); break;
        case Tool::Zoom: controls::showCursor(CoreCursorType::Cross); break;
        case Tool::PickColor:
        case Tool::Blur:
        case Tool::Fill: controls::showCross(accent_); break;
        case Tool::Crop: controls::showCropCursor(gripUnder(at, isFinger)); break;
        case Tool::Freeze: showBrush(at); break;
        default: showMarkCursor(at, isFinger); break;
    }
}

void PictureView::showMarkCursor(Point at, bool isFinger) {
    using winrt::Windows::UI::Core::CoreCursorType;
    const Mask::Point recorded = place_->toRecorded(at.X, at.Y);
    if (model_.marks().hand().isBusy()) {
        return;  // it stays what it was when the button went down
    }
    if (const auto grip = model_.isMarking() ? model_.marks().hand().gripAt(recorded.x, recorded.y, markReach(isFinger)) : std::nullopt) {
        showGripCursor(*grip);
    } else if (model_.tool() == Tool::Select) {
        controls::showCropCursor(std::nullopt);
    } else if (model_.tool() == Tool::Words) {
        controls::showCursor(CoreCursorType::IBeam);
    } else {
        controls::showCross(accent_);
    }
}

std::optional<PictureView::Pointed> PictureView::under(Point at) const {
    if (!place_ || !shown_ || waits_) {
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
    const auto channel = [&](std::size_t i) { return std::to_integer<int>(row[x * Image::BytesPerPixel + i]); };
    return Pointed{.x = place(across, placedView_.width()), .y = place(along, placedView_.height()), .color = makeRgb(channel(2), channel(1), channel(0))};
}

void PictureView::showPointed(std::optional<Point> at) {
    const std::optional<Pointed> now = at ? under(*at) : std::nullopt;
    if (now != pointed_) {
        pointed_ = now;
        doors_.looked();
    }
}

// ---- What the person does with the mouse, a finger or a pen ----

std::optional<CropGrip> PictureView::gripUnder(Point at, bool isFinger) const {
    const Box frame = place_->ofRecorded(model_.cropFrame());
    const auto whole = [](double place) { return static_cast<int>(std::lround(place)); };
    return gripAt({whole(frame.left), whole(frame.top), whole(frame.left + frame.width), whole(frame.top + frame.height)},
                  {whole(at.X), whole(at.Y)}, isFinger ? TouchReach : MouseReach);
}

void PictureView::press(const PointerEvent& pointer) {
    whole_.Focus(xaml::FocusState::Pointer);
    pointer.Handled(true);  // or whatever is around it would want the focus too
    const auto point = pointer.GetCurrentPoint(room_);
    if (!place_ || point.Properties().IsRightButtonPressed() || move_ || cropDrag_ || model_.isDragging() || model_.marks().hand().isBusy()) {
        return;
    }
    const Point at = point.Position();
    if (point.Properties().IsMiddleButtonPressed() || model_.tool() == Tool::Hand) {
        if (!place_->hasRoom()) {
            move_.emplace(Move{.from = *place_, .start = at});
            ground_.CapturePointer(pointer.Pointer());
            showCursor(at, false);
        }
        return;
    }
    if (model_.isMarking()) {
        pressMarks(pointer);
    } else {
        useTool(at, pointer);
    }
}

// ---- Marks ----

marks::InkSpot PictureView::spotOf(const winrt::Windows::UI::Input::PointerPoint& point) const {
    const Mask::Point at = place_->toRecorded(point.Position().X, point.Position().Y);
    const auto properties = point.Properties();
    return {.x = static_cast<float>(at.x),
            .y = static_cast<float>(at.y),
            .pressure = properties.Pressure(),
            .tiltX = properties.XTilt(),
            .tiltY = properties.YTilt(),
            .time = point.Timestamp()};
}

double PictureView::markReach(bool isFinger) const { return (isFinger ? TouchReach : MarkReach) / place_->scale(); }

void PictureView::pressMarks(const PointerEvent& pointer) {
    using winrt::Windows::System::VirtualKeyModifiers;
    const bool wasWriting = model_.marks().hand().writing() != nullptr;
    endWriting();
    const auto spot = spotOf(pointer.GetCurrentPoint(room_));
    const double reach = markReach(isFinger(pointer));
    // Beside the words it only ends them, or the next click would always begin new ones.
    if (wasWriting && !model_.marks().hand().gripAt(spot.x, spot.y, reach)) {
        return;
    }
    const auto keys = pointer.KeyModifiers();
    const bool extends = model_.tool() == Tool::Select && (isHeld(keys, VirtualKeyModifiers::Shift) || isHeld(keys, VirtualKeyModifiers::Control));
    ground_.CapturePointer(pointer.Pointer());
    doors_.change([&] { model_.pressMarks(spot, 1 / place_->scale(), reach, extends); });
}

void PictureView::dragMarks(const PointerEvent& pointer) {
    marks::MarkHand& hand = model_.marks().hand();
    const bool isEven = isHeld(pointer.KeyModifiers(), winrt::Windows::System::VirtualKeyModifiers::Shift);
    const bool heldAny = !hand.held().empty();
    const auto points = pointer.GetIntermediatePoints(room_);
    const bool isByHand = hand.tool() == marks::Tool::Pen || hand.tool() == marks::Tool::Highlighter;
    // Of a line by hand every place counts, and of everything else only where the pointer is now.
    for (std::uint32_t i = isByHand && !isEven ? points.Size() : std::min(points.Size(), 1u); i-- > 0;) {
        hand.move(spotOf(points.GetAt(i)), isEven);
    }
    if (hand.held().empty() == heldAny) {
        refresh();  // the picture has to lose what is in the hand
    } else {
        showMarks();
    }
}

// What the menu will be about.
void PictureView::chooseUnder(Point at) {
    if (!place_ || !model_.isMarking()) {
        return;
    }
    marks::MarkHand& hand = model_.marks().hand();
    const Mask::Point recorded = place_->toRecorded(at.X, at.Y);
    const marks::Marks all = hand.shown();
    const auto under = marks::markAt(all, recorded.x, recorded.y, markReach(false));
    const std::vector<marks::MarkId> chosen = hand.chosen();
    if (!under) {
        doors_.change([&] { hand.letGo(); });
    } else if (std::ranges::find(chosen, all[*under].id) == chosen.end()) {
        doors_.change([&] { hand.choose({all[*under].id}); });
    }
}

void PictureView::useTool(Point at, const PointerEvent& pointer) {
    using winrt::Windows::System::VirtualKeyModifiers;
    const Mask::Point recorded = place_->toRecorded(at.X, at.Y);
    switch (model_.tool()) {
        case Tool::Zoom: {
            const bool isLarger = (pointer.KeyModifiers() & VirtualKeyModifiers::Shift) == VirtualKeyModifiers::None;
            show(place_->zoomedAt(at.X, at.Y, place_->nextPercent(isLarger)));
            return;
        }
        case Tool::PickColor:
            if (const std::optional<Pointed> there = under(at)) {
                doors_.picked(there->color);
            }
            return;
        case Tool::Crop: {
            const auto grip = gripUnder(at, isFinger(pointer));
            if (!grip) {
                return;
            }
            cropDrag_ = {.from = model_.cropFrame(), .grip = *grip, .start = recorded};
            break;
        }
        case Tool::Freeze:
            model_.beginStroke(recorded);
            stroke_.Points().Clear();
            stroke_.Points().Append(at);
            stroke_.Points().Append({at.X + 0.01F, at.Y});  // a line without length wouldn't show
            break;
        case Tool::Blur:
        case Tool::Fill: model_.beginStroke(recorded); break;
        default: return;
    }
    ground_.CapturePointer(pointer.Pointer());
}

void PictureView::hear(const PointerEvent& pointer) {
    if (!place_) {
        return;
    }
    const Point at = pointer.GetCurrentPoint(room_).Position();
    if (layer_.isInWriting(at) && !model_.marks().hand().isBusy()) {
        return;  // the box has a pointer of its own
    }
    drag(at, pointer);
    showPointed(at);
    showCursor(at, isFinger(pointer));
}

void PictureView::drag(Point at, const PointerEvent& pointer) {
    if (move_) {
        show(move_->from.moved(at.X - move_->start.X, at.Y - move_->start.Y));
        return;
    }
    if (cropDrag_) {
        const Mask::Point now = place_->toRecorded(at.X, at.Y);
        const Area before = model_.cropFrame();
        model_.dragCrop(cropDrag_->from, cropDrag_->grip, static_cast<int>(std::lround(now.x - cropDrag_->start.x)),
                        static_cast<int>(std::lround(now.y - cropDrag_->start.y)));
        if (model_.cropFrame() != before) {
            doors_.change([] {});
        }
        return;
    }
    if (model_.marks().hand().isBusy()) {
        dragMarks(pointer);
        return;
    }
    if (model_.stroke()) {
        // Everywhere the brush has been since, or a quick one would leave corners.
        const auto points = pointer.GetIntermediatePoints(room_);
        for (std::uint32_t i = points.Size(); i-- > 0;) {
            const Point each = points.GetAt(i).Position();
            model_.moveStroke(place_->toRecorded(each.X, each.Y));
            stroke_.Points().Append(each);
        }
    } else if (model_.isDragging()) {
        model_.moveStroke(place_->toRecorded(at.X, at.Y));
        showHiding();
    }
}

void PictureView::turnWheel(const PointerEvent& pointer) {
    using winrt::Windows::System::VirtualKeyModifiers;
    const auto point = pointer.GetCurrentPoint(room_);
    const int turned = point.Properties().MouseWheelDelta();
    const auto isDown = [&](VirtualKeyModifiers key) { return (pointer.KeyModifiers() & key) == key; };
    if (!place_ || turned == 0 || move_ || cropDrag_ || model_.isDragging() || model_.marks().hand().isBusy()) {
        return;
    }
    pointer.Handled(true);
    if (isDown(VirtualKeyModifiers::Control)) {
        show(place_->zoomedAt(point.Position().X, point.Position().Y, place_->nextPercent(turned > 0)));
    } else {
        const double by = turned * WheelStep / WHEEL_DELTA;
        const bool isAcross = point.Properties().IsHorizontalMouseWheel();
        const bool isMeantAcross = isAcross || isDown(VirtualKeyModifiers::Shift);
        (void)move(isMeantAcross ? (isAcross ? -by : by) : 0, isMeantAcross ? 0 : by);
    }
    showPointed(point.Position());
}

void PictureView::release(bool counts) {
    cropDrag_.reset();
    move_.reset();
    if (model_.marks().hand().isBusy()) {
        doors_.change([&] { model_.marks().hand().release(counts); });
    }
    if (model_.isDragging()) {
        std::random_device chance;
        doors_.change([&] { model_.endStroke(counts, std::uint64_t{chance()} << 32 | chance()); });
    }
}

}  // namespace snip::recorder::editor

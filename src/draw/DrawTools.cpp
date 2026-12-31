// The tools of the window for drawing that Windows' own ink doesn't have: to choose, arrow, box, text and blur.
// Its own eraser knows only its own lines, so that is here too.

#include "draw/DrawWindow.h"

#include "controls/Parts.h"
#include "text/Text.h"
#include "theme/AccentLine.h"
#include "theme/Look.h"

#include <winrt/Windows.Devices.Input.h>
#include <winrt/Windows.UI.Input.h>
#include <winrt/Windows.UI.h>

#include <algorithm>
#include <cmath>
#include <random>
#include <utility>

namespace snip::draw {

namespace {

namespace xaml = controls::xaml;
using controls::part;
using controls::place;
using controls::toColor;
using controls::visibleIf;
using winrt::Windows::System::VirtualKey;
using winrt::Windows::UI::Input::Inking::InkDrawingAttributes;
using winrt::Windows::UI::Input::Inking::InkInputProcessingMode;
using xaml::Automation::AutomationProperties;
using xaml::Controls::InkToolbarPenButton;

// All in pixels of the window, whatever the zoom.
constexpr double ClickReach = 4;  // who moves less than this has only clicked
// How far from a mark it can still be taken hold of. A finger isn't as exact as a mouse.
constexpr double MouseReach = 6;
constexpr double TouchReach = 22;
constexpr double EraserReach = 4;

// Windows asks this for how its own strokes would look. We draw ours in the same color and width.
struct ShapePen : xaml::Controls::InkToolbarCustomPenT<ShapePen> {
    InkDrawingAttributes CreateInkDrawingAttributesCore(const xaml::Media::Brush& brush, double width) const {
        InkDrawingAttributes how;
        if (const auto solid = brush.try_as<xaml::Media::SolidColorBrush>()) {
            how.Color(solid.Color());
        }
        how.Size({static_cast<float>(width), static_cast<float>(width)});
        return how;
    }
};

bool isHeld(winrt::Windows::System::VirtualKeyModifiers keys, winrt::Windows::System::VirtualKeyModifiers key) { return (keys & key) == key; }

bool isFinger(const xaml::Input::PointerRoutedEventArgs& pointer) {
    return pointer.Pointer().PointerDeviceType() == winrt::Windows::Devices::Input::PointerDeviceType::Touch;
}

marks::InkSpot spotOf(const winrt::Windows::Foundation::Point& at) noexcept { return {.x = at.X, .y = at.Y}; }

Point wholeOf(const marks::InkSpot& at) noexcept { return controls::toPoint({at.x, at.y}); }

}  // namespace

void DrawWindow::addTools() {
    // The way Windows writes its own icons there, so that they grow with the text as those do.
    const auto add = [this](Tool tool, const xaml::Controls::InkToolbarToolButton& button, const wchar_t* glyph, double size, Text words) {
        const xaml::Controls::TextBlock icon;
        icon.Text(glyph);
        icon.FontFamily(xaml::Media::FontFamily(look::font::Icons));
        icon.FontSize(size);
        icon.LineHeight(size);
        icon.LineStackingStrategy(xaml::LineStackingStrategy::BlockLineHeight);
        icon.TextLineBounds(xaml::TextLineBounds::Tight);
        icon.HighContrastAdjustment(xaml::ElementHighContrastAdjustment::None);
        AutomationProperties::SetAccessibilityView(icon, xaml::Automation::Peers::AccessibilityView::Raw);
        button.Content(icon);
        AutomationProperties::SetName(button, winrt::hstring(text(words)));
        window_.setTip(button, std::wstring(text(words)));
        own_[static_cast<std::size_t>(tool)] = button;
        tools_.Children().Append(button);
    };
    // Windows sorts them by their kind, and puts pens before the eraser. So the blur is a pen too, only
    // without colors and widths.
    const auto pen = [](bool hasMenu) {
        const xaml::Controls::InkToolbarCustomPenButton button;
        button.CustomPen(winrt::make<ShapePen>());
        if (hasMenu) {
            button.ConfigurationContent(xaml::Controls::InkToolbarPenConfigurationControl());
        }
        return button;
    };
    // Their pictures are 16 high then, like those of Windows' own.
    add(Tool::Choose, pen(false), L"\uE8B0", 16, Text::SelectTool);
    add(Tool::Arrow, pen(true), L"\uE72A", 20, Text::ArrowTool);
    xaml::Media::RotateTransform up;
    up.Angle(-45);
    const auto arrow = buttonOf(Tool::Arrow).Content().as<xaml::Controls::TextBlock>();
    arrow.RenderTransformOrigin({0.5f, 0.5f});
    arrow.RenderTransform(up);
    add(Tool::Box, pen(true), L"\uE739", 16, Text::BoxTool);
    add(Tool::Text, pen(true), L"\uE8D2", 20, Text::TextTool);
    add(Tool::Blur, pen(false), L"\uEB42", 16, Text::BlurTool);
}

std::optional<marks::Tool> DrawWindow::handTool(Tool tool) noexcept {
    switch (tool) {
        case Tool::Choose: return marks::Tool::Choose;
        case Tool::Arrow: return marks::Tool::Arrow;
        case Tool::Box: return marks::Tool::Box;
        case Tool::Text: return marks::Tool::Words;
        default: return std::nullopt;
    }
}

marks::MarkHand::Doors DrawWindow::handDoors() {
    return {.picture = [this] { return drawing_.now().crop; },
            .marks = [this] { return marksOn(drawing_.now()); },
            .put =
                [this](const marks::Marks& marks, bool isNudge) {
                    step([&] { drawing_.put(marks, isNudge ? Drawing::Series::Nudge : Drawing::Series::None); });
                },
            .remove = [this](const std::vector<marks::MarkId>& ids) { step([&] { drawing_.remove(ids); }); },
            .newId = [this] { return drawing_.newId(); },
            .measured = [this](marks::Mark mark) { return painter_.measured(std::move(mark)); },
            .isHidden = [this](marks::MarkId id, double x, double y) { return isHidden(drawing_.now(), id, x, y); }};
}

void DrawWindow::bindTools() {
    const auto making = part<xaml::Controls::Canvas>(content_, L"Making");
    const auto brush = [resources = xaml::Application::Current().Resources()](const wchar_t* name) {
        return resources.Lookup(winrt::box_value(name)).as<xaml::Media::Brush>();
    };
    const auto solid = [](look::Color color) { return xaml::Media::SolidColorBrush({255, color.red, color.green, color.blue}); };
    const auto accent = brush(L"SystemControlHighlightAccentBrush");
    const std::array<xaml::Media::Brush, 3> strokes{solid(look::DoubleOutline::OuterColor), accent, solid(look::DoubleOutline::InnerColor)};
    for (std::size_t i = 0; i < frame_.size(); ++i) {
        frame_[i].Stroke(strokes[i]);
        frame_[i].IsHitTestVisible(false);
    }
    removeBlur_.Background(accent);
    removeBlur_.Foreground(brush(L"SystemControlHighlightAltChromeWhiteBrush"));  // white, but for high contrast
    const xaml::Controls::FontIcon icon;
    icon.Glyph(L"\uE711");
    removeBlur_.Content(icon);
    removeBlur_.Padding({});
    removeBlur_.MinWidth(0);
    AutomationProperties::SetName(removeBlur_, winrt::hstring(text(Text::RemoveBlur)));
    window_.setTip(removeBlur_, std::wstring(text(Text::RemoveBlur)));
    removeBlur_.Click([this](const auto&, const auto&) { removeBlur(); });
    for (const xaml::UIElement& each : {xaml::UIElement(frame_[0]), xaml::UIElement(frame_[1]), xaml::UIElement(frame_[2]), xaml::UIElement(removeBlur_)}) {
        each.Visibility(xaml::Visibility::Collapsed);
        making.Children().Append(each);
    }
    part<xaml::Controls::Canvas>(content_, L"Marks").RenderTransform(layerSize_);
    tools_.ActiveToolChanged([this](const auto&, const auto&) { useTool(); });
    bindSheet();
    bindEraser();
}

// While one of our tools is chosen, one ground lies over the ink and one around the picture, and they take the
// pointer. The ink would do it too, but no program can say what the pointer looks like there.
void DrawWindow::bindSheet() {
    const auto making = part<xaml::Controls::Canvas>(content_, L"Making");
    place(making, 0, 0, setup_.picture.width(), setup_.picture.height());
    if (hasPenToDrawWith()) {
        making.ManipulationMode(xaml::Input::ManipulationModes::System);  // a finger moves the sheet
    }
    bindGround(making);
    bindGround(part<xaml::Controls::Canvas>(content_, L"Beside"));  // marks and their handles can reach out there
    room_.ContextRequested([this](const auto&, const xaml::Input::ContextRequestedEventArgs& request) { openMenu(request); });
}

void DrawWindow::bindGround(const xaml::Controls::Canvas& ground) {
    using winrt::Windows::System::VirtualKeyModifiers;
    const auto making = part<xaml::Controls::Canvas>(content_, L"Making");
    const bool hasPen = hasPenToDrawWith();
    const bool isBeside = ground != making;
    const auto at = [making](const xaml::Input::PointerRoutedEventArgs& pointer) { return spotOf(pointer.GetCurrentPoint(making).Position()); };
    const auto draws = [this](const xaml::Input::PointerRoutedEventArgs& pointer) { return drawsWith_ == pointer.Pointer().PointerId(); };
    // Beside the picture a finger moves the sheet, unless there is something to take hold of.
    const auto movesSheet = [this, at, hasPen, isBeside](const xaml::Input::PointerRoutedEventArgs& pointer) {
        const marks::InkSpot spot = at(pointer);
        return isFinger(pointer) && (hasPen || (isBeside && !hand_.gripAt(spot.x, spot.y, reachOf(true))));
    };
    ground.PointerPressed([this, ground, making, at, movesSheet](const auto&, const xaml::Input::PointerRoutedEventArgs& pointer) {
        if (!tool_ || drawsWith_ || pointer.GetCurrentPoint(making).Properties().IsRightButtonPressed() || movesSheet(pointer)) {
            return;
        }
        (void)ground.CancelDirectManipulations();  // a pen would move the sheet too
        if (!ground.CapturePointer(pointer.Pointer())) {
            return;  // nobody would hear where it is let go
        }
        drawsWith_ = pointer.Pointer().PointerId();
        room_.Focus(xaml::FocusState::Programmatic);  // the keys are for the sheet now
        const auto keys = pointer.KeyModifiers();
        press(at(pointer), isFinger(pointer), isHeld(keys, VirtualKeyModifiers::Shift) || isHeld(keys, VirtualKeyModifiers::Control));
        showPointer(at(pointer), isFinger(pointer));
        pointer.Handled(true);
    });
    ground.PointerMoved([this, ground, at, draws](const auto&, const xaml::Input::PointerRoutedEventArgs& pointer) {
        if (draws(pointer)) {
            moveTo(at(pointer), isHeld(pointer.KeyModifiers(), VirtualKeyModifiers::Shift));
        }
        if (pointer.OriginalSource() == ground) {
            showPointer(at(pointer), isFinger(pointer));
        } else {
            controls::showCursor(winrt::Windows::UI::Core::CoreCursorType::Arrow);  // over the button of a blur
        }
    });
    ground.PointerReleased([this, ground, at, draws](const auto&, const xaml::Input::PointerRoutedEventArgs& pointer) {
        if (draws(pointer)) {
            drawsWith_.reset();
            letGo();
            showPointer(at(pointer), isFinger(pointer));
            ground.ReleasePointerCapture(pointer.Pointer());
        }
    });
    ground.PointerCaptureLost([this, draws](const auto&, const xaml::Input::PointerRoutedEventArgs& pointer) {
        if (draws(pointer)) {
            drawsWith_.reset();
            cancel();
        }
    });
    ground.PointerExited([](const auto&, const auto&) { controls::showCursor(winrt::Windows::UI::Core::CoreCursorType::Arrow); });
    ground.DoubleTapped([this, making](const auto&, const xaml::Input::DoubleTappedRoutedEventArgs& tap) {
        const auto spot = spotOf(tap.GetPosition(making));
        if (tool_ == Tool::Choose && !cropping_ && hand_.write(spot.x, spot.y, reachOf(false))) {
            beginWriting();
        }
    });
}

// It says where it is on a thread of Windows' own.
void DrawWindow::bindEraser() {
    using winrt::Windows::UI::Input::Inking::Core::CoreInkIndependentInputSource;
    eraserInput_ = CoreInkIndependentInputSource::Create(ink_.InkPresenter());
    const auto pass = [this, isErasing = isErasing_, isThere = isThere_, here = content_.Dispatcher()](bool isPress) {
        return [this, isErasing, isThere, here, isPress](const auto&, const winrt::Windows::UI::Core::PointerEventArgs& pointer) {
            const auto point = pointer.CurrentPoint();
            const bool isOtherEnd = point.Properties().IsEraser();  // of a pen, which erases with any tool
            if ((*isErasing || isOtherEnd) && point.IsInContact()) {
                here.RunAsync(winrt::Windows::UI::Core::CoreDispatcherPriority::Normal,
                              [this, isErasing, isThere, isOtherEnd, at = controls::toPoint(point.Position()), isPress] {
                                  if (*isThere && (*isErasing || isOtherEnd)) {  // or the window may be gone
                                      rub(at, isPress);
                                  }
                              });
            }
        };
    };
    eraserInput_.PointerPressing(pass(true));
    eraserInput_.PointerMoving(pass(false));
}

double DrawWindow::reachOf(bool isFinger) const { return (isFinger ? TouchReach : MouseReach) * unit(); }

void DrawWindow::showPointer(const marks::InkSpot& at, bool isFinger) const {
    using winrt::Windows::UI::Core::CoreCursorType;
    if (hand_.isBusy() && !hand_.chosen().empty()) {
        return;  // it stays what it was when the button went down
    }
    const auto grip = tool_ && handTool(*tool_) && !hand_.isBusy() ? hand_.gripAt(at.x, at.y, reachOf(isFinger)) : std::nullopt;
    // A click on words is for writing in them.
    if (grip && !(tool_ == Tool::Text && grip == marks::Grip::Whole)) {
        marks::showGripCursor(*grip);
    } else if (!tool_ || tool_ == Tool::Choose || (tool_ == Tool::Text && !drawing_.now().crop.contains(wholeOf(at)))) {
        controls::showCursor(CoreCursorType::Arrow);
    } else if (tool_ == Tool::Text) {
        controls::showCursor(CoreCursorType::IBeam);
    } else {
        controls::showCross(window_.look().accent);
    }
}

void DrawWindow::useTool() {
    endWriting();
    chooseBlur(std::nullopt);
    making_.reset();
    showMaking();
    const auto active = tools_.ActiveTool();
    const auto found = active ? std::ranges::find(own_, active) : own_.end();
    tool_ = found == own_.end() ? std::nullopt : std::optional(static_cast<Tool>(found - own_.begin()));
    const auto forMarks = tool_ ? handTool(*tool_) : std::nullopt;
    marks::Marks chosen = hand_.chosenMarks();
    hand_.use(forMarks.value_or(marks::Tool::Choose));
    if (forMarks != marks::Tool::Choose) {
        // What this tool has made stays chosen, so that its menu can change it.
        std::erase_if(chosen, [&](const marks::Mark& each) { return forMarks != marks::toolOf(each); });
        hand_.choose(marks::idsOf(chosen));
    }
    showMarks();
    showButtons();
    const bool isEraser = active && active.try_as<xaml::Controls::InkToolbarEraserButton>();
    *isErasing_ = isEraser;
    // Without a background they let everything through, to the ink and to the room around it.
    for (const wchar_t* const ground : {L"Making", L"Beside"}) {
        part<xaml::Controls::Canvas>(content_, ground)
            .Background(tool_ ? xaml::Media::SolidColorBrush(winrt::Windows::UI::Colors::Transparent()) : nullptr);
    }
    ink_.InkPresenter().InputProcessingConfiguration().Mode(tool_      ? InkInputProcessingMode::None
                                                            : isEraser ? InkInputProcessingMode::Erasing
                                                                       : InkInputProcessingMode::Inking);
}

void DrawWindow::choose(Tool tool) {
    tools_.ActiveTool(buttonOf(tool));
    useTool();
}

void DrawWindow::press(const marks::InkSpot& at, bool isFinger, bool extends) {
    if (!tool_ || cropping_) {
        return;
    }
    const bool wasWriting = hand_.writing() != nullptr;
    endWriting();
    chooseBlur(std::nullopt);
    if (tool_ == Tool::Blur) {
        making_ = {.from = wholeOf(at), .to = wholeOf(at)};
        return;
    }
    const double reach = reachOf(isFinger);
    // Beside the words this click only says that they are done.
    if (wasWriting && !hand_.gripAt(at.x, at.y, reach)) {
        return;
    }
    hand_.press(at, unit(), reach, extends && tool_ == Tool::Choose);
    if (tool_ == Tool::Choose && hand_.chosen().empty()) {
        chooseBlur(blurInFront(at.x, at.y));
    }
    showMarks();
}

void DrawWindow::moveTo(const marks::InkSpot& at, bool isEven) {
    if (making_) {
        making_->to = isEven ? marks::evenBox(making_->from, wholeOf(at)) : wholeOf(at);
        showMaking();
    } else if (hand_.isBusy()) {
        hand_.move(at, isEven);
        showMarks();
    }
}

void DrawWindow::letGo() {
    if (const auto made = std::exchange(making_, std::nullopt)) {
        showMaking();
        if (std::hypot(made->to.x - made->from.x, made->to.y - made->from.y) < ClickReach * unit()) {
            chooseBlur(blurAt(drawing_.now(), made->to.x, made->to.y));  // also under a line or words
        } else {
            std::random_device chance;
            step([&] { drawing_.blur(Rect::between(made->from, made->to), static_cast<std::uint64_t>(chance()) << 32 | chance()); });
        }
        return;
    }
    hand_.release(true);
    if (hand_.writing()) {
        beginWriting();
    } else {
        showMarks();
    }
    showButtons();
}

void DrawWindow::cancel() {
    making_.reset();
    showMaking();
    hand_.release(false);
    showMarks();
}

void DrawWindow::drag(Point from, Point to, bool isEven) {
    press(spotAt(from), false, false);
    moveTo(spotAt(to), isEven);
    letGo();
}

// The place for a blur if the button was let go now, or the blur that is chosen.
void DrawWindow::showMaking() {
    std::optional<Rect> around;
    if (making_) {
        around = Rect::between(making_->from, making_->to).intersected(drawing_.picture());
    } else if (chosenBlur_) {
        around = chosenBlur_->area;
    }
    // Nothing is dimmed here, so the accent has an edge on both sides, each one pixel of the screen wide.
    const double pixel = unit() / (room_.XamlRoot() ? room_.XamlRoot().RasterizationScale() : 1);
    double inside = 0;
    for (std::size_t i = 0; i < frame_.size(); ++i) {
        frame_[i].Visibility(visibleIf(around.has_value()));
        if (around) {
            const double width = i == 1 ? look::LineWidth * unit() : look::EdgeWidth * pixel;
            frame_[i].StrokeThickness(width);
            place(frame_[i], around->left + inside, around->top + inside, std::max(0.0, around->width() - 2 * inside),
                  std::max(0.0, around->height() - 2 * inside));
            inside += width;
        }
    }
    removeBlur_.Visibility(visibleIf(chosenBlur_.has_value()));
    if (chosenBlur_) {
        constexpr double Side = 28;
        const double size = Side * unit();
        const Rect seen = around->intersected(drawing_.now().crop);
        place(removeBlur_, std::max<double>(seen.left, seen.right - size), seen.top, size, size);
        removeBlur_.Content().as<xaml::Controls::FontIcon>().FontSize(12 * unit());
    }
}

// What lies over the picture is as large as the sheet, but its lines and handles stay as they are on the screen.
void DrawWindow::fitLayer() {
    const double zoom = room_.ZoomFactor();
    const double beside = std::max(room_.ActualWidth(), room_.ActualHeight()) / zoom;  // all that can be seen of it
    place(part<xaml::Controls::Canvas>(content_, L"Beside"), -beside, -beside, setup_.picture.width() + 2 * beside, setup_.picture.height() + 2 * beside);
    layerSize_.ScaleX(1 / zoom);
    layerSize_.ScaleY(1 / zoom);
    layer_.fit({.across = zoom, .down = zoom});
    showMarks();
}

// ---- the menu of a mark

void DrawWindow::openMenu(const xaml::Input::ContextRequestedEventArgs& request) {
    if (!tool_ || cropping_ || drawsWith_) {
        return;
    }
    endWriting();
    const auto making = part<xaml::Controls::Canvas>(content_, L"Making");
    winrt::Windows::Foundation::Point at{};
    if (request.TryGetPosition(making, at)) {  // and not with a key
        hand_.chooseAt(at.X, at.Y, reachOf(false));
        chooseBlur(blurInFront(at.X, at.Y));
        showMarks();
    } else if (const marks::Marks chosen = hand_.chosenMarks(); !chosen.empty()) {
        const Rect frame = marks::frameOf(chosen.front());
        at = {static_cast<float>(frame.right), static_cast<float>(frame.bottom)};
    }
    if (!isOn(Command::Delete)) {
        return;
    }
    const xaml::Controls::MenuFlyout menu;
    menu.ShouldConstrainToRootBounds(setup_.isUnseen);  // or it can be larger than the window
    const auto add = [&](Command command, Text words, const std::wstring& keys) {
        const xaml::Controls::MenuFlyoutItem item;
        item.Text(winrt::hstring(text(words)));
        item.KeyboardAcceleratorTextOverride(keys);
        item.Click([this, command](const auto&, const auto&) { run(command); });
        menu.Items().Append(item);
    };
    const std::wstring deleteKey(text(Text::DeleteKey));
    if (chosenBlur_) {
        add(Command::Delete, Text::RemoveBlur, deleteKey);
    } else {
        add(Command::Duplicate, Text::Duplicate, text(Text::CtrlKey, {L"D"}));
        add(Command::Delete, Text::Delete, deleteKey);
        menu.Items().Append(xaml::Controls::MenuFlyoutSeparator());
        add(Command::ToFront, Text::BringToFront, {});
        add(Command::ToBack, Text::SendToBack, {});
    }
    request.Handled(true);
    menu.ShowAt(making, at);
}

// ---- words

void DrawWindow::beginWriting() {
    takeLook(*hand_.writing());
    showMarks();
}

void DrawWindow::endWriting() {
    if (hand_.writing()) {
        hand_.endWriting(layer_.written());
        showMarks();  // also if nothing has changed, since the old words come back
        showButtons();
    }
}

// ---- taking something away

std::optional<Blur> DrawWindow::blurInFront(double x, double y) const {
    const Sheet& sheet = drawing_.now();
    const auto found = pieceAt(sheet, x, y, reachOf(false));
    const auto* const blur = found ? std::get_if<Blur>(&sheet.pieces[*found]) : nullptr;
    return blur ? std::optional(*blur) : std::nullopt;
}

void DrawWindow::chooseBlur(const std::optional<Blur>& which) {
    if (chosenBlur_ != which) {
        chosenBlur_ = which;
        showMaking();
    }
}

void DrawWindow::removeBlur() {
    if (const auto which = std::exchange(chosenBlur_, std::nullopt)) {
        room_.Focus(xaml::FocusState::Programmatic);
        step([&] { drawing_.remove(*which); });
        showMaking();
    }
}

Rect DrawWindow::chosenBlurPlace() const { return chosenBlur_ ? chosenBlur_->area : Rect{}; }

// Everything on the way there, since a quick hand would jump over thin lines.
void DrawWindow::rub(Point at, bool isPress) {
    const Point from = isPress ? at : rubbedAt_;
    rubbedAt_ = at;
    const double across = at.x - from.x;
    const double down = at.y - from.y;
    const int count = std::max(1, static_cast<int>(std::ceil(std::hypot(across, down) / (EraserReach * unit()))));
    for (int i = 1; i <= count; ++i) {
        eraseAt(from.x + across * i / count, from.y + down * i / count, isPress);
    }
}

void DrawWindow::eraseAt(double x, double y, bool isPress) {
    if (isPress) {
        hasErasedBlur_ = false;
    } else if (hasErasedBlur_) {
        return;  // what was hidden there is only seen now, and stays until the next touch
    }
    const auto found = pieceAt(drawing_.now(), x, y, EraserReach * unit());
    if (!found) {
        return;
    }
    const Piece piece = drawing_.now().pieces[*found];
    if (const auto* const mark = std::get_if<marks::Mark>(&piece)) {
        step([&] { drawing_.remove(std::span(&mark->id, 1)); });
    } else if (isPress) {  // a blur hides something, so rubbing over it isn't enough
        hasErasedBlur_ = true;
        step([&] { drawing_.remove(std::get<Blur>(piece)); });
    }
}

}  // namespace snip::draw

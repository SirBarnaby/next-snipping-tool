#include "draw/DrawWindow.h"

#include "controls/Parts.h"
#include "core/FileNames.h"
#include "draw/Markup.h"
#include "theme/Look.h"
#include "text/Text.h"
#include "win/Clock.h"
#include "win/EvenIfItFails.h"

#include <winrt/Windows.Foundation.Numerics.h>
#include <winrt/Windows.UI.Input.h>

#include <algorithm>
#include <cmath>
#include <random>
#include <utility>

namespace snip::draw {

namespace {

namespace xaml = controls::xaml;
using controls::isDown;
using controls::part;
using controls::visibleIf;
using winrt::Windows::System::VirtualKey;
using winrt::Windows::UI::Core::CoreInputDeviceTypes;
using winrt::Windows::UI::Input::Inking::InkDrawingAttributes;
using winrt::Windows::UI::Input::Inking::InkInputProcessingMode;
using winrt::Windows::UI::Input::Inking::InkPoint;
using winrt::Windows::UI::Input::Inking::InkStrokeBuilder;
using winrt::Windows::UI::Input::Inking::PenTipShape;
using xaml::Automation::AutomationProperties;
using xaml::Controls::InkToolbarPenButton;
using xaml::Controls::InkToolbarTool;

constexpr double GripReach = 12;  // on the screen, whatever the zoom
constexpr double Margin = 24;    // around the snip
constexpr int ClickReach = 4;    // on the screen. Who moves less than this has only clicked
constexpr int Newest = 24;       // the size of words, at 100%

DrawLife::Time now() {
    return std::chrono::duration_cast<DrawLife::Time>(snip::now());
}

Rect wholeOf(const Image& picture) {
    return {0, 0, static_cast<int>(picture.width()), static_cast<int>(picture.height())};
}

void place(const xaml::FrameworkElement& element, double left, double top, double width, double height) {
    xaml::Controls::Canvas::SetLeft(element, left);
    xaml::Controls::Canvas::SetTop(element, top);
    element.Width(width);
    element.Height(height);
}

// So large that the snip fits in at its real size, but no larger than a usual window.
ui::Size roomFor(const Image& picture) {
    const auto scaled = [](std::uint32_t pixels) { return static_cast<int>(pixels * 96 / GetDpiForSystem()); };
    return {std::clamp(scaled(picture.width()) + 80, 860, 1280), std::clamp(scaled(picture.height()) + 150, 480, 820)};
}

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

winrt::Windows::UI::Color toColor(std::uint32_t color) {
    return {255, static_cast<std::uint8_t>(color >> 16), static_cast<std::uint8_t>(color >> 8), static_cast<std::uint8_t>(color)};
}

double distanceTo(const winrt::Windows::Foundation::Point& a, const winrt::Windows::Foundation::Point& b, Point at) {
    const double across = b.X - a.X;
    const double down = b.Y - a.Y;
    const double length = across * across + down * down;
    const double along = length > 0 ? std::clamp(((at.x - a.X) * across + (at.y - a.Y) * down) / length, 0.0, 1.0) : 0;
    return std::hypot(a.X + along * across - at.x, a.Y + along * down - at.y);
}

bool isNear(const InkStroke& stroke, Point at) {
    constexpr double Reach = 4;
    const double most = std::max(stroke.DrawingAttributes().Size().Width, stroke.DrawingAttributes().Size().Height) / 2 + Reach;
    const auto points = stroke.GetInkPoints();
    for (std::uint32_t i = 0; i < points.Size(); ++i) {
        if (distanceTo(points.GetAt(i > 0 ? i - 1 : 0).Position(), points.GetAt(i).Position(), at) <= most) {
            return true;
        }
    }
    return false;
}

struct Button {
    std::wstring_view name;
    DrawWindow::Command command;
    Text words;
    std::wstring_view letter;       // with Ctrl
    std::optional<Text> key = {};  // or a key by itself
};
constexpr Button Buttons[] = {
    {L"Undo", DrawWindow::Command::Undo, Text::Undo, L"Z"},
    {L"Redo", DrawWindow::Command::Redo, Text::Redo, L"Y"},
    {L"Crop", DrawWindow::Command::Crop, Text::Crop, L""},
    {L"Copy", DrawWindow::Command::Copy, Text::Copy, L"C"},
    {L"Save", DrawWindow::Command::Save, Text::Save, L"S"},
    {L"Done", DrawWindow::Command::Done, Text::Done, L"", Text::EnterKey},
    {L"Cancel", DrawWindow::Command::Cancel, Text::Cancel, L"", Text::EscKey},
};

}  // namespace

DrawWindow::DrawWindow(Setup setup)
    : setup_(std::move(setup)),
      window_({.title = {}, .size = roomFor(setup_.picture), .least = {780, 420}, .unseen = setup_.isUnseen}),
      content_(xaml::Markup::XamlReader::Load(WindowMarkup).as<xaml::FrameworkElement>()),
      ink_(part<xaml::Controls::InkCanvas>(content_, L"Ink")),
      tools_(part<xaml::Controls::InkToolbar>(content_, L"Tools")),
      room_(part<xaml::Controls::ScrollViewer>(content_, L"Room")),
      cropFrame_(part<xaml::Controls::Canvas>(content_, L"CropFrame")),
      drawing_(wholeOf(setup_.picture), setup_.isChanged),
      life_(drawing_, setup_.snip, setup_.saved,
            {.write = [this](const Sheet& sheet) { return write(sheet); },
             .remove = setup_.remove,
             .isAppThere = setup_.isAppThere,
             .send = setup_.send,
             .startApp = setup_.startApp,
             .askToSave =
                 [this] {
                     isAsking_ = true;
                     if (!setup_.isUnseen) {  // a test answers by itself
                         window_.bringForward();  // closed from the taskbar it may be minimized
                         question_.ask();
                     }
                 },
             // Not at once, because this may come from inside a click in the window.
             .end = [this] { isEnding_ = true; PostMessageW(window_.window(), WM_NULL, 0, 0); }}),
      question_(window_, std::wstring(text(Text::SaveSnipQuestion)),
                [this](SaveAnswer given) {
                    given_ = given;  // from inside the click, so it is dealt with afterwards
                    PostMessageW(window_.window(), WM_NULL, 0, 0);
                }) {
    const auto picture = part<xaml::Controls::Image>(content_, L"Picture");
    controls::copyInto(page_, multipliedByAlpha(setup_.picture));
    picture.Source(page_);
    AutomationProperties::SetName(picture, winrt::hstring(text(Text::SnipName)));
    for (const xaml::FrameworkElement& each : {xaml::FrameworkElement(picture), xaml::FrameworkElement(ink_)}) {
        place(each, 0, 0, setup_.picture.width(), setup_.picture.height());
    }
    tools_.TargetInkCanvas(ink_);
    if (setup_.hasTools) {
        addTools();
    }
    bind();
    bindTools();
    bindCropFrame();
    window_.setContent(content_);
    tools_.Loaded([this](const auto&, const auto&) {
        loadPen();  // it has no pens before that
        room_.Focus(xaml::FocusState::Programmatic);  // nor does anything here take the keys
        // The window hears of another scaling before its controls do.
        content_.XamlRoot().Changed([this](const auto&, const auto&) {
            if (isFitted_) {
                fit();
            }
        });
    });
    step([] {});
}

DrawWindow::~DrawWindow() {
    *isErasing_ = false;
    evenIfItFails([this] { timer_.Stop(); });
}

void DrawWindow::run() {
    window_.show();
    while (!isEnding_ && window_.step(INFINITE)) {
        if (const auto given = std::exchange(given_, std::nullopt)) {
            answer(*given);
        }
    }
    savePen();
}

// ---- what the person does

void DrawWindow::bind() {
    const auto presenter = ink_.InkPresenter();
    // A finger moves the sheet if there is a pen to draw with. Otherwise it has to draw.
    const bool hasPen = (GetSystemMetrics(SM_DIGITIZER) & (NID_INTEGRATED_PEN | NID_EXTERNAL_PEN)) != 0;
    presenter.InputDeviceTypes(hasPen ? CoreInputDeviceTypes::Mouse | CoreInputDeviceTypes::Pen
                                      : CoreInputDeviceTypes::Mouse | CoreInputDeviceTypes::Pen | CoreInputDeviceTypes::Touch);
    presenter.StrokesCollected([this](const auto&, const auto& what) { step([&] { takeStrokes(what.Strokes()); }); });
    presenter.StrokesErased([this](const auto&, const auto& what) {
        step([&] { drawing_.erase(numbersOf(what.Strokes())); });
    });
    tools_.EraseAllClicked([this](const auto&, const auto&) { step([this] { drawing_.eraseAll(); }); });

    for (const Button& each : Buttons) {
        const auto button = part<xaml::Controls::AppBarButton>(content_, each.name);
        const std::wstring words(text(each.words));
        const std::wstring keys = each.key               ? std::wstring(text(*each.key))
                                  : each.letter.empty() ? std::wstring{}
                                                         : text(Text::CtrlKey, {each.letter});
        button.Label(words);
        AutomationProperties::SetName(button, words);
        AutomationProperties::SetAcceleratorKey(button, keys);
        window_.setTip(button, keys.empty() ? words : text(Text::TooltipWithShortcut, {words, keys}));
        button.Click([this, command = each.command](const auto&, const auto&) { run(command); });
    }
    const auto close = part<xaml::Controls::Button>(content_, L"CloseProblem");
    AutomationProperties::SetName(close, winrt::hstring(text(Text::Close)));
    close.Click([this](const auto&, const auto&) { step([this] { life_.forgetProblem(); }); });

    // Before the controls get them, since a scrolling area takes the arrow keys for itself. Only a
    // button keeps its Enter.
    content_.PreviewKeyDown([this](const auto&, const xaml::Input::KeyRoutedEventArgs& key) {
        const auto focused = content_.XamlRoot() ? xaml::Input::FocusManager::GetFocusedElement(content_.XamlRoot()) : nullptr;
        const bool isForButton =
            key.Key() == VirtualKey::Enter && focused && focused.try_as<xaml::Controls::Primitives::ButtonBase>();
        if (writing_ && focused && focused.try_as<xaml::Controls::TextBox>()) {
            // Everything else belongs to the words.
            const bool isDone = key.Key() == VirtualKey::Escape;
            if (isDone) {
                endWriting();
            }
            key.Handled(isDone || (key.Key() == VirtualKey::S && isDown(VirtualKey::Control) &&
                                   press(key.Key(), true, isDown(VirtualKey::Shift))));
            return;
        }
        if (!isForButton && !isDown(VirtualKey::Menu)) {
            key.Handled(press(key.Key(), isDown(VirtualKey::Control), isDown(VirtualKey::Shift)));
        }
    });
    room_.SizeChanged([this](const auto&, const auto&) {
        if (isFitted_) {
            fit();
        }
    });
    room_.ViewChanged([this](const auto&, const auto&) { showCropFrame(); });
    room_.DirectManipulationStarted([this](const auto&, const auto&) { isFitted_ = false; });
    room_.PointerWheelChanged([this](const auto&, const auto&) { isFitted_ = isFitted_ && !isDown(VirtualKey::Control); });

    timer_.Tick([this](const auto&, const auto&) {
        timer_.Stop();
        goOn();
    });
    window_.onClosing([this] {
        if (!isAsking_) {
            endWriting();
            life_.close();
        }
        return false;  // it ends once nothing is needed any more
    });
    window_.onWindowsEnds([this] {
        return life_.hasUnsaved() || isWriting() ? std::wstring(text(Text::DrawingNotSaved)) : std::wstring{};
    });
    window_.onLookChanged([this](const WindowsLook&) {
        if (isFitted_) {
            fit();
        }
    });
}

void DrawWindow::run(Command command) {
    endWriting();
    if (!isOn(command)) {
        return;
    }
    switch (command) {
        case Command::Undo: step([this] { drawing_.undo(); }); break;
        case Command::Redo: step([this] { drawing_.redo(); }); break;
        case Command::Crop: step([this] { cropping_ = drawing_.now().crop; }); break;
        case Command::Done: step([this] { drawing_.cropTo(*std::exchange(cropping_, std::nullopt)); }); break;
        case Command::Cancel: step([this] { cropping_.reset(); }); break;
        case Command::Copy: life_.copy(now()); goOn(); break;
        case Command::Save: life_.save(now()); goOn(); break;
        default: break;
    }
}

bool DrawWindow::isOn(Command command) const {
    switch (command) {
        case Command::Undo: return !cropping_ && drawing_.canUndo();
        case Command::Redo: return !cropping_ && drawing_.canRedo();
        case Command::Done:
        case Command::Cancel: return cropping_.has_value();
        case Command::Save: return !cropping_ && (drawing_.isChanged() || life_.place().empty() || isWriting());
        default: return !cropping_;
    }
}

bool DrawWindow::press(VirtualKey key, bool ctrl, bool shift) {
    if (ctrl) {
        switch (key) {
            case VirtualKey::Z: run(shift ? Command::Redo : Command::Undo); return true;
            case VirtualKey::Y: run(Command::Redo); return true;
            case VirtualKey::C: run(Command::Copy); return true;
            case VirtualKey::S: run(Command::Save); return true;
            default: return false;
        }
    }
    if (!cropping_) {
        const bool removes = chosenBlur_ && (key == VirtualKey::Delete || key == VirtualKey::Back);
        if (removes) {
            removeBlur();
        }
        return removes;
    }
    // The arrow keys move the frame, and with Shift its lower right corner.
    const auto drag = [&](int right, int down) {
        dragCrop(shift ? CropGrip::BottomRight : CropGrip::Whole, right, down);
        return true;
    };
    switch (key) {
        case VirtualKey::Enter: run(Command::Done); return true;
        case VirtualKey::Escape: run(Command::Cancel); return true;
        case VirtualKey::Left: return drag(-1, 0);
        case VirtualKey::Right: return drag(1, 0);
        case VirtualKey::Up: return drag(0, -1);
        case VirtualKey::Down: return drag(0, 1);
        default: return false;
    }
}

void DrawWindow::step(const std::function<void()>& change) {
    const Sheet before = drawing_.now();
    const bool wasCropping = cropping_.has_value();
    change();
    if (drawing_.now().marks != before.marks) {
        chooseBlur(std::nullopt);
        showMarks();
    }
    showSheet();
    if (cropping_.has_value() != wasCropping || drawing_.now().crop != before.crop) {
        isFitted_ = true;
        fit();
    }
    showButtons();
    showProblem();
}

// ---- strokes

void DrawWindow::draw(const Strokes& strokes) {
    const auto container = ink_.InkPresenter().StrokeContainer();
    const auto copies = winrt::single_threaded_vector<InkStroke>();
    for (const InkStroke& stroke : strokes) {
        copies.Append(stroke.Clone());
    }
    container.AddStrokes(copies);
    step([&] { takeStrokes(copies); });
}

void DrawWindow::rubOut(std::span<const StrokeNumber> strokes) {
    step([&] { drawing_.erase(strokes); });
}

void DrawWindow::takeStrokes(const Strokes& strokes) {
    std::vector<StrokeNumber> numbers;
    for (const InkStroke& stroke : strokes) {
        const auto number = static_cast<StrokeNumber>(strokes_.size());
        strokes_.push_back(stroke.Clone());
        shown_[stroke.Id()] = number;
        numbers.push_back(number);
    }
    drawing_.add(numbers);
}

std::vector<StrokeNumber> DrawWindow::numbersOf(const Strokes& strokes) const {
    std::vector<StrokeNumber> numbers;
    for (const InkStroke& stroke : strokes) {
        if (const auto found = shown_.find(stroke.Id()); found != shown_.end()) {
            numbers.push_back(found->second);
        }
    }
    return numbers;
}

StrokeOf DrawWindow::strokeOf() const {
    return [this](StrokeNumber number) { return strokes_[number]; };
}

// Makes the sheet show what the drawing says.
void DrawWindow::showMarks() {
    const Sheet& sheet = drawing_.now();
    const int right = drawing_.picture().right;
    const auto isGround = groundOf(sheet, [&](const Mark& mark) { return boundsOf(mark, strokeOf(), right, fonts_); });
    std::vector<Mark> ground;
    std::vector<StrokeNumber> strokes;
    std::vector<Words> words;
    for (std::size_t i = 0; i < sheet.marks.size(); ++i) {
        const Mark& mark = sheet.marks[i];
        if (writing_ && writing_->instead == i) {
            continue;  // they are in the box that changes them
        }
        if (isGround[i]) {
            ground.push_back(mark);
        } else if (const auto* const stroke = std::get_if<StrokeNumber>(&mark)) {
            strokes.push_back(*stroke);
        } else {
            words.push_back(std::get<Words>(mark));
        }
    }
    showInk(strokes);
    if (ground != groundMarks_) {
        if (!ground.empty()) {
            controls::copyInto(ground_, multipliedByAlpha(groundPicture(setup_.picture, strokeOf(), {.marks = ground, .crop = drawing_.picture()})));
        }
        part<xaml::Controls::Image>(content_, L"Picture").Source(ground.empty() ? page_ : ground_);
        groundMarks_ = std::move(ground);
    }
    if (words != wordsShown_) {
        const auto children = part<xaml::Controls::Canvas>(content_, L"Written").Children();
        children.Clear();
        for (const Words& each : words) {
            const WrittenWords written = writtenWords(each, right);
            xaml::Media::Imaging::WriteableBitmap bitmap{nullptr};
            controls::copyInto(bitmap, written.picture);
            const xaml::Controls::Image image;
            image.Stretch(xaml::Media::Stretch::Fill);
            image.Source(bitmap);
            AutomationProperties::SetName(image, winrt::hstring(each.text));
            place(image, written.place.left, written.place.top, written.picture.width(), written.picture.height());
            children.Append(image);
        }
        wordsShown_ = std::move(words);
    }
}

// After a new stroke Windows shows it already.
void DrawWindow::showInk(const std::vector<StrokeNumber>& wanted) {
    const auto container = ink_.InkPresenter().StrokeContainer();
    std::vector<StrokeNumber> there;
    for (const InkStroke& stroke : container.GetStrokes()) {
        const auto found = shown_.find(stroke.Id());
        there.push_back(found == shown_.end() ? static_cast<StrokeNumber>(-1) : found->second);
    }
    if (there == wanted) {
        return;
    }
    // All of them again, since one that comes back has to get back to its place among the others.
    container.Clear();
    shown_.clear();
    const auto copies = winrt::single_threaded_vector<InkStroke>();
    for (const StrokeNumber number : wanted) {
        const InkStroke copy = strokes_[number].Clone();
        shown_[copy.Id()] = number;
        copies.Append(copy);
    }
    container.AddStrokes(copies);
}

std::uint32_t DrawWindow::shownStrokes() const {
    return ink_.InkPresenter().StrokeContainer().GetStrokes().Size();
}

// ---- arrow, box, text and blur

void DrawWindow::addTools() {
    const auto add = [this](Tool tool, const xaml::Controls::InkToolbarToolButton& button, const wchar_t* glyph, Text words) {
        const xaml::Controls::FontIcon icon;
        icon.Glyph(glyph);
        button.Content(icon);
        AutomationProperties::SetName(button, winrt::hstring(text(words)));
        window_.setTip(button, std::wstring(text(words)));
        own_[static_cast<std::size_t>(tool)] = button;
        tools_.Children().Append(button);
    };
    const auto pen = [] {
        const xaml::Controls::InkToolbarCustomPenButton button;
        button.CustomPen(winrt::make<ShapePen>());
        button.ConfigurationContent(xaml::Controls::InkToolbarPenConfigurationControl());
        return button;
    };
    add(Tool::Arrow, pen(), L"\uE72A", Text::ArrowTool);
    xaml::Media::RotateTransform up;
    up.Angle(-45);
    const auto arrow = buttonOf(Tool::Arrow).Content().as<xaml::Controls::FontIcon>();
    arrow.RenderTransformOrigin({0.5f, 0.5f});
    arrow.RenderTransform(up);
    add(Tool::Box, pen(), L"\uE739", Text::BoxTool);
    add(Tool::Text, pen(), L"\uE8D2", Text::TextTool);
    add(Tool::Blur, xaml::Controls::InkToolbarCustomToolButton(), L"\uEB42", Text::BlurTool);
}

void DrawWindow::bindTools() {
    const auto making = part<xaml::Controls::Canvas>(content_, L"Making");
    line_.IsHitTestVisible(false);
    frame_.IsHitTestVisible(false);
    const auto accent = xaml::Application::Current().Resources().Lookup(winrt::box_value(L"SystemControlHighlightAccentBrush"));
    frame_.Stroke(accent.as<xaml::Media::Brush>());
    removeBlur_.Background(accent.as<xaml::Media::Brush>());
    removeBlur_.Foreground(xaml::Media::SolidColorBrush(toColor(0xFFFFFF)));
    const xaml::Controls::FontIcon icon;
    icon.Glyph(L"\uE711");
    icon.FontSize(12);
    removeBlur_.Content(icon);
    removeBlur_.Padding({});
    AutomationProperties::SetName(removeBlur_, winrt::hstring(text(Text::RemoveBlur)));
    window_.setTip(removeBlur_, std::wstring(text(Text::RemoveBlur)));
    removeBlur_.Click([this](const auto&, const auto&) { removeBlur(); });
    for (const xaml::UIElement& each : {xaml::UIElement(line_), xaml::UIElement(frame_), xaml::UIElement(removeBlur_)}) {
        each.Visibility(xaml::Visibility::Collapsed);
        making.Children().Append(each);
    }

    tools_.ActiveToolChanged([this](const auto&, const auto&) { useTool(); });
    const auto input = ink_.InkPresenter().UnprocessedInput();
    const auto placeIn = [](const winrt::Windows::UI::Core::PointerEventArgs& pointer) {
        const auto at = pointer.CurrentPoint().Position();
        return Point{static_cast<int>(std::lround(at.X)), static_cast<int>(std::lround(at.Y))};
    };
    input.PointerPressed([this, placeIn](const auto&, const auto& pointer) {
        if (!pointer.CurrentPoint().Properties().IsRightButtonPressed()) {
            press(placeIn(pointer));
        }
    });
    input.PointerMoved([this, placeIn](const auto&, const auto& pointer) { moveTo(placeIn(pointer), isDown(VirtualKey::Shift)); });
    input.PointerReleased([this](const auto&, const auto&) { letGo(); });
    input.PointerLost([this](const auto&, const auto&) {
        making_.reset();
        showMaking();
    });
    input.PointerHovered([this](const auto&, const auto&) {
        using winrt::Windows::UI::Core::CoreCursorType;
        controls::showCursor(tool_ == Tool::Text ? CoreCursorType::IBeam : tool_ ? CoreCursorType::Cross : CoreCursorType::Arrow);
    });
    input.PointerExited([](const auto&, const auto&) { controls::showCursor(winrt::Windows::UI::Core::CoreCursorType::Arrow); });

    if (const auto button = buttonOf(Tool::Text).try_as<InkToolbarPenButton>()) {
        const auto changed = [this](const auto&, const auto&) { showWriting(); };
        button.RegisterPropertyChangedCallback(InkToolbarPenButton::SelectedBrushProperty(), changed);
        button.RegisterPropertyChangedCallback(InkToolbarPenButton::SelectedStrokeWidthProperty(), changed);
    }

    // Windows' eraser knows only its own strokes. This says where it is, on a thread of Windows' own.
    using winrt::Windows::UI::Input::Inking::Core::CoreInkIndependentInputSource;
    eraserInput_ = CoreInkIndependentInputSource::Create(ink_.InkPresenter());
    const auto pass = [this, placeIn, isErasing = isErasing_, here = content_.Dispatcher()](bool isPress) {
        return [this, placeIn, isErasing, here, isPress](const auto&, const winrt::Windows::UI::Core::PointerEventArgs& pointer) {
            if (*isErasing && pointer.CurrentPoint().IsInContact()) {
                here.RunAsync(winrt::Windows::UI::Core::CoreDispatcherPriority::Normal, [this, isErasing, at = placeIn(pointer), isPress] {
                    if (*isErasing) {  // or the window may be gone
                        eraseAt(at, isPress);
                    }
                });
            }
        };
    };
    eraserInput_.PointerPressing(pass(true));
    eraserInput_.PointerMoving(pass(false));
}

void DrawWindow::useTool() {
    endWriting();
    chooseBlur(std::nullopt);
    making_.reset();
    showMaking();
    const auto active = tools_.ActiveTool();
    const auto found = active ? std::ranges::find(own_, active) : own_.end();
    tool_ = found == own_.end() ? std::nullopt : std::optional(static_cast<Tool>(found - own_.begin()));
    const bool isEraser = active && active.try_as<xaml::Controls::InkToolbarEraserButton>();
    *isErasing_ = isEraser;
    ink_.InkPresenter().InputProcessingConfiguration().Mode(tool_      ? InkInputProcessingMode::None
                                                            : isEraser ? InkInputProcessingMode::Erasing
                                                                       : InkInputProcessingMode::Inking);
}

void DrawWindow::choose(Tool tool) {
    tools_.ActiveTool(buttonOf(tool));
    useTool();
}

std::pair<std::uint32_t, int> DrawWindow::penOf(Tool tool) const {
    const auto pen = buttonOf(tool).as<InkToolbarPenButton>();
    const auto brush = pen.SelectedBrush() ? pen.SelectedBrush().try_as<xaml::Media::SolidColorBrush>() : nullptr;
    const auto color = brush ? brush.Color() : toColor(0);
    return {static_cast<std::uint32_t>(color.R) << 16 | static_cast<std::uint32_t>(color.G) << 8 | color.B,
            std::max(1, static_cast<int>(std::lround(pen.SelectedStrokeWidth())))};
}

template <typename Kind>
std::optional<std::size_t> DrawWindow::markAt(Point at) const {
    const auto& marks = drawing_.now().marks;
    for (std::size_t i = marks.size(); i-- > 0;) {
        const bool isBlur = std::holds_alternative<Blur>(marks[i]);
        if ((isBlur || std::holds_alternative<Kind>(marks[i])) && boundsOf(marks[i], strokeOf(), drawing_.picture().right, fonts_).contains(at)) {
            // Nobody sees what lies under a blur.
            return std::holds_alternative<Kind>(marks[i]) ? std::optional(i) : std::nullopt;
        }
    }
    return std::nullopt;
}

void DrawWindow::press(Point at) {
    if (!tool_ || cropping_) {
        return;
    }
    const bool wasWriting = writing_.has_value();
    endWriting();
    chooseBlur(std::nullopt);
    if (wasWriting && !markAt<Words>(at)) {
        return;  // this click only says that the words are done
    }
    making_ = Making{.from = at,
                     .to = at,
                     .held = tool_ == Tool::Text ? markAt<Words>(at) : tool_ == Tool::Blur ? markAt<Blur>(at) : std::nullopt};
}

void DrawWindow::moveTo(Point at, bool isEven) {
    if (making_ && tool_) {
        making_->to = !isEven || tool_ == Tool::Text ? at : tool_ == Tool::Arrow ? evenArrow(making_->from, at) : evenBox(making_->from, at);
        showMaking();
    }
}

void DrawWindow::letGo() {
    if (!making_ || !tool_) {
        return;
    }
    const Making made = *std::exchange(making_, std::nullopt);
    const double reach = ClickReach / static_cast<double>(room_.ZoomFactor());
    const bool isClick = std::hypot(made.to.x - made.from.x, made.to.y - made.from.y) < reach;
    showMaking();
    switch (*tool_) {
        case Tool::Arrow:
            if (!isClick) {
                addLine(Tool::Arrow, arrowLine(made.from, made.to, penOf(Tool::Arrow).second));
            }
            break;
        case Tool::Box:
            if (!isClick) {
                addLine(Tool::Box, boxLine(made.from, made.to));
            }
            break;
        case Tool::Blur:
            if (isClick) {
                chooseBlur(made.held);
            } else {
                std::random_device chance;
                step([&] { drawing_.blur(Rect::between(made.from, made.to), static_cast<std::uint64_t>(chance()) << 32 | chance()); });
            }
            break;
        default: {
            Words words;
            if (made.held) {
                words = std::get<Words>(drawing_.now().marks[*made.held]);
                if (!isClick) {
                    words.at = {words.at.x + made.to.x - made.from.x, words.at.y + made.to.y - made.from.y};
                    step([&] { drawing_.rewrite(*made.held, words); });
                    break;
                }
            } else {
                const auto [color, size] = penOf(Tool::Text);
                // The pointer is in the middle of the line, as it is over words that are there.
                words = {.at = {made.to.x, made.to.y - size * 2 / 3}, .text = {}, .color = color, .size = size};
            }
            beginWriting(words, made.held);
            break;
        }
    }
}

void DrawWindow::drag(Point from, Point to, bool isEven) {
    press(from);
    moveTo(to, isEven);
    letGo();
}

// What there would be if the button was let go now.
void DrawWindow::showMaking() {
    const double unit = 1 / static_cast<double>(room_.ZoomFactor());
    const bool isLine = making_ && (tool_ == Tool::Arrow || tool_ == Tool::Box);
    line_.Visibility(visibleIf(isLine));
    if (isLine) {
        const auto [color, width] = penOf(*tool_);
        const bool isBox = tool_ == Tool::Box;
        const xaml::Media::PointCollection points;
        for (const Spot& spot : isBox ? boxLine(making_->from, making_->to) : arrowLine(making_->from, making_->to, width)) {
            points.Append({spot.x, spot.y});
        }
        line_.Points(points);
        line_.Stroke(xaml::Media::SolidColorBrush(toColor(color)));
        line_.StrokeThickness(width);
        const auto cap = isBox ? xaml::Media::PenLineCap::Square : xaml::Media::PenLineCap::Round;
        line_.StrokeStartLineCap(cap);
        line_.StrokeEndLineCap(cap);
        line_.StrokeLineJoin(isBox ? xaml::Media::PenLineJoin::Miter : xaml::Media::PenLineJoin::Round);
    }
    std::optional<Rect> around;
    if (making_ && tool_ == Tool::Blur) {
        around = Rect::between(making_->from, making_->to).intersected(drawing_.picture());
    } else if (making_ && tool_ == Tool::Text && making_->held) {
        around = boundsOf(drawing_.now().marks[*making_->held], strokeOf(), drawing_.picture().right, fonts_)
                     .moved(making_->to.x - making_->from.x, making_->to.y - making_->from.y);
    } else if (chosenBlur_) {
        around = std::get<Blur>(drawing_.now().marks[*chosenBlur_]).area;
    }
    frame_.Visibility(visibleIf(around.has_value()));
    if (around) {
        frame_.StrokeThickness(2 * unit);
        place(frame_, around->left, around->top, around->width(), around->height());
    }
    removeBlur_.Visibility(visibleIf(chosenBlur_.has_value()));
    if (chosenBlur_) {
        constexpr double Side = 28;
        const double size = Side * unit;
        place(removeBlur_, std::max<double>(around->left, around->right - size), around->top, size, size);
        removeBlur_.MinWidth(0);
        removeBlur_.Content().as<xaml::Controls::FontIcon>().FontSize(12 * unit);
    }
}

void DrawWindow::addLine(Tool tool, std::span<const Spot> points) {
    if (points.empty()) {
        return;
    }
    const auto [color, width] = penOf(tool);
    InkDrawingAttributes how;
    how.Color(toColor(color));
    how.Size({static_cast<float>(width), static_cast<float>(width)});
    how.PenTip(tool == Tool::Box ? PenTipShape::Rectangle : PenTipShape::Circle);
    how.IgnorePressure(true);
    how.FitToCurve(false);
    InkStrokeBuilder builder;
    builder.SetDefaultDrawingAttributes(how);
    const auto through = winrt::single_threaded_vector<InkPoint>();
    for (const Spot& spot : points) {
        through.Append(InkPoint({spot.x, spot.y}, 0.5f));
    }
    draw(winrt::single_threaded_vector<InkStroke>(
        {builder.CreateStrokeFromInkPoints(through, winrt::Windows::Foundation::Numerics::float3x2::identity())}));
}

// ---- words

void DrawWindow::beginWriting(const Words& words, std::optional<std::size_t> instead) {
    const auto pen = buttonOf(Tool::Text).as<InkToolbarPenButton>();
    if (instead) {
        // The menu of the tool speaks of these words now.
        pen.SelectedStrokeWidth(words.size);
        for (std::uint32_t i = 0; pen.Palette() && i < pen.Palette().Size(); ++i) {
            const auto brush = pen.Palette().GetAt(i).try_as<xaml::Media::SolidColorBrush>();
            if (brush && brush.Color() == toColor(words.color)) {
                pen.SelectedBrushIndex(static_cast<int>(i));
            }
        }
    }
    const auto box = xaml::Markup::XamlReader::Load(WritingMarkup).as<xaml::Controls::TextBox>();
    AutomationProperties::SetName(box, winrt::hstring(text(Text::TextTool)));
    box.FontFamily(xaml::Media::FontFamily(look::font::Words));
    box.MaxWidth(std::max(24, drawing_.picture().right - words.at.x));
    box.Text(words.text);
    box.SelectionStart(static_cast<int>(words.text.size()));
    xaml::Controls::Canvas::SetLeft(box, words.at.x);
    xaml::Controls::Canvas::SetTop(box, words.at.y);
    // The box has another color for each of its states.
    for (const wchar_t* const state : {L"TextControlForeground", L"TextControlForegroundPointerOver", L"TextControlForegroundFocused"}) {
        box.Resources().Insert(winrt::box_value(state), writingColor_);
    }
    box.Foreground(writingColor_);
    box.Loaded([](const auto& loaded, const auto&) { loaded.template as<xaml::Controls::Control>().Focus(xaml::FocusState::Programmatic); });
    part<xaml::Controls::Canvas>(content_, L"Making").Children().Append(box);
    writing_ = Writing{.at = words.at,
                       .instead = instead,
                       .box = box,
                       .changed = box.TextChanged(winrt::auto_revoke, [this](const auto&, const auto&) { showButtons(); })};
    showWriting();
    showMarks();
}

void DrawWindow::showWriting() const {
    if (writing_) {
        const auto [color, size] = penOf(Tool::Text);
        writing_->box.FontSize(size);
        writingColor_.Color(toColor(color));
    }
}

Words DrawWindow::written() const {
    const auto [color, size] = penOf(Tool::Text);
    std::wstring words(writing_->box.Text());
    std::ranges::replace(words, L'\r', L'\n');
    words.erase(words.find_last_not_of(L" \n\t") + 1);
    return {.at = writing_->at, .text = std::move(words), .color = color, .size = size};
}

void DrawWindow::endWriting() {
    if (!writing_) {
        return;
    }
    Words words = written();
    const Writing done = std::move(*writing_);
    writing_.reset();
    const auto children = part<xaml::Controls::Canvas>(content_, L"Making").Children();
    if (std::uint32_t place = 0; children.IndexOf(done.box, place)) {
        children.RemoveAt(place);
    }
    room_.Focus(xaml::FocusState::Programmatic);
    step([&] { done.instead ? drawing_.rewrite(*done.instead, std::move(words)) : drawing_.write(std::move(words)); });
    showMarks();  // also if nothing has changed, since the old words come back
}

void DrawWindow::type(std::wstring_view words) {
    if (writing_) {
        writing_->box.Text(words);
    }
}

// ---- taking something away

void DrawWindow::chooseBlur(std::optional<std::size_t> which) {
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

Rect DrawWindow::chosenBlurPlace() const {
    return chosenBlur_ ? std::get<Blur>(drawing_.now().marks[*chosenBlur_]).area : Rect{};
}

// Windows' eraser takes the strokes that it knows. This is for everything else.
void DrawWindow::eraseAt(Point at, bool isPress) {
    const auto& marks = drawing_.now().marks;
    const auto isGround = groundOf(drawing_.now(), [&](const Mark& mark) { return boundsOf(mark, strokeOf(), drawing_.picture().right, fonts_); });
    for (std::size_t i = marks.size(); i-- > 0;) {
        const auto* const stroke = std::get_if<StrokeNumber>(&marks[i]);
        const bool isHere = stroke ? isNear(strokes_[*stroke], at) : boundsOf(marks[i], strokeOf(), drawing_.picture().right, fonts_).contains(at);
        if (!isHere) {
            continue;
        }
        if (stroke && !isGround[i]) {
            return;  // it takes that one itself, and the next touch what lies below
        }
        // A blur hides something, so rubbing over it isn't enough.
        if (isPress || !std::holds_alternative<Blur>(marks[i])) {
            step([&] { drawing_.remove(i); });
        }
        return;
    }
}

// ---- the sheet and the frame for cropping

void DrawWindow::showSheet() {
    // While the frame is chosen the whole snip shows, so that it can also get larger again.
    const Rect seen = cropping_ ? drawing_.picture() : drawing_.now().crop;
    const auto shown = part<xaml::Controls::Grid>(content_, L"Shown");
    shown.Width(seen.width());
    shown.Height(seen.height());
    xaml::Media::RectangleGeometry inside;
    inside.Rect({0, 0, static_cast<float>(seen.width()), static_cast<float>(seen.height())});
    shown.Clip(cropping_ ? nullptr : inside);  // the handles of the frame reach a little over the edge
    const auto sheet = part<xaml::Controls::Canvas>(content_, L"Sheet");
    sheet.Width(drawing_.picture().width());
    sheet.Height(drawing_.picture().height());
    xaml::Media::TranslateTransform shift;
    shift.X(-seen.left);
    shift.Y(-seen.top);
    sheet.RenderTransform(shift);

    part<xaml::UIElement>(content_, L"UsualRow").Visibility(visibleIf(!cropping_));
    part<xaml::UIElement>(content_, L"CropRow").Visibility(visibleIf(cropping_.has_value()));
    ink_.InkPresenter().IsInputEnabled(!cropping_);
    showCropFrame();
}

void DrawWindow::bindCropFrame() {
    const auto frame = part<xaml::Controls::Canvas>(content_, L"CropFrame");
    place(frame, 0, 0, setup_.picture.width(), setup_.picture.height());
    const auto at = [frame](const xaml::Input::PointerRoutedEventArgs& pointer) {
        const auto position = pointer.GetCurrentPoint(frame).Position();
        return Point{static_cast<int>(std::lround(position.X)), static_cast<int>(std::lround(position.Y))};
    };
    const auto grip = [this](Point point) {
        return gripAt(*cropping_, point, std::max(1, static_cast<int>(GripReach / room_.ZoomFactor())));
    };
    frame.PointerPressed([this, frame, at, grip](const auto&, const auto& pointer) {
        const Point point = at(pointer);
        if (const auto held = cropping_ ? grip(point) : std::nullopt) {
            drag_ = {.from = *cropping_, .grip = *held, .start = point};
            frame.CapturePointer(pointer.Pointer());
            pointer.Handled(true);  // or the sheet would move under it
        }
    });
    frame.PointerMoved([this, at, grip](const auto&, const auto& pointer) {
        const Point point = at(pointer);
        if (drag_ && cropping_) {
            cropping_ = draggedCrop(drag_->from, drag_->grip, point.x - drag_->start.x, point.y - drag_->start.y,
                                    drawing_.picture());
            showCropFrame();
        } else if (cropping_) {
            controls::showCropCursor(grip(point));
        }
    });
    frame.PointerReleased([this, frame](const auto&, const auto& pointer) {
        drag_.reset();
        frame.ReleasePointerCapture(pointer.Pointer());
    });
    frame.PointerCaptureLost([this](const auto&, const auto&) { drag_.reset(); });
    frame.PointerExited([](const auto&, const auto&) { controls::showCropCursor(std::nullopt); });
}

void DrawWindow::dragCrop(CropGrip grip, int right, int down) {
    if (cropping_) {
        cropping_ = draggedCrop(*cropping_, grip, right, down, drawing_.picture());
        showCropFrame();
    }
}

void DrawWindow::showCropFrame() {
    if (!cropping_) {
        cropFrame_.hide();
        controls::showCropCursor(std::nullopt);
        AutomationProperties::SetName(room_, {});
        return;
    }
    const Rect& frame = *cropping_;
    const auto inSheet = [](const Rect& each) {
        return winrt::Windows::Foundation::Rect{static_cast<float>(each.left), static_cast<float>(each.top),
                                                static_cast<float>(each.width()), static_cast<float>(each.height())};
    };
    cropFrame_.show(inSheet(drawing_.picture()), inSheet(frame), 1 / static_cast<double>(room_.ZoomFactor()));
    const std::wstring width = std::to_wstring(frame.width());
    const std::wstring height = std::to_wstring(frame.height());
    part<xaml::Controls::TextBlock>(content_, L"CropWords").Text(text(Text::AreaSize, {width, height}));
    AutomationProperties::SetName(room_, winrt::hstring(text(Text::CropArea, {width, height})));
}

// Real size, or smaller if there isn't room for that.
void DrawWindow::fit() {
    const Rect seen = cropping_ ? drawing_.picture() : drawing_.now().crop;
    if (!room_.XamlRoot() || room_.ActualWidth() <= 0) {
        return;
    }
    const double real = 1 / room_.XamlRoot().RasterizationScale();
    const double across = (room_.ActualWidth() - 2 * Margin) / seen.width();
    const double along = (room_.ActualHeight() - 2 * Margin) / seen.height();
    const double zoom = std::clamp(std::min({real, across, along}), 0.1, 8.0);
    room_.ChangeView(nullptr, nullptr, static_cast<float>(zoom), true);
}

// ---- saving

// Windows can fail in the middle of it, for a very large snip or with little memory. The drawing is
// still there then, so it is only told.
DrawLife::Written DrawWindow::write(const Sheet& sheet) const {
    try {
        return setup_.write(drawnOn(setup_.picture, strokeOf(), sheet));
    } catch (...) {
        return std::nullopt;
    }
}

bool DrawWindow::hear(const link::Message& message) {
    if (message.what == link::Message::What::ShowEditor && message.isSnip && message.recording == setup_.snip) {
        bringForward();
        return true;
    }
    const bool isOurs = life_.hear(message);
    if (isOurs) {
        goOn();
    }
    return isOurs;
}

void DrawWindow::goOn() {
    if (const auto next = life_.goOn(now())) {
        timer_.Interval(*next - now());
        timer_.Start();
    }
    showButtons();
    showProblem();
}

void DrawWindow::answer(DrawLife::Answer answer) {
    isAsking_ = false;
    life_.answered(answer, now());
    goOn();
}

void DrawWindow::showButtons() const {
    for (const Button& each : Buttons) {
        part<xaml::Controls::Control>(content_, each.name).IsEnabled(isOn(each.command));
    }
    const std::wstring& path = life_.place();
    window_.setTitle(path.empty() ? std::wstring(text(Text::Draw)) : folderName(path));
}

void DrawWindow::showProblem() const {
    const auto& problem = life_.problem();
    part<xaml::UIElement>(content_, L"Problem").Visibility(visibleIf(problem.has_value()));
    if (problem) {
        const bool isCopy = problem->what == DrawLife::Trouble::CouldNotCopy;
        std::wstring words(text(isCopy ? Text::CouldNotCopySnip : Text::ChangesNotSaved));
        words += L" ";
        words += problem->why ? reasonOf(*problem->why, {}) : std::wstring(text(Text::TryAgain));
        part<xaml::Controls::TextBlock>(content_, L"ProblemWords").Text(words);
    }
}

// ---- the pen that was used last

namespace {

constexpr std::pair<InkToolbarTool, const wchar_t*> WindowsPens[] = {
    {InkToolbarTool::BallpointPen, L"Pen"},
    {InkToolbarTool::Pencil, L"Pencil"},
    {InkToolbarTool::Highlighter, L"Highlighter"},
};
constexpr std::pair<DrawWindow::Tool, const wchar_t*> OwnPens[] = {
    {DrawWindow::Tool::Arrow, L"Arrow"},
    {DrawWindow::Tool::Box, L"Box"},
    {DrawWindow::Tool::Text, L"Text"},
};
constexpr std::uint32_t FirstOwn = 100;  // as it is stored. Windows' own have small numbers

// The place in the palette that comes nearest.
int nearestTo(const xaml::Media::BrushCollection& palette, winrt::Windows::UI::Color wanted) {
    int nearest = 0;
    int least = 3 * 256;
    for (std::uint32_t i = 0; i < palette.Size(); ++i) {
        if (const auto brush = palette.GetAt(i).try_as<xaml::Media::SolidColorBrush>()) {
            const auto color = brush.Color();
            const int away = std::abs(color.R - wanted.R) + std::abs(color.G - wanted.G) + std::abs(color.B - wanted.B);
            if (away < least) {
                least = away;
                nearest = static_cast<int>(i);
            }
        }
    }
    return nearest;
}

}  // namespace

std::vector<std::pair<InkToolbarPenButton, std::wstring>> DrawWindow::pens() const {
    std::vector<std::pair<InkToolbarPenButton, std::wstring>> all;
    for (const auto& [tool, name] : WindowsPens) {
        if (const auto pen = tools_.GetToolButton(tool).try_as<InkToolbarPenButton>()) {
            all.emplace_back(pen, name);
        }
    }
    for (const auto& [tool, name] : OwnPens) {
        if (const auto pen = buttonOf(tool) ? buttonOf(tool).try_as<InkToolbarPenButton>() : nullptr) {
            all.emplace_back(pen, name);
        }
    }
    return all;
}

void DrawWindow::loadPen() {
    isPenLoaded_ = true;
    // Ours have the colors of Windows' own pen, and begin with red, which is seen on nearly everything.
    const auto windowsPen = tools_.GetToolButton(InkToolbarTool::BallpointPen).try_as<InkToolbarPenButton>();
    for (const auto& [tool, name] : OwnPens) {
        const auto pen = buttonOf(tool) ? buttonOf(tool).try_as<InkToolbarPenButton>() : nullptr;
        if (!pen || !windowsPen || !windowsPen.Palette()) {
            continue;
        }
        const xaml::Media::BrushCollection palette;
        for (const auto& brush : windowsPen.Palette()) {
            palette.Append(brush);
        }
        const bool isText = tool == Tool::Text;
        pen.Palette(palette);
        pen.MinStrokeWidth(isText ? 10 : 1);
        pen.MaxStrokeWidth(isText ? 96 : 24);
        pen.SelectedBrushIndex(nearestTo(palette, toColor(0xE81123)));
        pen.SelectedStrokeWidth(isText ? std::min(96, MulDiv(Newest, static_cast<int>(GetDpiForSystem()), USER_DEFAULT_SCREEN_DPI)) : 4);
    }

    const auto read = [this](const std::wstring& name) { return readUserNumber(setup_.registry.c_str(), name.c_str()); };
    for (const auto& [pen, name] : pens()) {
        const auto color = read(name + L"Color");
        const auto width = read(name + L"Width");
        const auto colors = pen.Palette() ? pen.Palette().Size() : 0;
        if (color && *color < colors) {
            pen.SelectedBrushIndex(static_cast<int>(*color));
        }
        if (width && *width >= pen.MinStrokeWidth() && *width <= pen.MaxStrokeWidth()) {
            pen.SelectedStrokeWidth(*width);
        }
    }
    const auto last = read(L"Tool");
    for (const auto& [tool, name] : WindowsPens) {
        if (last == static_cast<std::uint32_t>(tool)) {
            tools_.ActiveTool(tools_.GetToolButton(tool));
        }
    }
    for (const auto& [tool, name] : OwnPens) {
        if (last == FirstOwn + static_cast<std::uint32_t>(tool) && buttonOf(tool)) {
            tools_.ActiveTool(buttonOf(tool));
        }
    }
    useTool();
}

void DrawWindow::savePen() const {
    if (!isPenLoaded_) {
        return;  // it was closed at once
    }
    const auto write = [this](const std::wstring& name, std::uint32_t value) {
        RegSetKeyValueW(HKEY_CURRENT_USER, setup_.registry.c_str(), name.c_str(), REG_DWORD, &value, sizeof value);
    };
    for (const auto& [pen, name] : pens()) {
        write(name + L"Color", static_cast<std::uint32_t>(pen.SelectedBrushIndex()));
        write(name + L"Width", static_cast<std::uint32_t>(std::lround(pen.SelectedStrokeWidth())));
    }
    if (tool_) {
        write(L"Tool", FirstOwn + static_cast<std::uint32_t>(*tool_));
    } else if (const auto active = tools_.ActiveTool()) {
        write(L"Tool", static_cast<std::uint32_t>(active.ToolKind()));
    }
}

}  // namespace snip::draw

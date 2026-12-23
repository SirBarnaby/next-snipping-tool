#include "draw/DrawWindow.h"

#include "core/FileNames.h"
#include "draw/Markup.h"
#include "text/Text.h"
#include "win/Clock.h"

#include <winrt/Windows.System.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.UI.Core.h>
#include <winrt/Windows.UI.Input.h>
#include <winrt/Windows.UI.Xaml.Media.Imaging.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

namespace snip::draw {

namespace {

namespace xaml = controls::xaml;
using winrt::Windows::System::VirtualKey;
using winrt::Windows::UI::Core::CoreCursor;
using winrt::Windows::UI::Core::CoreCursorType;
using winrt::Windows::UI::Core::CoreInputDeviceTypes;
using xaml::Automation::AutomationProperties;
using xaml::Controls::InkToolbarPenButton;
using xaml::Controls::InkToolbarTool;

constexpr double GripSize = 12;  // on the screen, whatever the zoom
constexpr double Margin = 24;    // around the snip

template <typename Control>
Control part(const xaml::FrameworkElement& window, std::wstring_view name) {
    return window.FindName(winrt::hstring(name)).as<Control>();
}

xaml::Visibility visibleIf(bool shows) {
    return shows ? xaml::Visibility::Visible : xaml::Visibility::Collapsed;
}

DrawLife::Time now() {
    return std::chrono::duration_cast<DrawLife::Time>(snip::now());
}

bool isDown(VirtualKey key) {
    return GetKeyState(static_cast<int>(key)) < 0;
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
    return {std::clamp(scaled(picture.width()) + 80, 760, 1280), std::clamp(scaled(picture.height()) + 150, 480, 820)};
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

void setCursor(std::optional<CropGrip> grip) {
    if (const auto window = winrt::Windows::UI::Core::CoreWindow::GetForCurrentThread()) {
        window.PointerCursor(CoreCursor(grip ? cursorFor(*grip) : CoreCursorType::Arrow, 0));
    }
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
      window_({.title = {}, .size = roomFor(setup_.picture), .least = {680, 420}, .unseen = setup_.isUnseen}),
      content_(xaml::Markup::XamlReader::Load(WindowMarkup).as<xaml::FrameworkElement>()),
      ink_(part<xaml::Controls::InkCanvas>(content_, L"Ink")),
      tools_(part<xaml::Controls::InkToolbar>(content_, L"Tools")),
      room_(part<xaml::Controls::ScrollViewer>(content_, L"Room")),
      drawing_(wholeOf(setup_.picture)),
      life_(drawing_, setup_.snip, setup_.saved,
            {.write = [this](const Sheet& sheet) { return setup_.write(withInk(setup_.picture, strokesOf(sheet), sheet.crop)); },
             .remove = setup_.remove,
             .isAppThere = setup_.isAppThere,
             .send = setup_.send,
             .startApp = setup_.startApp,
             .askToSave = [this] { askToSave(); },
             // Not at once, because this may come from inside a click in the window.
             .end = [this] { isEnding_ = true; PostMessageW(window_.window(), WM_NULL, 0, 0); }}) {
    const auto picture = part<xaml::Controls::Image>(content_, L"Picture");
    xaml::Media::Imaging::WriteableBitmap bitmap(static_cast<int>(setup_.picture.width()),
                                                 static_cast<int>(setup_.picture.height()));
    const Image shown = multipliedByAlpha(setup_.picture);
    std::memcpy(bitmap.PixelBuffer().data(), shown.pixels().data(), shown.pixels().size());
    picture.Source(bitmap);
    AutomationProperties::SetName(picture, winrt::hstring(text(Text::SnipName)));
    for (const xaml::FrameworkElement& each : {xaml::FrameworkElement(picture), xaml::FrameworkElement(ink_)}) {
        place(each, 0, 0, setup_.picture.width(), setup_.picture.height());
    }
    tools_.TargetInkCanvas(ink_);
    bind();
    bindCropFrame();
    window_.setContent(content_);
    tools_.Loaded([this](const auto&, const auto&) { loadPen(); });  // it has no pens before that
    step([] {});
}

DrawWindow::~DrawWindow() {
    timer_.Stop();
}

void DrawWindow::run() {
    window_.show();
    room_.Focus(xaml::FocusState::Programmatic);
    while (!isEnding_ && window_.step(INFINITE)) {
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
        if (!setup_.isUnseen) {  // tips have windows of their own, which would reach the screen
            xaml::Controls::ToolTipService::SetToolTip(
                button, winrt::box_value(winrt::hstring(keys.empty() ? words : text(Text::TooltipWithShortcut, {words, keys}))));
        }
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
            life_.close();
        }
        return false;  // it ends once nothing is needed any more
    });
    window_.onLookChanged([this](const WindowsLook&) {
        if (isFitted_) {
            fit();
        }
    });
}

void DrawWindow::run(Command command) {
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
        case Command::Save: return !cropping_ && (drawing_.isChanged() || life_.place().empty());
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
        return false;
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
    if (drawing_.now().strokes != before.strokes) {
        showInk();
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

Strokes DrawWindow::strokesOf(const Sheet& sheet) const {
    const auto strokes = winrt::single_threaded_vector<InkStroke>();
    for (const StrokeNumber number : sheet.strokes) {
        strokes.Append(strokes_[number]);
    }
    return strokes;
}

// Makes the sheet show what the drawing says. After a new stroke it does already.
void DrawWindow::showInk() {
    const auto container = ink_.InkPresenter().StrokeContainer();
    std::vector<StrokeNumber> there;
    for (const InkStroke& stroke : container.GetStrokes()) {
        const auto found = shown_.find(stroke.Id());
        there.push_back(found == shown_.end() ? static_cast<StrokeNumber>(-1) : found->second);
    }
    if (there == drawing_.now().strokes) {
        return;
    }
    // All of them again, since one that comes back has to get back to its place among the others.
    container.Clear();
    shown_.clear();
    const auto copies = winrt::single_threaded_vector<InkStroke>();
    for (const StrokeNumber number : drawing_.now().strokes) {
        const InkStroke copy = strokes_[number].Clone();
        shown_[copy.Id()] = number;
        copies.Append(copy);
    }
    container.AddStrokes(copies);
}

std::uint32_t DrawWindow::shownStrokes() const {
    return ink_.InkPresenter().StrokeContainer().GetStrokes().Size();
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
    shown.Clip(inside);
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
    constexpr int Sides = 8;  // four sides and four corners
    for (int i = 0; i < Sides; ++i) {
        const auto grip = xaml::Markup::XamlReader::Load(
                   LR"(<Ellipse xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation" Stroke="White"
                        Fill="{ThemeResource SystemControlHighlightAccentBrush}"/>)")
                   .as<xaml::Shapes::Ellipse>();
        frame.Children().Append(grip);
        grips_.push_back(grip);
    }
    const auto at = [frame](const xaml::Input::PointerRoutedEventArgs& pointer) {
        const auto position = pointer.GetCurrentPoint(frame).Position();
        return Point{static_cast<int>(std::lround(position.X)), static_cast<int>(std::lround(position.Y))};
    };
    const auto grip = [this](Point point) {
        return gripAt(*cropping_, point, std::max(1, static_cast<int>(GripSize / room_.ZoomFactor())));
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
            setCursor(grip(point));
        }
    });
    frame.PointerReleased([this, frame](const auto&, const auto& pointer) {
        drag_.reset();
        frame.ReleasePointerCapture(pointer.Pointer());
    });
    frame.PointerCaptureLost([this](const auto&, const auto&) { drag_.reset(); });
    frame.PointerExited([](const auto&, const auto&) { setCursor(std::nullopt); });
}

void DrawWindow::dragCrop(CropGrip grip, int right, int down) {
    if (cropping_) {
        cropping_ = draggedCrop(*cropping_, grip, right, down, drawing_.picture());
        showCropFrame();
    }
}

void DrawWindow::showCropFrame() const {
    const auto layer = part<xaml::Controls::Canvas>(content_, L"CropFrame");
    layer.Visibility(visibleIf(cropping_.has_value()));
    if (!cropping_) {
        setCursor(std::nullopt);
        return;
    }
    const Rect& frame = *cropping_;
    xaml::Media::GeometryGroup shape;
    shape.FillRule(xaml::Media::FillRule::EvenOdd);
    for (const Rect& each : {drawing_.picture(), frame}) {
        xaml::Media::RectangleGeometry rectangle;
        rectangle.Rect({static_cast<float>(each.left), static_cast<float>(each.top), static_cast<float>(each.width()),
                        static_cast<float>(each.height())});
        shape.Children().Append(rectangle);
    }
    part<xaml::Shapes::Path>(content_, L"CutOff").Data(shape);

    // Lines and handles keep their size on the screen.
    const double one = 1 / static_cast<double>(room_.ZoomFactor());
    const auto edge = part<xaml::Shapes::Rectangle>(content_, L"FrameEdge");
    edge.StrokeThickness(one);
    place(edge, frame.left, frame.top, frame.width(), frame.height());
    std::size_t next = 0;
    for (const double down : {0.0, 0.5, 1.0}) {
        for (const double right : {0.0, 0.5, 1.0}) {
            if (right == 0.5 && down == 0.5) {
                continue;
            }
            const auto& grip = grips_[next++];
            grip.StrokeThickness(2 * one);
            place(grip, frame.left + frame.width() * right - GripSize * one / 2,
                  frame.top + frame.height() * down - GripSize * one / 2, GripSize * one, GripSize * one);
        }
    }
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

void DrawWindow::askToSave() {
    isAsking_ = true;
    if (setup_.isUnseen) {
        return;  // a test answers
    }
    xaml::Controls::ContentDialog question;
    question.XamlRoot(window_.root().XamlRoot());
    question.RequestedTheme(window_.root().RequestedTheme());
    question.Content(winrt::box_value(winrt::hstring(text(Text::SaveSnipQuestion))));
    question.PrimaryButtonText(winrt::hstring(text(Text::Save)));
    question.SecondaryButtonText(winrt::hstring(text(Text::DontSave)));
    question.CloseButtonText(winrt::hstring(text(Text::Cancel)));
    question.DefaultButton(xaml::Controls::ContentDialogButton::Primary);
    question.ShowAsync().Completed([this](const auto& shown, const auto&) {
        using Result = xaml::Controls::ContentDialogResult;
        const Result result = shown.GetResults();
        answer(result == Result::Primary     ? DrawLife::Answer::Save
               : result == Result::Secondary ? DrawLife::Answer::DontSave
                                             : DrawLife::Answer::Cancel);
    });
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

constexpr std::pair<InkToolbarTool, const wchar_t*> Pens[] = {
    {InkToolbarTool::BallpointPen, L"Pen"},
    {InkToolbarTool::Pencil, L"Pencil"},
    {InkToolbarTool::Highlighter, L"Highlighter"},
};

}  // namespace

void DrawWindow::loadPen() {
    isPenLoaded_ = true;
    const auto read = [this](const std::wstring& name) { return readUserNumber(setup_.registry.c_str(), name.c_str()); };
    for (const auto& [tool, name] : Pens) {
        const auto pen = tools_.GetToolButton(tool).try_as<InkToolbarPenButton>();
        if (!pen) {
            continue;
        }
        const auto color = read(std::wstring(name) + L"Color");
        const auto width = read(std::wstring(name) + L"Width");
        const auto colors = pen.Palette() ? pen.Palette().Size() : 0;
        if (color && *color < colors) {
            pen.SelectedBrushIndex(static_cast<int>(*color));
        }
        if (width && *width >= pen.MinStrokeWidth() && *width <= pen.MaxStrokeWidth()) {
            pen.SelectedStrokeWidth(*width);
        }
    }
    const auto last = read(L"Tool");
    if (const auto known = std::ranges::find_if(Pens, [&](const auto& pen) { return last == static_cast<std::uint32_t>(pen.first); });
        known != std::end(Pens)) {
        tools_.ActiveTool(tools_.GetToolButton(known->first));
    }
}

void DrawWindow::savePen() const {
    if (!isPenLoaded_) {
        return;  // it was closed at once
    }
    const auto write = [this](const std::wstring& name, std::uint32_t value) {
        RegSetKeyValueW(HKEY_CURRENT_USER, setup_.registry.c_str(), name.c_str(), REG_DWORD, &value, sizeof value);
    };
    for (const auto& [tool, name] : Pens) {
        if (const auto pen = tools_.GetToolButton(tool).try_as<InkToolbarPenButton>()) {
            write(std::wstring(name) + L"Color", static_cast<std::uint32_t>(pen.SelectedBrushIndex()));
            write(std::wstring(name) + L"Width", static_cast<std::uint32_t>(std::lround(pen.SelectedStrokeWidth())));
        }
    }
    if (const auto active = tools_.ActiveTool()) {
        write(L"Tool", static_cast<std::uint32_t>(active.ToolKind()));
    }
}

}  // namespace snip::draw

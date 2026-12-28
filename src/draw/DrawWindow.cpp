#include "draw/DrawWindow.h"

#include "controls/Parts.h"
#include "core/FileNames.h"
#include "draw/Markup.h"
#include "theme/Look.h"
#include "text/Text.h"
#include "win/Clock.h"
#include "win/EvenIfItFails.h"

#include <winrt/Windows.UI.Input.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace snip::draw {

namespace {

namespace xaml = controls::xaml;
using controls::isDown;
using controls::place;
using controls::toColor;
using controls::part;
using controls::visibleIf;
using winrt::Windows::System::VirtualKey;
using winrt::Windows::UI::Core::CoreInputDeviceTypes;
using xaml::Automation::AutomationProperties;
using xaml::Controls::InkToolbarPenButton;
using xaml::Controls::InkToolbarTool;

constexpr double GripReach = 12;  // on the screen, whatever the zoom
constexpr double Margin = 24;    // around the snip
constexpr int WordsAtFirst = 24;  // their size, at 100%

DrawLife::Time now() {
    return std::chrono::duration_cast<DrawLife::Time>(snip::now());
}

// So large that the snip fits in at its real size, but no larger than a usual window.
ui::Size roomFor(const Image& picture) {
    const auto scaled = [](std::uint32_t pixels) { return static_cast<int>(pixels * 96 / GetDpiForSystem()); };
    return {std::clamp(scaled(picture.width()) + 80, 860, 1280), std::clamp(scaled(picture.height()) + 150, 480, 820)};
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
    {L"SaveAs", DrawWindow::Command::SaveAs, Text::SaveAs, L"Shift+S"},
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
      drawing_(setup_.picture.whole(), setup_.isChanged),
      life_(drawing_, setup_.snip, setup_.saved,
            {.write = [this](const Sheet& sheet) { return write(sheet); },
             .remove = setup_.remove,
             .isAppThere = setup_.isAppThere,
             .send = setup_.send,
             .startApp = setup_.startApp,
             .choosePlace = [this](const std::wstring& place) { return choosePlace(place); },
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
      painter_(setup_.picture),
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
    fitBars(window_.look().textPercent);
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
    *isThere_ = false;
    evenIfItFails([this] { timer_.Stop(); });
}

void DrawWindow::run() {
    window_.show();
    while (!isEnding_ && window_.step(INFINITE)) {
        if (const auto given = std::exchange(given_, std::nullopt)) {
            answer(*given);
        }
        if (const auto command = std::exchange(toSave_, std::nullopt)) {
            save(*command);
        }
    }
    savePen();
}

// ---- what the person does

void DrawWindow::bind() {
    const auto presenter = ink_.InkPresenter();
    presenter.InputDeviceTypes(hasPenToDrawWith() ? CoreInputDeviceTypes::Mouse | CoreInputDeviceTypes::Pen
                                      : CoreInputDeviceTypes::Mouse | CoreInputDeviceTypes::Pen | CoreInputDeviceTypes::Touch);
    // As they will be in the file, also in high contrast.
    presenter.HighContrastAdjustment(winrt::Windows::UI::Input::Inking::InkHighContrastAdjustment::UseOriginalColors);
    presenter.StrokesCollected([this](const auto&, const auto& what) { step([&] { takeStrokes(what.Strokes()); }); });
    presenter.StrokesErased([this](const auto&, const auto& what) {
        windowsErasedAt_ = snip::now();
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
    content_.PreviewKeyDown([this](const auto&, const auto& key) { hearKey(key); });
    window_.onKey([this](const auto& key) { hearKey(key); });
    room_.SizeChanged([this](const auto&, const auto&) {
        if (isFitted_) {
            fit();
        }
    });
    room_.ViewChanged([this](const auto&, const auto&) {
        showCropFrame();
        showMaking();  // the frame and the button keep their size on the screen
    });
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
    window_.onLookChanged([this](const WindowsLook& look) {
        fitBars(look.textPercent);
        if (isFitted_) {
            fit();
        }
    });
}

// A finger moves the sheet if there is one. Otherwise it has to draw.
bool DrawWindow::hasPenToDrawWith() noexcept {
    return (GetSystemMetrics(SM_DIGITIZER) & (NID_INTEGRATED_PEN | NID_EXTERNAL_PEN)) != 0;
}

void DrawWindow::fitBars(int textPercent) {
    for (const wchar_t* const name : {L"Results", L"CropChoices"}) {
        controls::fitToWords(part<xaml::Controls::CommandBar>(content_, name), textPercent);
    }
}

void DrawWindow::hearKey(const xaml::Input::KeyRoutedEventArgs& key) {
    const auto focused = content_.XamlRoot() ? xaml::Input::FocusManager::GetFocusedElement(content_.XamlRoot()) : nullptr;
    const bool isForButton =
        key.Key() == VirtualKey::Enter && focused && focused.try_as<xaml::Controls::Primitives::ButtonBase>();
    if (writing_ && focused && focused.try_as<xaml::Controls::TextBox>()) {
        // Everything else belongs to the words.
        const bool isDone = key.Key() == VirtualKey::Escape;
        if (isDone) {
            endWriting();
        }
        // AltGr counts as Ctrl and Alt, and writes a letter on many keyboards.
        key.Handled(isDone || (key.Key() == VirtualKey::S && isDown(VirtualKey::Control) && !isDown(VirtualKey::Menu) &&
                               press(key.Key(), true, isDown(VirtualKey::Shift))));
        return;
    }
    if (!isForButton && !isDown(VirtualKey::Menu)) {
        key.Handled(press(key.Key(), isDown(VirtualKey::Control), isDown(VirtualKey::Shift)));
    }
}

void DrawWindow::run(Command command) {
    endWriting();
    if (!isOn(command)) {
        return;
    }
    switch (command) {
        case Command::Undo: step([this] { drawing_.undo(); }); break;
        case Command::Redo: step([this] { drawing_.redo(); }); break;
        case Command::Crop:
            chooseBlur(std::nullopt);
            step([this] { cropping_ = drawing_.now().crop; });
            break;
        case Command::Done: step([this] { drawing_.cropTo(*std::exchange(cropping_, std::nullopt)); }); break;
        case Command::Cancel: step([this] { cropping_.reset(); }); break;
        case Command::Copy: life_.copy(now()); goOn(); break;
        case Command::Save:
        case Command::SaveAs:
            if (setup_.isUnseen) {
                save(command);
            } else {
                // Not from inside the click or the key, since Windows' own window can open now.
                toSave_ = command;
                PostMessageW(window_.window(), WM_NULL, 0, 0);
            }
            break;
        default: break;
    }
}

void DrawWindow::save(Command command) {
    command == Command::Save ? life_.save(now()) : life_.saveAs(now());
    goOn();
}

std::optional<std::wstring> DrawWindow::choosePlace(const std::wstring& place) const {
    try {
        return setup_.choosePlace(window_.window(), place);
    } catch (const std::exception&) {
        MessageBeep(MB_ICONWARNING);  // Windows couldn't open it. The drawing is still here
        return std::nullopt;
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
            case VirtualKey::S: run(shift ? Command::SaveAs : Command::Save); return true;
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
        // What they speak of may be gone.
        making_.reset();
        chosenBlur_.reset();
        showMaking();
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
    // Words that are being changed are in the box for that.
    const Sheet sheet = writing_ && writing_->instead ? without(drawing_.now(), *writing_->instead) : drawing_.now();
    const Layers layers = layersOf(sheet, [&](const Mark& mark) { return boundsOf(mark); });

    std::vector<StrokeNumber> strokes;
    for (const std::size_t i : layers.strokes) {
        strokes.push_back(std::get<StrokeNumber>(sheet.marks[i]));
    }
    showInk(strokes);

    std::vector<Mark> ground;
    for (const std::size_t i : layers.ground) {
        ground.push_back(sheet.marks[i]);
    }
    if (ground != groundMarks_) {
        if (!ground.empty()) {
            controls::copyInto(ground_, painter_.shown(strokeOf(), {.marks = ground, .crop = drawing_.picture()}));
        }
        part<xaml::Controls::Image>(content_, L"Picture").Source(ground.empty() ? page_ : ground_);
        groundMarks_ = std::move(ground);
    }

    const auto wordsAt = [&](std::size_t i) -> const Words& { return std::get<Words>(sheet.marks[i]); };
    if (!std::ranges::equal(layers.words, wordsShown_, {}, wordsAt, [](const auto& shown) -> const Words& { return shown.first; })) {
        const auto children = part<xaml::Controls::Canvas>(content_, L"Written").Children();
        children.Clear();
        auto before = std::exchange(wordsShown_, {});
        for (const std::size_t i : layers.words) {
            const Words& words = wordsAt(i);
            // Two can look just the same, and each needs a picture of its own.
            const auto known = std::ranges::find(before, words, [](const auto& shown) -> const Words& { return shown.first; });
            const auto picture = known != before.end() ? known->second : pictureOf(words);
            if (known != before.end()) {
                before.erase(known);
            }
            children.Append(picture);
            wordsShown_.emplace_back(words, picture);
        }
    }
}

xaml::Controls::Image DrawWindow::pictureOf(const Words& words) {
    const WrittenWords written = painter_.written(words);
    xaml::Media::Imaging::WriteableBitmap bitmap{nullptr};
    controls::copyInto(bitmap, written.picture);
    const xaml::Controls::Image image;
    image.Stretch(xaml::Media::Stretch::Fill);
    image.Source(bitmap);
    AutomationProperties::SetName(image, winrt::hstring(words.text));
    place(image, written.place.left, written.place.top, written.picture.width(), written.picture.height());
    return image;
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

std::uint32_t DrawWindow::shownWords() const {
    return part<xaml::Controls::Canvas>(content_, L"Written").Children().Size();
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
    const auto at = [frame](const xaml::Input::PointerRoutedEventArgs& pointer) { return controls::toPoint(pointer.GetCurrentPoint(frame).Position()); };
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
DrawLife::Written DrawWindow::write(const Sheet& sheet) {
    try {
        return setup_.write(painter_.drawn(strokeOf(), sheet));
    } catch (...) {
        return std::nullopt;
    }
}

bool DrawWindow::hear(const link::Message& message) {
    if (message.what == link::Message::What::ShowEditor && message.isSnip && message.recording == setup_.snip) {
        return bringForward();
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
constexpr wchar_t ColorName[] = L"Ink";    // after the name of the pen: 0xRRGGBB

}  // namespace

int DrawWindow::nearestTo(const winrt::Windows::Foundation::Collections::IVector<xaml::Media::Brush>& palette, winrt::Windows::UI::Color wanted) {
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

void DrawWindow::findPens() {
    for (const auto& [tool, name] : WindowsPens) {
        if (const auto pen = tools_.GetToolButton(tool).try_as<InkToolbarPenButton>()) {
            pens_.push_back({.button = pen, .name = name});
        }
    }
    for (const auto& [tool, name] : OwnPens) {
        if (const auto pen = buttonOf(tool).try_as<InkToolbarPenButton>()) {
            pens_.push_back({.button = pen, .name = name});
        }
    }
}

// As the menu of a pen opens in high contrast, Windows shows other colors there, chooses the first of them,
// and says so as if a person had done it. From then on only what changes while the menu is open counts.
void DrawWindow::colorChanged(std::size_t pen) {
    Pen& changed = pens_[pen];
    wasInHighContrast_ = wasInHighContrast_ || window_.look().highContrast;
    const auto brush = changed.button.SelectedBrush() ? changed.button.SelectedBrush().try_as<xaml::Media::SolidColorBrush>() : nullptr;
    if (brush && (changed.isMenuOpen || !wasInHighContrast_)) {
        const auto color = brush.Color();
        const auto now = static_cast<std::uint32_t>(color.R) << 16 | static_cast<std::uint32_t>(color.G) << 8 | color.B;
        changed.isNew = changed.isNew || now != changed.color;
        changed.color = now;
    }
    showWriting();
}

void DrawWindow::loadPen() {
    if (!pens_.empty()) {
        return;
    }
    findPens();
    // Ours have the colors of Windows' own pen, and begin with red, which is seen on nearly everything.
    const auto windowsPen = tools_.GetToolButton(InkToolbarTool::BallpointPen).try_as<InkToolbarPenButton>();
    for (const auto& [tool, name] : OwnPens) {
        const auto pen = buttonOf(tool).try_as<InkToolbarPenButton>();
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
        pen.SelectedStrokeWidth(isText ? std::min(96, look::scaled(WordsAtFirst, GetDpiForSystem())) : 4);
    }

    const auto read = [this](const std::wstring& name) { return readUserNumber(setup_.registry.c_str(), name.c_str()); };
    for (std::size_t i = 0; i < pens_.size(); ++i) {
        const InkToolbarPenButton pen = pens_[i].button;
        const std::wstring name = pens_[i].name;
        const auto color = read(name + ColorName);
        const auto place = read(name + L"Color");  // in the list, as it was stored at first
        const auto width = read(name + L"Width");
        const auto colors = pen.Palette() ? pen.Palette().Size() : 0;
        if (color && colors > 0) {
            pen.SelectedBrushIndex(nearestTo(pen.Palette(), toColor(*color)));
        } else if (place && *place < colors) {
            pen.SelectedBrushIndex(static_cast<int>(*place));
        }
        if (width && *width >= pen.MinStrokeWidth() && *width <= pen.MaxStrokeWidth()) {
            pen.SelectedStrokeWidth(*width);
        }
        pens_[i].isMenuOpen = true;  // this counts in high contrast too
        colorChanged(i);
        if (color) {
            pens_[i].color = *color & 0xFFFFFF;  // also one that isn't in the list right now
        }
        pens_[i].isNew = pens_[i].isMenuOpen = false;
        pen.RegisterPropertyChangedCallback(InkToolbarPenButton::SelectedBrushProperty(), [this, i](const auto&, const auto&) { colorChanged(i); });
        if (const auto menu = xaml::Controls::Primitives::FlyoutBase::GetAttachedFlyout(pen)) {
            // A moment later, when Windows is done with it.
            menu.Opened([this, i, isThere = isThere_, here = content_.Dispatcher()](const auto&, const auto&) {
                here.RunAsync(winrt::Windows::UI::Core::CoreDispatcherPriority::Low, [this, i, isThere] {
                    if (*isThere) {
                        pens_[i].isMenuOpen = true;
                    }
                });
            });
            menu.Closed([this, i, isThere = isThere_](const auto&, const auto&) {
                if (*isThere) {
                    pens_[i].isMenuOpen = false;
                }
            });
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
    if (pens_.empty()) {
        return;  // it was closed at once
    }
    const auto write = [this](const std::wstring& name, std::uint32_t value) {
        RegSetKeyValueW(HKEY_CURRENT_USER, setup_.registry.c_str(), name.c_str(), REG_DWORD, &value, sizeof value);
    };
    for (const Pen& pen : pens_) {
        if (pen.isNew) {
            write(pen.name + ColorName, pen.color);
        }
        write(pen.name + L"Width", static_cast<std::uint32_t>(std::lround(pen.button.SelectedStrokeWidth())));
    }
    if (tool_) {
        write(L"Tool", FirstOwn + static_cast<std::uint32_t>(*tool_));
    } else if (const auto active = tools_.ActiveTool()) {
        write(L"Tool", static_cast<std::uint32_t>(active.ToolKind()));
    }
}

}  // namespace snip::draw

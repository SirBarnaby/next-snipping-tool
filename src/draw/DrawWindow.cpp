#include "draw/DrawWindow.h"

#include "controls/ArrowKeys.h"
#include "controls/Parts.h"
#include "core/FileNames.h"
#include "draw/Markup.h"
#include "marks/InkStrokes.h"
#include "marks/MarkName.h"
#include "theme/Look.h"
#include "text/Text.h"
#include "win/Clock.h"
#include "win/EvenIfItFails.h"

#include <winrt/Windows.UI.Input.h>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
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
// So many redraws later the picture is sure to be on the screen.
constexpr int RedrawsToDry = 3;

DrawLife::Time now() {
    return std::chrono::duration_cast<DrawLife::Time>(snip::now());
}

// So large that the snip fits in at its real size, but no larger than a usual window.
ui::Size roomFor(const Image& picture) {
    const auto scaled = [](std::uint32_t pixels) { return static_cast<int>(pixels * 96 / GetDpiForSystem()); };
    return {std::clamp(scaled(picture.width()) + 80, 900, 1280), std::clamp(scaled(picture.height()) + 150, 480, 820)};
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
      window_({.title = {}, .size = roomFor(setup_.picture), .least = {800, 420}, .unseen = setup_.isUnseen}),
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
             .end = [this] { isEnding_ = true; PostMessageW(window_.window(), WM_NULL, 0, 0); },
             .hasFolder = setup_.hasFolder}),
      painter_(setup_.picture),
      hand_(handDoors()),
      layer_(part<xaml::Controls::Canvas>(content_, L"Marks"),
             {.changed = [this] { showButtons(); }, .ended = [this] { endWriting(); }, .left = [this] { room_.Focus(xaml::FocusState::Programmatic); }}),
      question_(window_, std::wstring(text(Text::SaveSnipQuestion)),
                [this](SaveAnswer given) {
                    given_ = given;  // from inside the click, so it is dealt with afterwards
                    PostMessageW(window_.window(), WM_NULL, 0, 0);
                }) {
    const auto picture = part<xaml::Controls::Image>(content_, L"Picture");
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
        fitRow();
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
    presenter.StrokesCollected([this](const auto&, const auto& what) { takeStrokes(what.Strokes()); });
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
    content_.SizeChanged([this](const auto&, const auto&) { fitRow(); });
    room_.SizeChanged([this](const auto&, const auto&) {
        if (isFitted_) {
            fit();
        }
        fitLayer();
    });
    room_.ViewChanged([this](const auto&, const auto&) {
        showCropFrame();
        showMaking();  // the frame and the button keep their size on the screen
        fitLayer();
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
    fitRow();
}

// In a narrow window or with large text there isn't room for the words beside the last icons.
void DrawWindow::fitRow() {
    using xaml::Controls::CommandBarDefaultLabelPosition;
    constexpr float Unlimited = std::numeric_limits<float>::infinity();
    const auto row = part<xaml::UIElement>(content_, L"UsualRow");
    const auto results = part<xaml::Controls::CommandBar>(content_, L"Results");
    results.DefaultLabelPosition(CommandBarDefaultLabelPosition::Right);
    row.Measure({Unlimited, Unlimited});
    if (content_.ActualWidth() > 0 && row.DesiredSize().Width > content_.ActualWidth()) {
        results.DefaultLabelPosition(CommandBarDefaultLabelPosition::Collapsed);
    }
    row.InvalidateMeasure();
}

void DrawWindow::hearKey(const xaml::Input::KeyRoutedEventArgs& key) {
    const auto focused = content_.XamlRoot() ? xaml::Input::FocusManager::GetFocusedElement(content_.XamlRoot()) : nullptr;
    const bool isForButton =
        key.Key() == VirtualKey::Enter && focused && focused.try_as<xaml::Controls::Primitives::ButtonBase>();
    if (hand_.writing() && focused && focused.try_as<xaml::Controls::TextBox>()) {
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
            cancel();
            hand_.letGo();
            step([this] { cropping_ = drawing_.now().crop; });
            break;
        case Command::Done: step([this] { drawing_.cropTo(*std::exchange(cropping_, std::nullopt)); }); break;
        case Command::Cancel: step([this] { cropping_.reset(); }); break;
        case Command::Copy: life_.copy(now()); goOn(); break;
        case Command::Duplicate: hand_.add(hand_.chosenMarks()); break;
        case Command::Delete: chosenBlur_ ? removeBlur() : hand_.removeChosen(); break;
        case Command::ToFront: step([this] { drawing_.bringToFront(hand_.chosen()); }); break;
        case Command::ToBack: step([this] { drawing_.sendToBack(hand_.chosen()); }); break;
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
        case Command::Duplicate:
        case Command::ToFront:
        case Command::ToBack: return !cropping_ && !hand_.chosen().empty();
        case Command::Delete: return !cropping_ && (chosenBlur_ || !hand_.chosen().empty());
        default: return !cropping_;
    }
}

bool DrawWindow::press(VirtualKey key, bool ctrl, bool shift) {
    if (ctrl) {
        switch (key) {
            case VirtualKey::Z: run(shift ? Command::Redo : Command::Undo); return true;
            case VirtualKey::Y: run(Command::Redo); return true;
            case VirtualKey::C: run(Command::Copy); return true;  // all of it, also while a mark is chosen
            case VirtualKey::D: run(Command::Duplicate); return true;
            case VirtualKey::S: run(shift ? Command::SaveAs : Command::Save); return true;
            default: return false;
        }
    }
    if (!cropping_) {
        return pressForMarks(key, shift);
    }
    if (key == VirtualKey::Enter || key == VirtualKey::Escape) {
        run(key == VirtualKey::Enter ? Command::Done : Command::Cancel);
        return true;
    }
    if (controls::isArrow(key)) {  // they move the frame, and with Shift its lower right corner
        const auto [right, down] = controls::directionOf(key);
        dragCrop(shift ? CropGrip::BottomRight : CropGrip::Whole, right, down);
        return true;
    }
    return false;
}

bool DrawWindow::pressForMarks(VirtualKey key, bool shift) {
    if (hand_.writing()) {  // and only the box has lost the keys, say to a button
        const bool isDone = key == VirtualKey::Escape;
        if (isDone) {
            endWriting();
        }
        return isDone;
    }
    if ((key == VirtualKey::Delete || key == VirtualKey::Back) && isOn(Command::Delete)) {
        run(Command::Delete);
        return true;
    }
    if (key == VirtualKey::Escape && (making_ || hand_.isBusy() || isOn(Command::Delete))) {
        const bool isBusy = making_ || hand_.isBusy();
        cancel();
        if (!isBusy) {
            hand_.letGo();
            chooseBlur(std::nullopt);
            showMarks();
        }
        return true;
    }
    const bool isOnSheet = room_.FocusState() != xaml::FocusState::Unfocused;
    if (!tool_ || !handTool(*tool_) || !isOnSheet || hand_.isBusy()) {
        return false;
    }
    if (key == VirtualKey::Tab) {  // from one to the next, and after the last one on as usual
        const bool isThere = hand_.chooseNext(!shift);
        if (isThere) {
            chooseBlur(std::nullopt);  // or Delete would mean that one
        }
        showMarks();
        if (isThere) {
            controls::announce(room_, nameOf(hand_.chosenMarks().front()));
        }
        return isThere;
    }
    if (hand_.chosen().empty()) {
        return false;
    }
    if (key == VirtualKey::Enter && hand_.writeInChosen()) {
        beginWriting();
        return true;
    }
    if (controls::isArrow(key)) {
        const auto [right, down] = controls::directionOf(key);
        const int by = shift ? marks::FarNudge : 1;
        hand_.nudge(right * by, down * by);
        return true;
    }
    return false;
}

void DrawWindow::step(const std::function<void()>& change) {
    const Sheet before = drawing_.now();
    const bool wasCropping = cropping_.has_value();
    change();
    if (drawing_.now().pieces != before.pieces) {
        // What they speak of may be gone.
        making_.reset();
        chosenBlur_.reset();
        hand_.release(false);
        showMaking();
    }
    showMarks();
    showSheet();
    if (cropping_.has_value() != wasCropping || drawing_.now().crop != before.crop) {
        isFitted_ = true;
        fit();
    }
    showButtons();
    showProblem();
}

// ---- what is on the sheet

// Windows shows a new line for as long as the picture doesn't have it yet, or it would be gone for a moment.
void DrawWindow::takeStrokes(const Strokes& strokes) {
    marks::Marks marks;
    for (const auto& stroke : strokes) {
        marks.push_back(marks::markOf(stroke));
        marks.back().id = drawing_.newId();
    }
    step([&] { drawing_.put(marks); });
    framesToDry_ = RedrawsToDry;
    if (!drying_) {
        drying_ = xaml::Media::CompositionTarget::Rendering(winrt::auto_revoke, [this](const auto&, const auto&) { letInkGo(); });
    }
}

void DrawWindow::letInkGo() {
    if (--framesToDry_ <= 0) {
        drying_.revoke();
        ink_.InkPresenter().StrokeContainer().Clear();
    }
}

// Makes the window show what the drawing says, and what is being done with it.
void DrawWindow::showMarks() {
    // What is held or written shows by itself meanwhile.
    const marks::Marks& held = hand_.held();
    const marks::Mark* const writing = hand_.writing();
    std::vector<Piece> pieces;
    std::ranges::remove_copy_if(drawing_.now().pieces, std::back_inserter(pieces), [&](const Piece& each) {
        const auto* const mark = std::get_if<marks::Mark>(&each);
        return mark && ((writing && writing->id == mark->id) || std::ranges::find(held, mark->id, &marks::Mark::id) != held.end());
    });
    if (!bitmap_ || pieces != onScreen_) {
        controls::copyInto(bitmap_, painter_.shown(pieces));
        const auto picture = part<xaml::Controls::Image>(content_, L"Picture");
        if (picture.Source() != bitmap_) {
            picture.Source(bitmap_);
        }
        // Narrator reads what is written there.
        std::wstring words;
        for (const marks::Mark& each : marksOn({.pieces = pieces})) {
            if (const auto* const written = std::get_if<marks::Words>(&each.what); written && !isBlurred(pieces, each.id)) {
                words += (words.empty() ? L"" : L"\n") + written->text;
            }
        }
        AutomationProperties::SetFullDescription(picture, words);
        onScreen_ = std::move(pieces);
    }
    layer_.show(held);
    layer_.write(writing);
    const marks::Marks chosen = hand_.chosenMarks();
    if (cropping_ || writing) {
        layer_.showChosen({});
    } else {
        layer_.showChosen(held.empty() || chosen.empty() ? chosen : held);
        if (chosen.size() == 1 && held.empty()) {
            takeLook(chosen.front());
        }
    }
    if (!cropping_) {
        AutomationProperties::SetName(room_, winrt::hstring(chosen.size() == 1 ? nameOf(chosen.front()) : std::wstring{}));
    }
}

// Nobody hears words that nobody can read any more.
std::wstring DrawWindow::nameOf(const marks::Mark& mark) const { return marks::nameOf(mark, !isBlurred(drawing_.now().pieces, mark.id)); }

// ---- the sheet and the frame for cropping

void DrawWindow::showSheet() {
    // While the frame is chosen the whole snip shows, so that it can also get larger again.
    const Rect seen = cropping_ ? drawing_.picture() : drawing_.now().crop;
    const auto shown = part<xaml::Controls::Grid>(content_, L"Shown");
    shown.Width(seen.width());
    shown.Height(seen.height());
    // Only what is on the paper ends there. Frames and handles over it reach a little further.
    xaml::Media::RectangleGeometry inside;
    inside.Rect({static_cast<float>(seen.left), static_cast<float>(seen.top), static_cast<float>(seen.width()), static_cast<float>(seen.height())});
    part<xaml::Controls::Canvas>(content_, L"Paper").Clip(inside);
    // As large as what shows of it, or Windows would cut off what reaches further.
    const auto sheet = part<xaml::Controls::Canvas>(content_, L"Sheet");
    sheet.Width(seen.width());
    sheet.Height(seen.height());
    xaml::Media::TranslateTransform shift;
    shift.X(-seen.left);
    shift.Y(-seen.top);
    sheet.RenderTransform(shift);

    const auto row = part<xaml::UIElement>(content_, L"UsualRow");
    const bool isBack = !cropping_ && row.Visibility() == xaml::Visibility::Collapsed;
    row.Visibility(visibleIf(!cropping_));
    part<xaml::UIElement>(content_, L"CropRow").Visibility(visibleIf(cropping_.has_value()));
    if (isBack) {
        fitRow();  // the window or the text may have another size by now
    }
    ink_.InkPresenter().IsInputEnabled(!cropping_);
    part<xaml::UIElement>(content_, L"Beside").IsHitTestVisible(!cropping_);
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
        return setup_.write(painter_.drawn(sheet));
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

int widthOf(const InkToolbarPenButton& pen) { return std::max(1, static_cast<int>(std::lround(pen.SelectedStrokeWidth()))); }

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
            pens_.push_back({.button = pen, .name = name, .tool = tool});
        }
    }
}

// As the menu of a pen opens in high contrast, Windows shows other colors there, chooses the first of them,
// and says so as if a person had done it. From then on only what changes while the menu is open counts.
void DrawWindow::colorChanged(std::size_t pen) {
    if (takesLook_) {
        return;
    }
    Pen& changed = pens_[pen];
    wasInHighContrast_ = wasInHighContrast_ || window_.look().highContrast;
    const auto brush = changed.button.SelectedBrush() ? changed.button.SelectedBrush().try_as<xaml::Media::SolidColorBrush>() : nullptr;
    if (brush && (changed.isMenuOpen || !wasInHighContrast_)) {
        const auto color = brush.Color();
        const auto now = static_cast<std::uint32_t>(color.R) << 16 | static_cast<std::uint32_t>(color.G) << 8 | color.B;
        changed.isNew = changed.isNew || now != changed.color;
        changed.color = now;
    }
    lookChanged(pen);
}

void DrawWindow::lookChanged(std::size_t pen) {
    Pen& changed = pens_[pen];
    if (!changed.tool || takesLook_) {
        return;  // with Windows' own nobody can have chosen a mark
    }
    const marks::Tool tool = *handTool(*changed.tool);
    // Words can be larger than the menu goes, and stay so when only their color changes.
    const int width = widthOf(changed.button);
    const bool hasNewWidth = std::exchange(changed.width, width) != width;
    const bool hasNewColor = changed.color != hand_.style(tool).color;
    if (!hasNewWidth && !hasNewColor) {
        return;
    }
    // Only what is new, since those that are chosen can differ in the rest.
    const auto inNew = [&](marks::Style style) {
        style.color = hasNewColor ? changed.color : style.color;
        style.width = hasNewWidth ? width : style.width;
        return style;
    };
    hand_.setStyle(tool, inNew(hand_.style(tool)));
    if (const marks::Mark* const writing = hand_.writing()) {
        hand_.restyleWriting(inNew(writing->style));
        showMarks();
        showButtons();
        return;
    }
    marks::Marks chosen = hand_.chosenMarks();
    std::erase_if(chosen, [tool](const marks::Mark& each) { return marks::toolOf(each) != tool; });
    if (!chosen.empty()) {
        std::ranges::transform(chosen, chosen.begin(), [&](const marks::Mark& each) { return painter_.measured(marks::restyled(each, inNew(each.style))); });
        step([&] { drawing_.put(chosen, Drawing::Series::Look); });
    }
}

void DrawWindow::takeLook(const marks::Mark& mark) {
    const marks::Tool tool = marks::toolOf(mark);
    const auto pen = std::ranges::find_if(pens_, [tool](const Pen& each) { return each.tool && handTool(*each.tool) == tool; });
    if (pen == pens_.end() || hand_.style(tool) == mark.style) {
        return;
    }
    takesLook_ = true;
    pen->button.SelectedStrokeWidth(mark.style.width);
    if (const auto palette = pen->button.Palette()) {
        pen->button.SelectedBrushIndex(nearestTo(palette, toColor(mark.style.color)));
    }
    takesLook_ = false;
    pen->width = widthOf(pen->button);
    pen->isNew = pen->isNew || pen->color != mark.style.color;
    pen->color = mark.style.color;
    hand_.setStyle(tool, mark.style);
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
        lookChanged(i);
        pen.RegisterPropertyChangedCallback(InkToolbarPenButton::SelectedBrushProperty(), [this, i](const auto&, const auto&) { colorChanged(i); });
        pen.RegisterPropertyChangedCallback(InkToolbarPenButton::SelectedStrokeWidthProperty(), [this, i](const auto&, const auto&) { lookChanged(i); });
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
        write(pen.name + L"Width", static_cast<std::uint32_t>(widthOf(pen.button)));
    }
    if (tool_) {
        write(L"Tool", FirstOwn + static_cast<std::uint32_t>(*tool_));
    } else if (const auto active = tools_.ActiveTool()) {
        write(L"Tool", static_cast<std::uint32_t>(active.ToolKind()));
    }
}

}  // namespace snip::draw

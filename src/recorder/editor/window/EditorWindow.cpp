#include "recorder/editor/window/EditorWindow.h"

#include "win/TryTrace.h"
#include "recorder/Background.h"
#include "recorder/DecimalPoint.h"
#include "recorder/KnownFailure.h"
#include "recorder/editor/window/Markup.h"
#include "text/Text.h"
#include "win/Clock.h"
#include "win/EvenIfItFails.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <limits>
#include <system_error>
#include <thread>
#include <utility>

namespace snip::recorder::editor {
namespace {

using controls::isDown;
using winrt::Windows::System::VirtualKey;
using namespace std::chrono_literals;

// More of them would each hold pictures of the whole screen, and hardly be quicker.
constexpr std::size_t MostThreads = 8;
constexpr auto BeforeProgress = 500ms;  // nobody has to read about what is over at once
constexpr auto CopiedShows = 2s;

// What is behind a button in the markup.
struct NamedCommand {
    const wchar_t* name;
    Command command;
    std::optional<Text> key;  // for the tooltip
    const wchar_t* letter = nullptr;  // the same, with Ctrl
};
constexpr NamedCommand Commands[] = {
    {L"Undo", Command::Undo, std::nullopt, L"Z"},
    {L"Redo", Command::Redo, std::nullopt, L"Y"},
    {L"ModeUndo", Command::Undo, std::nullopt, L"Z"},
    {L"ModeRedo", Command::Redo, std::nullopt, L"Y"},
    {L"Delete", Command::Delete, Text::Delete},
    {L"Crop", Command::Crop},
    {L"Resize", Command::Resize},
    {L"Freeze", Command::Freeze},
    {L"Blur", Command::Blur},
    {L"ShowPointer", Command::ShowPointer},
    {L"ShowChanges", Command::ShowChanges},
    {L"DeleteEveryOther", Command::DeleteEveryOther},
    {L"Speed", Command::Speed},
    {L"PlayBackAndForth", Command::PlayBackAndForth},
    {L"Copy", Command::Copy, std::nullopt, L"C"},
    {L"Save", Command::Save, std::nullopt, L"S"},
    {L"Done", Command::Done, Text::EnterKey},
    {L"Cancel", Command::Cancel, Text::EscKey},
    {L"PreviousFrame", Command::PreviousFrame, Text::LeftKey},
    {L"Play", Command::Play, Text::SpaceKey},
    {L"NextFrame", Command::NextFrame, Text::RightKey},
};

std::wstring keyOf(const NamedCommand& command) {
    if (command.letter) {
        return text(Text::CtrlKey, {command.letter});
    }
    return command.key ? std::wstring(text(*command.key)) : std::wstring{};
}

xaml::Controls::Grid load(const wchar_t* markup) {
    return xaml::Markup::XamlReader::Load(markup).as<xaml::Controls::Grid>();
}

winrt::Windows::Foundation::TimeSpan asTimeSpan(std::chrono::nanoseconds time) {
    return std::chrono::duration_cast<winrt::Windows::Foundation::TimeSpan>(time);
}

}  // namespace

controls::ControlsWindow::Options EditorWindow::options(const std::wstring& place, bool unseen) {
    return {.title = titleWords(place), .size = {1136, 788}, .least = {640, 480}, .unseen = unseen};
}

EditorWindow::EditorWindow(const Setup& setup, SaveDesk::App& app, std::unique_ptr<controls::ControlsWindow> window)
    : ownWindow_(window ? std::move(window)
                        : std::make_unique<controls::ControlsWindow>(options(setup.recording.saved.place, setup.unseen))),
      window_(*ownWindow_),
      content_(load(WindowMarkup)),
      sizes_(part<xaml::Controls::MenuFlyout>(content_, L"Sizes")),
      speeds_(part<xaml::Controls::MenuFlyout>(content_, L"Speeds")),
      model_(setup.recording.clip, setup.recording.edited),
      threads_(std::min(gif::EncodingThreads::countFor(std::thread::hardware_concurrency()), MostThreads),
               [this] { background_.join(); }),
      gif_(setup.recording.latest(), setup.recording.gifBytes, setup.newFile, threads_,
           [this] { inbox_.add([this] { showFinished(); }); }, FinishedGif::ShortestWait, [this] { background_.join(); },
           setup.file),
      life_(model_,
            {.recording = setup.recording.number,
             .recorded = setup.recording.latest(),
             .saved = setup.recording.saved,
             .isPart = setup.isPart,
             .later =
                 [this](std::function<void()> what) {
                     inbox_.add([this, what = std::move(what)] {
                         what();
                         goOn();
                     });
                 },
             .offer = setup.offer},
            gif_, app, *this),
      question_(window_, std::wstring(text(Text::SaveChangesQuestion)),
                [this](EditorLife::Answer answer) {
                    life_.answered(answer);
                    goOnSoon();
                }),
      picture_(content_, model_, [this](const auto& how) { change(how); }, later()),
      strip_(content_, model_,
             [this](const auto& how) {
                 takeDelay();  // it was typed for the frames that were chosen until now
                 change(how);
             },
             later()),
      textPercent_(setup.textPercent) {
    bindCommands();
    bindKeys();
    bindDelay();
    bindModes();
    bindSizes();
    bindSpeeds();
    bindWords();
    bindWindow();
    window_.setContent(content_);
    said_ = picture_.name();
    fitLook();
    refresh();
}

EditorWindow::~EditorWindow() {
    evenIfItFails([this] { timer_.Stop(); });
    evenIfItFails([this] { progressTimer_.Stop(); });
    evenIfItFails([this] { frames_.revoke(); });
}

void EditorWindow::run() {
    window_.show();
    window_.run();
}

Later EditorWindow::later() {
    return [this](std::function<void()> what) { inbox_.add(std::move(what)); };
}

void EditorWindow::change(const std::function<void()>& how) {
    ownProblem_.reset();
    try {
        how();
    } catch (const std::exception&) {  // only these two need new room on the disk
        const Text what = model_.mode() == Mode::Blurring ? Text::CouldNotBlur : Text::CouldNotFreeze;
        ownProblem_ = problemWords(what, knownFailure(std::current_exception()));
    }
    refresh();
}

// ---- What the person does ----

void EditorWindow::bindCommands() {
    for (const NamedCommand& each : Commands) {
        const auto control = part<xaml::Controls::Control>(content_, each.name);
        buttons_.push_back({.command = each.command, .control = control, .key = keyOf(each)});
        if (each.command != Command::Resize && each.command != Command::Speed) {  // those open a list
            control.as<xaml::Controls::Primitives::ButtonBase>().Click(
                [this, command = each.command](const auto&, const auto&) { run(command); });
        }
    }
}

void EditorWindow::bindKeys() {
    content_.KeyDown([this](const auto&, const auto& key) { hearKey(key); });
    window_.onKey([this](const auto& key) { hearKey(key); });
    strip_.onClickBeside([this] { picture_.focus(); });
    // The list has uses of its own for these, but here they mean something else.
    part<xaml::UIElement>(content_, L"Strip").PreviewKeyDown([this](const auto&, const xaml::Input::KeyRoutedEventArgs& key) {
        const VirtualKey pressed = key.Key();
        if (pressed == VirtualKey::Tab) {
            key.Handled(strip_.moveFocus(isDown(VirtualKey::Shift)));
        } else if (pressed == VirtualKey::Space || pressed == VirtualKey::Enter || pressed == VirtualKey::Escape) {
            hearKey(key);
        }
    });
}

void EditorWindow::bindDelay() {
    const auto delay = part<xaml::Controls::TextBox>(content_, L"Delay");
    part<xaml::Controls::TextBlock>(content_, L"DelayWords").Text(text(Text::ShownFor));
    AutomationProperties::SetName(delay, text(Text::ShownFor));
    window_.setTip(delay, std::wstring(text(Text::ShownFor)));
    delay.LostFocus([this](const auto&, const auto&) { takeDelay(); });
    delay.GotFocus([this, delay](const auto&, const auto&) {
        if (model_.isPlaying()) {
            run(Command::Play);  // or the time would be for whichever frame shows at that moment
        }
        delay.SelectAll();
    });
    // Before the box gets them, because it keeps some for itself.
    delay.PreviewKeyDown([this](const auto&, const xaml::Input::KeyRoutedEventArgs& key) {
        if (pressInDelay(key.Key())) {
            key.Handled(true);
        }
    });
    for (const auto& [name, label, by] :
         {std::tuple(L"Longer", Text::Longer, 1), std::tuple(L"Shorter", Text::Shorter, -1)}) {
        const auto button = part<xaml::Controls::Primitives::RepeatButton>(content_, name);
        AutomationProperties::SetName(button, text(label));
        window_.setTip(button, std::wstring(text(label)));
        button.Click([this, by](const auto&, const auto&) { nudgeDelay(by); });
    }
}

void EditorWindow::bindModes() {
    const auto size = part<xaml::Controls::Slider>(content_, L"BrushSize");
    part<xaml::Controls::TextBlock>(content_, L"BrushWords").Text(text(Text::BrushSize));
    AutomationProperties::SetName(size, text(Text::BrushSize));
    size.Minimum(EditorModel::SmallestBrush);
    size.Maximum(EditorModel::LargestBrush);
    size.Value(model_.brushSize());
    size.ValueChanged([this](const auto&, const auto& change) {
        model_.setBrushSize(static_cast<int>(change.NewValue()));
        picture_.refresh();
    });
}

void EditorWindow::bindSizes() {
    sizes_.ShouldConstrainToRootBounds(window_.isUnseen());  // otherwise it has a window of its own
    for (const std::uint32_t percent : EditorModel::Percents) {
        xaml::Controls::ToggleMenuFlyoutItem item;
        item.Click([this, percent](const auto&, const auto&) {
            settle();
            change([&] { model_.resize(percent); });
        });
        sizes_.Items().Append(item);
    }
}

void EditorWindow::bindSpeeds() {
    speeds_.ShouldConstrainToRootBounds(window_.isUnseen());
    for (const std::uint32_t percent : EditorModel::Speeds) {
        xaml::Controls::MenuFlyoutItem item;
        item.Click([this, percent](const auto&, const auto&) {
            settle();
            change([&] { model_.changeSpeed(percent); });
        });
        speeds_.Items().Append(item);
    }
}

// What never changes.
void EditorWindow::bindWords() {
    part<xaml::Controls::TextBlock>(content_, L"FinishedWords").Text(text(Text::FinishedGif));
    const auto close = part<xaml::Controls::Button>(content_, L"CloseProblem");
    AutomationProperties::SetName(close, text(Text::Close));
    window_.setTip(close, std::wstring(text(Text::Close)));
    close.Click([this](const auto&, const auto&) {
        ownProblem_.reset();
        life_.forgetProblem();
    });
    for (const wchar_t* const end : {L"TrimStart", L"TrimEnd"}) {
        window_.setTip(part<xaml::DependencyObject>(content_, end), std::wstring(text(Text::DragToTrim)));
    }
}

void EditorWindow::bindWindow() {
    timer_.Tick([this](const auto&, const auto&) {
        timer_.Stop();
        goOn();
    });
    progressTimer_.Tick([this](const auto&, const auto&) {
        progressTimer_.Stop();
        showProgress();
    });
    window_.onClosing([this] {
        if (!wantedAgain_.isSinceThisMessage()) {
            close();
        }
        return false;
    });
    window_.onWindowsEnds([this] {
        takeWhatShows();
        return life_.holdsUpWindows() ? std::wstring(text(Text::GifNotSavedYet)) : std::wstring{};
    });
    window_.onLookChanged([this](const WindowsLook&) { fitLook(); });
    content_.SizeChanged([this](const auto&, const auto&) {
        fitTimesRow();
        fitModeRow();
    });
}

void EditorWindow::run(Command command) {
    settle();
    if (command == Command::Save || command == Command::Copy) {
        if (model_.look(command).isOn && (command == Command::Copy || life_.canSave())) {
            command == Command::Save ? life_.save() : life_.copy();
            showButtons();
            goOn();
        }
        return;
    }
    const Mode before = model_.mode();
    change([&] { model_.run(command, now()); });
    if (model_.mode() != before) {
        picture_.focus();  // the button is gone, and the keys are for the picture now
    }
}

void EditorWindow::settle() {
    takeDelay();
    strip_.settle();
}

// What is only begun, but looks done to the person.
void EditorWindow::takeWhatShows() {
    settle();
    if (model_.mode() == Mode::Cropping) {
        run(Command::Done);
    }
}

// What becomes of the editor is decided at once, so that whoever wants the window next hears the truth.
void EditorWindow::close() {
    takeWhatShows();
    life_.close();
    goOnSoon();
}

void EditorWindow::hearKey(const xaml::Input::KeyRoutedEventArgs& key) {
    if (!key.Handled() && !isDown(VirtualKey::Menu) && press(key.Key(), isDown(VirtualKey::Control), isDown(VirtualKey::Shift))) {
        key.Handled(true);
    }
}

bool EditorWindow::press(VirtualKey key, bool ctrl, bool shift) {
    if (isTyping() && !(ctrl && key == VirtualKey::S)) {
        return false;  // it is for the words in the box
    }
    if (ctrl) {
        return pressWithCtrl(key, shift);
    }
    if (pressInMode(key, shift)) {
        return true;
    }
    const std::size_t last = model_.clip().frames.size() - 1;
    switch (key) {
        case VirtualKey::Delete: run(Command::Delete); return true;
        case VirtualKey::Space: run(Command::Play); return true;
        case VirtualKey::Left:
            if (!strip_.moveEnd(-1) && model_.current() > 0) {
                change([&] { model_.select(model_.current() - 1, shift); });
            }
            return true;
        case VirtualKey::Right:
            if (!strip_.moveEnd(1)) {
                change([&] { model_.select(model_.current() + 1, shift); });
            }
            return true;
        case VirtualKey::Home: change([&] { model_.select(0, shift); }); return true;
        case VirtualKey::End: change([&] { model_.select(last, shift); }); return true;
        case VirtualKey::Enter: return strip_.dropEnd(true);
        case VirtualKey::Escape: return strip_.dropEnd(false);
        default: return false;
    }
}

bool EditorWindow::pressInDelay(VirtualKey key) {
    switch (key) {
        case VirtualKey::Enter:
            takeDelay();
            picture_.focus();  // or Delete would be for the box, and not for the frame
            return true;
        case VirtualKey::Escape:
            part<xaml::Controls::TextBox>(content_, L"Delay").Text(delayShown_);
            picture_.focus();
            return true;
        case VirtualKey::Up:
        case VirtualKey::Down: nudgeDelay(key == VirtualKey::Up ? 1 : -1); return true;
        default: return false;
    }
}

bool EditorWindow::pressWithCtrl(VirtualKey key, bool shift) {
    switch (key) {
        case VirtualKey::Z: run(shift ? Command::Redo : Command::Undo); return true;
        case VirtualKey::Y: run(Command::Redo); return true;
        case VirtualKey::C: run(Command::Copy); return true;
        case VirtualKey::S: run(Command::Save); return true;
        case VirtualKey::A: change([&] { model_.selectAll(); }); return true;
        default: return false;
    }
}

// The arrow keys move the frame, and with Shift its lower right corner, as when an area is chosen.
bool EditorWindow::pressInMode(VirtualKey key, bool shift) {
    if (model_.mode() == Mode::Usual) {
        return false;
    }
    if (key == VirtualKey::Enter || key == VirtualKey::Escape) {
        run(key == VirtualKey::Enter ? Command::Done : Command::Cancel);
        return true;
    }
    if (model_.mode() != Mode::Cropping || strip_.hasFocus()) {
        return false;
    }
    const int right = (key == VirtualKey::Right ? 1 : 0) - (key == VirtualKey::Left ? 1 : 0);
    const int down = (key == VirtualKey::Down ? 1 : 0) - (key == VirtualKey::Up ? 1 : 0);
    if (right == 0 && down == 0) {
        return false;
    }
    change([&] { model_.dragCrop(model_.cropFrame(), shift ? CropGrip::BottomRight : CropGrip::Whole, right, down); });
    return true;
}

bool EditorWindow::isTyping() const {
    return content_.XamlRoot() &&
           xaml::Input::FocusManager::GetFocusedElement(content_.XamlRoot()).try_as<xaml::Controls::TextBox>() != nullptr;
}

void EditorWindow::takeDelay() {
    const auto delay = part<xaml::Controls::TextBox>(content_, L"Delay");
    if (delay.Text() == delayShown_) {
        return;
    }
    const std::optional<Hundredths> typed = readSeconds(delay.Text());
    delayShown_ = L"-";  // so that a time out of range is shown as what became of it
    change([&] {
        if (typed) {
            model_.setDelay(*typed);
        }
    });
}

void EditorWindow::nudgeDelay(int hundredths) {
    settle();
    change([&] { model_.nudgeDelay(Hundredths{hundredths}); });
}

// ---- What the window shows ----

void EditorWindow::refresh() {
    gif_.follow(model_.clip());
    showButtons();
    showSizes();
    showSpeeds();
    showMode();
    showTimes();
    showFinished();
    showProblem();
    picture_.refresh();
    strip_.refresh();
    setPlaying();
    sayWhereItIs();
}

void EditorWindow::showButtons() {
    for (const Button& button : buttons_) {
        const CommandLook look = model_.look(button.command);
        const auto& control = button.control;
        control.IsEnabled(look.isOn && (button.command != Command::Save || life_.canSave()));
        if (const auto toggle = control.try_as<xaml::Controls::AppBarToggleButton>()) {
            toggle.IsChecked(look.isChecked);
            toggle.Label(look.words);
        } else if (const auto plain = control.try_as<xaml::Controls::AppBarButton>()) {
            plain.Label(look.words);
        }
        if (AutomationProperties::GetName(control) != look.name) {
            AutomationProperties::SetName(control, look.name);
            AutomationProperties::SetAcceleratorKey(control, button.key);
            window_.setTip(control, button.key.empty() ? look.name : text(Text::TooltipWithShortcut, {look.name, button.key}));
        }
    }
    part<xaml::Controls::Button>(content_, L"Play").Content(winrt::box_value(model_.isPlaying() ? L"\uE769" : L"\uE768"));
}

void EditorWindow::showSizes() {
    const auto items = sizes_.Items();
    for (std::uint32_t i = 0; i < items.Size(); ++i) {
        View view = model_.clip().view;
        const bool isNow = view.percent == EditorModel::Percents[i];
        view.percent = EditorModel::Percents[i];
        const std::wstring percent = std::to_wstring(view.percent);
        const std::wstring width = std::to_wstring(view.width());
        const std::wstring height = std::to_wstring(view.height());
        const auto item = items.GetAt(i).as<xaml::Controls::ToggleMenuFlyoutItem>();
        item.Text(text(Text::ResizeOption, {percent, width, height}));
        AutomationProperties::SetName(item, text(Text::ResizeOptionName, {percent, width, height}));
        item.IsChecked(isNow);
    }
}

void EditorWindow::showSpeeds() {
    const Clip& now = model_.clip();
    if (speedsFor_ == now) {
        return;  // a step to another frame, for example
    }
    speedsFor_ = now;
    const auto items = speeds_.Items();
    for (std::uint32_t i = 0; i < items.Size(); ++i) {
        Clip then = now;
        const std::size_t stays = then.changeSpeed(EditorModel::Speeds[i]).size();
        const SpeedWords words = speedWords(EditorModel::Speeds[i], then.length(), now.frames.size() - stays, decimalPoint());
        const auto item = items.GetAt(i).as<xaml::Controls::MenuFlyoutItem>();
        item.Text(words.shown);
        AutomationProperties::SetName(item, words.name);
    }
}

void EditorWindow::showMode() {
    const Mode mode = model_.mode();
    part<xaml::UIElement>(content_, L"UsualRow").Visibility(visibleIf(mode == Mode::Usual));
    part<xaml::UIElement>(content_, L"ModeRow").Visibility(visibleIf(mode != Mode::Usual));
    part<xaml::UIElement>(content_, L"StrokeBar").Visibility(visibleIf(model_.isPainting()));
    part<xaml::UIElement>(content_, L"Brush").Visibility(visibleIf(mode == Mode::Freezing));
    const auto forFrames = [this](Text all, Text some) {
        return model_.isForAll() ? std::wstring(text(all)) : text(some, {std::to_wstring(model_.selectedCount())});
    };
    // Those that were chosen can have become one, since nothing tells them apart any more.
    const Text blurSome = model_.selectedCount() == 1 ? Text::BlurOne : Text::BlurSome;
    const Area& crop = model_.cropFrame();
    const winrt::hstring words(mode == Mode::Usual      ? std::wstring{}
                               : mode == Mode::Freezing ? forFrames(Text::FreezeHelp, Text::FreezeSome)
                               : mode == Mode::Blurring ? forFrames(Text::BlurHelp, blurSome)
                                                        : text(Text::AreaSize, {std::to_wstring(crop.width()), std::to_wstring(crop.height())}));
    part<xaml::Controls::TextBlock>(content_, L"ModeWords").Text(words);
    if (std::exchange(modeWords_, words) != words) {
        fitModeRow();
    }
    part<xaml::UIElement>(content_, L"Note").Visibility(visibleIf(model_.look(Command::ShowChanges).isChecked));
    part<xaml::Controls::TextBlock>(content_, L"NoteWords")
        .Text(text(model_.comparedWith() || model_.isPlaying() ? Text::ShowChangesNote : Text::ShowChangesFirst));
}

void EditorWindow::showTimes() {
    const std::size_t count = model_.clip().frames.size();
    part<xaml::Controls::TextBlock>(content_, L"Position").Text(framePosition(model_.current(), count));
    part<xaml::Controls::TextBlock>(content_, L"WidestPosition").Text(framePosition(count - 1, count));
    const std::optional<Hundredths> delay = model_.delay();
    const winrt::hstring words(delay ? secondsWords(*delay, decimalPoint()) : L"");
    if (words != delayShown_ || !isTyping()) {
        delayShown_ = words;
        part<xaml::Controls::TextBox>(content_, L"Delay").Text(words);
    }
    for (const wchar_t* const name : {L"Delay", L"Longer", L"Shorter"}) {
        part<xaml::Controls::Control>(content_, name).IsEnabled(model_.mode() == Mode::Usual);
    }
}

void EditorWindow::showFinished() {
    const View& view = model_.clip().view;
    const FinishedGif::Size size = gif_.size();
    const GifWords words = gifWords({view.width(), view.height()}, model_.clip().length(), size.bytes, decimalPoint());
    part<xaml::Controls::TextBlock>(content_, L"Pixels").Text(words.pixels);
    part<xaml::Controls::TextBlock>(content_, L"Length").Text(words.length);
    const auto sizeWords = part<xaml::Controls::TextBlock>(content_, L"Size");
    sizeWords.Text(words.size);
    sizeWords.Opacity(size.isOld ? 0.4 : 1);  // until the new one is known
    AutomationProperties::SetName(part<xaml::UIElement>(content_, L"Finished"), words.name);

    const std::size_t letters =
        words.name.size() + part<xaml::Controls::TextBlock>(content_, L"WidestPosition").Text().size();
    if (std::exchange(lettersInRow_, letters) != letters) {
        fitTimesRow();
    }
}

void EditorWindow::showProblem() {
    std::optional<ProblemWords> words = ownProblem_;
    if (!words && life_.problem()) {
        words = problemWords(*life_.problem(), life_.place());
    }
    part<xaml::UIElement>(content_, L"Problem").Visibility(visibleIf(words.has_value()));
    const auto problem = part<xaml::Controls::TextBlock>(content_, L"ProblemWords");
    const winrt::hstring all(words ? words->what + L"\n" + words->why : L"");
    if (problem.Text() != all) {
        problem.Text(all);
        picture_.say(all);
    }
}

// That a GIF is on its way, after a moment, and for a moment that it has arrived on the clipboard.
void EditorWindow::showProgress() {
    const bool isBusy = life_.isBusy();
    if (isBusy) {
        const std::wstring_view words = text(Text::FinishingGif);
        part<xaml::Controls::TextBlock>(content_, L"ProgressWords").Text(words);
        picture_.say(words);
    }
    const auto ring = part<xaml::Controls::ProgressRing>(content_, L"ProgressRing");
    ring.IsActive(isBusy);
    ring.Visibility(visibleIf(isBusy));
    part<xaml::UIElement>(content_, L"Progress").Visibility(visibleIf(isBusy));
}

// For whoever steps through the frames, trims or moves the crop frame. A frame in the strip that
// has the focus is read by Narrator itself.
void EditorWindow::sayWhereItIs() {
    std::wstring now = picture_.name();
    if (model_.isPlaying() || picture_.isDragging() || now == said_) {
        return;
    }
    if (!strip_.isAtFrame()) {
        picture_.say(now);
    }
    said_ = std::move(now);
}

void EditorWindow::fitLook() {
    picture_.fit(window_.look().accent);
    fitText();
}

void EditorWindow::fitText() {
    constexpr double DelayEdges = 24;
    constexpr double DelayWords = 56;  // as wide as the longest time
    constexpr double DelaySize = 14;
    const int textPercent = textPercent_ != 0 ? textPercent_ : window_.look().textPercent;
    if (std::exchange(barsFitFor_, textPercent) != textPercent) {
        for (const wchar_t* const name : {L"EditBar", L"SaveBar", L"EndBar"}) {
            controls::fitToWords(part<xaml::Controls::CommandBar>(content_, name), textPercent);
        }
    }
    part<xaml::FrameworkElement>(content_, L"Delay").Width(DelayEdges + DelayWords * controls::enlarged(DelaySize, textPercent) / DelaySize);
    strip_.fit(textPercent);
    fitTimesRow();
    fitModeRow();
}

void EditorWindow::fitTimesRow() {
    constexpr std::array LeastFirst = {L"DelayWords", L"FinishedWords", L"Length", L"Pixels", L"Longer", L"Shorter"};
    leaveOut(L"TimesRow", LeastFirst);
}

// The words of a mode go on in another line if they have to.
void EditorWindow::fitModeRow() {
    constexpr double LeastForWords = 160;
    constexpr std::array LeastFirst = {L"BrushWords"};
    const auto words = part<xaml::UIElement>(content_, L"ModeWords");
    words.Visibility(xaml::Visibility::Visible);
    leaveOut(L"ModeRow", LeastFirst);
    const auto row = part<xaml::UIElement>(content_, L"ModeRow");
    const double beside = row.DesiredSize().Width - words.DesiredSize().Width;
    words.Visibility(visibleIf(content_.ActualWidth() - beside >= LeastForWords));
}

// What matters least goes until the rest has room, whatever the size of the text.
void EditorWindow::leaveOut(const wchar_t* row, std::span<const wchar_t* const> leastFirst) {
    if (content_.ActualWidth() <= 0) {
        return;
    }
    constexpr float Unlimited = std::numeric_limits<float>::infinity();
    for (const wchar_t* const name : leastFirst) {
        part<xaml::UIElement>(content_, name).Visibility(xaml::Visibility::Visible);
    }
    const auto all = part<xaml::UIElement>(content_, row);
    for (const wchar_t* const name : leastFirst) {
        all.Measure({Unlimited, Unlimited});
        if (all.DesiredSize().Width <= content_.ActualWidth()) {
            break;
        }
        part<xaml::UIElement>(content_, name).Visibility(xaml::Visibility::Collapsed);
    }
    all.Measure({Unlimited, Unlimited});
    all.InvalidateMeasure();
}

// ---- Playing ----

// The screen says when it is time for another picture, so a frame never comes between two.
void EditorWindow::setPlaying() {
    if (!model_.isPlaying()) {
        frames_.revoke();
    } else if (!frames_) {
        frames_ = xaml::Media::CompositionTarget::Rendering(winrt::auto_revoke, [this](const auto&, const auto&) { play(); });
    }
}

void EditorWindow::play() {
    if (IsIconic(window_.window())) {
        return;  // it goes on from the right frame when somebody can see it again
    }
    const std::size_t before = model_.current();
    if (model_.play(now()) && model_.current() != before) {
        showTimes();
        picture_.refresh();
        strip_.follow();
    }
}

// ---- Saving, and the end ----

bool EditorWindow::hear(const link::Message& message) {
    if (message.what == link::Message::What::ShowEditor) {
        // Not later, because until then it could have ended after all.
        const bool comes = life_.comeBack();
        if (comes) {
            wantedAgain_.note();
        }
        return comes;
    }
    inbox_.add([this, message] {
        life_.hear(message);
        goOn();
    });
    return true;
}

void EditorWindow::goOnSoon() {
    inbox_.add([this] { goOn(); });
}

void EditorWindow::goOn() {
    if (!window_.window()) {
        return;
    }
    if (const std::optional<Time> next = life_.goOn(now())) {
        timer_.Interval(asTimeSpan(std::max<Time>(*next - now(), 1ms)));
        timer_.Start();
    }
}

void EditorWindow::askToSave() {
    window_.bringForward();  // it may be minimized, and then nobody would see the question
    question_.ask();
}

void EditorWindow::hide() {
    stopPlaying();
    ShowWindow(window_.window(), SW_HIDE);
}

void EditorWindow::freeze() {
    stopPlaying();
    EnableWindow(window_.window(), FALSE);
}

void EditorWindow::stopPlaying() {
    if (model_.isPlaying()) {
        run(Command::Play);
    }
}

void EditorWindow::show() {
    EnableWindow(window_.window(), TRUE);
    tryTrace("editor shows again");
    window_.show();
    window_.bringForward();
    inbox_.add([this] { showProblem(); });  // this can come from inside a message of the app
}

// Later, because it can come from inside a message of the window, or a click in it.
void EditorWindow::end() {
    inbox_.add([this] { window_.close(); });
}

void EditorWindow::windowsEnds() {
    life_.windowsEnds();
    window_.close();
}

void EditorWindow::tellAboutSaving() {
    background_.hurry(life_.isBusy());
    window_.setTitle(titleWords(life_.place()));
    showButtons();
    showProblem();
    const bool isShown = part<xaml::Controls::ProgressRing>(content_, L"ProgressRing").IsActive();
    if (!life_.isBusy()) {
        progressTimer_.Stop();
        showProgress();
    } else if (!isShown && !progressTimer_.IsEnabled()) {
        progressTimer_.Interval(BeforeProgress);
        progressTimer_.Start();
    }
}

void EditorWindow::tellCopied() {
    const std::wstring_view words = text(Text::Copied);
    part<xaml::Controls::TextBlock>(content_, L"ProgressWords").Text(words);
    part<xaml::UIElement>(content_, L"Progress").Visibility(xaml::Visibility::Visible);
    picture_.say(words);
    progressTimer_.Interval(CopiedShows);  // then showProgress() takes it away
    progressTimer_.Start();
}

}  // namespace snip::recorder::editor

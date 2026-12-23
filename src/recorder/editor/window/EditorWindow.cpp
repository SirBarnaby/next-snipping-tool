#include "recorder/editor/window/EditorWindow.h"

#include "recorder/DecimalPoint.h"
#include "recorder/editor/window/Markup.h"
#include "text/Text.h"
#include "win/Clock.h"

#include <chrono>
#include <system_error>
#include <thread>
#include <utility>

namespace snip::recorder::editor {
namespace {

using winrt::box_value;
using winrt::Windows::System::VirtualKey;
using namespace std::chrono_literals;

// Narrower than this and the words beside the time go, then those beside the finished GIF.
constexpr double WithDelayWords = 960;
constexpr double WithFinishedWords = 820;

void workInTheBackground() { SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL); }

bool isDown(VirtualKey key) { return GetKeyState(static_cast<int>(key)) < 0; }

xaml::Controls::Grid load(const wchar_t* markup) {
    return xaml::Markup::XamlReader::Load(markup).as<xaml::Controls::Grid>();
}

}  // namespace

EditorWindow::EditorWindow(const Setup& setup, SaveDesk::App& app)
    : window_({.title = titleWords(setup.recording.saved.place),
               .size = {1048, 788},
               .least = {640, 480},
               .unseen = setup.unseen}),
      isUnseen_(setup.unseen),
      content_(load(WindowMarkup)),
      model_(setup.recording.clip),
      threads_(gif::EncodingThreads::countFor(std::thread::hardware_concurrency()), workInTheBackground),
      gif_(setup.recording.clip, setup.recording.gifBytes, setup.newFile, threads_,
           [this] { inbox_.add([this] { showFinished(); }); }),
      life_(model_,
            {.recording = setup.recording.number,
             .recorded = setup.recording.clip,
             .saved = setup.recording.saved,
             .later =
                 [this](std::function<void()> what) {
                     inbox_.add([this, what = std::move(what)] {
                         what();
                         goOn();
                     });
                 },
             .tell = {}},
            gif_, app, *this),
      picture_(content_, model_, edit(), later()),
      strip_(content_, model_, edit(), later()) {
    bind();
    window_.setContent(content_);
    refresh();
}

EditorWindow::~EditorWindow() {
    timer_.Stop();
    frames_.revoke();
}

void EditorWindow::run() {
    window_.show();
    picture_.focus();
    window_.run();
}

Later EditorWindow::later() {
    return [this](std::function<void()> what) { inbox_.add(std::move(what)); };
}

Edit EditorWindow::edit() {
    return [this](const std::function<void()>& change) {
        ownProblem_.reset();
        try {
            change();
        } catch (const std::system_error&) {  // frozen pictures go into a file
            ownProblem_ = ProblemWords{.what = std::wstring(text(Text::DiskFull)), .why = {}};
        }
        refresh();
    };
}

// Tips have windows of their own, which would reach the screen.
void EditorWindow::setTip(const xaml::DependencyObject& control, const std::wstring& words) const {
    if (!isUnseen_) {
        xaml::Controls::ToolTipService::SetToolTip(control, box_value(words));
    }
}

// ---- What the person does ----

void EditorWindow::bind() {
    const auto ctrl = [](const wchar_t* letter) { return text(Text::CtrlKey, {letter}); };
    const std::wstring none;
    const std::vector<std::pair<std::wstring_view, std::pair<Command, std::wstring>>> all{
        {L"Undo", {Command::Undo, ctrl(L"Z")}},
        {L"Redo", {Command::Redo, ctrl(L"Y")}},
        {L"ModeUndo", {Command::Undo, ctrl(L"Z")}},
        {L"ModeRedo", {Command::Redo, ctrl(L"Y")}},
        {L"Delete", {Command::Delete, std::wstring(text(Text::DeleteKey))}},
        {L"Crop", {Command::Crop, none}},
        {L"Resize", {Command::Resize, none}},
        {L"Freeze", {Command::Freeze, none}},
        {L"ShowPointer", {Command::ShowPointer, none}},
        {L"ShowChanges", {Command::ShowChanges, none}},
        {L"DeleteEveryOther", {Command::DeleteEveryOther, none}},
        {L"PlayBackAndForth", {Command::PlayBackAndForth, none}},
        {L"Copy", {Command::Copy, ctrl(L"C")}},
        {L"Save", {Command::Save, ctrl(L"S")}},
        {L"Done", {Command::Done, std::wstring(text(Text::EnterKey))}},
        {L"Cancel", {Command::Cancel, std::wstring(text(Text::EscKey))}},
        {L"PreviousFrame", {Command::PreviousFrame, std::wstring(text(Text::LeftKey))}},
        {L"Play", {Command::Play, std::wstring(text(Text::SpaceKey))}},
        {L"NextFrame", {Command::NextFrame, std::wstring(text(Text::RightKey))}},
    };
    for (const auto& [name, what] : all) {
        const auto control = part<xaml::Controls::Control>(content_, name);
        const Command command = what.first;
        buttons_.push_back({.command = command, .control = control, .key = what.second});
        if (command != Command::Resize) {  // that one opens the list of sizes
            control.as<xaml::Controls::Primitives::ButtonBase>().Click([this, command](const auto&, const auto&) { run(command); });
        }
    }
    content_.KeyDown([this](const auto&, const auto& key) { hearKey(key); });
    // The list has uses of its own for these, but here they mean something else.
    part<xaml::UIElement>(content_, L"Strip").PreviewKeyDown([this](const auto&, const xaml::Input::KeyRoutedEventArgs& key) {
        const VirtualKey pressed = key.Key();
        if (pressed == VirtualKey::Tab) {
            key.Handled(strip_.moveFocus(isDown(VirtualKey::Shift)));
        } else if (pressed == VirtualKey::Space || pressed == VirtualKey::Enter || pressed == VirtualKey::Escape) {
            hearKey(key);
        }
    });
    bindDelay();
    bindModes();
    bindSizes();
    part<xaml::Controls::Primitives::ButtonBase>(content_, L"CloseProblem").Click([this](const auto&, const auto&) {
        ownProblem_.reset();
        life_.forgetProblem();
    });
    const auto close = part<xaml::Controls::Control>(content_, L"CloseProblem");
    AutomationProperties::SetName(close, text(Text::Close));
    setTip(close, std::wstring(text(Text::Close)));
    setTip(part<xaml::DependencyObject>(content_, L"TrimStart"), std::wstring(text(Text::DragToTrim)));
    setTip(part<xaml::DependencyObject>(content_, L"TrimEnd"), std::wstring(text(Text::DragToTrim)));
    part<xaml::Controls::TextBlock>(content_, L"SavingWords").Text(text(Text::FinishingGif));
    part<xaml::Controls::TextBlock>(content_, L"FinishedWords").Text(text(Text::FinishedGif));

    timer_.Tick([this](const auto&, const auto&) {
        timer_.Stop();
        goOn();
    });
    window_.onClosing([this] {
        // Not from inside the message, because this may end the window.
        inbox_.add([this] {
            takeDelay();
            life_.close();
            goOn();
        });
        return false;
    });
    content_.SizeChanged([this](const auto&, const auto&) { adaptToWidth(); });
    content_.Loaded([this](const auto&, const auto&) {
        content_.XamlRoot().Changed([this, scale = content_.XamlRoot().RasterizationScale()](const auto& root, const auto&) mutable {
            if (std::exchange(scale, root.RasterizationScale()) != scale) {
                picture_.fit();
                strip_.fit();
            }
        });
    });
}

void EditorWindow::bindDelay() {
    const auto delay = part<xaml::Controls::TextBox>(content_, L"Delay");
    const auto words = part<xaml::Controls::TextBlock>(content_, L"DelayWords");
    words.Text(text(Text::ShownFor));
    AutomationProperties::SetName(delay, text(Text::ShownFor));
    setTip(delay, std::wstring(text(Text::ShownFor)));
    delay.LostFocus([this](const auto&, const auto&) { takeDelay(); });
    delay.GotFocus([delay](const auto&, const auto&) { delay.SelectAll(); });
    delay.KeyDown([this, delay](const auto&, const xaml::Input::KeyRoutedEventArgs& key) {
        const VirtualKey pressed = key.Key();
        if (pressed == VirtualKey::Enter) {
            takeDelay();
            delay.SelectAll();
        } else if (pressed == VirtualKey::Escape) {
            delay.Text(delayShown_);
            delay.SelectAll();
        } else if (pressed == VirtualKey::Up || pressed == VirtualKey::Down) {
            changeDelay(pressed == VirtualKey::Up ? 1 : -1);
        } else {
            return;
        }
        key.Handled(true);
    });
    for (const auto& [name, label, by] :
         {std::tuple(L"Longer", Text::Longer, 1), std::tuple(L"Shorter", Text::Shorter, -1)}) {
        const auto button = part<xaml::Controls::Primitives::RepeatButton>(content_, name);
        AutomationProperties::SetName(button, text(label));
        setTip(button, std::wstring(text(label)));
        button.Click([this, by](const auto&, const auto&) { changeDelay(by); });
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
    const auto sizes = part<xaml::Controls::MenuFlyout>(content_, L"Sizes");
    sizes.ShouldConstrainToRootBounds(isUnseen_);
    for (const std::uint32_t percent : EditorModel::Percents) {
        xaml::Controls::ToggleMenuFlyoutItem item;
        item.Click([this, percent](const auto&, const auto&) { edit()([&] { model_.resize(percent); }); });
        sizes.Items().Append(item);
    }
}

void EditorWindow::run(Command command) {
    takeDelay();
    if (command == Command::Copy || command == Command::Save) {
        if (model_.look(command).isOn) {
            command == Command::Save ? life_.save(now()) : life_.copy(now());
            goOn();
        }
        return;
    }
    const Mode before = model_.mode();
    edit()([&] { model_.run(command, now()); });
    if (model_.mode() != before) {
        picture_.focus();  // the button is gone, and the keys are for the picture now
    }
}

void EditorWindow::hearKey(const xaml::Input::KeyRoutedEventArgs& key) {
    if (!key.Handled() && !isDown(VirtualKey::Menu) && press(key.Key(), isDown(VirtualKey::Control), isDown(VirtualKey::Shift))) {
        key.Handled(true);
    }
}

bool EditorWindow::press(VirtualKey key, bool ctrl, bool shift) {
    if (ctrl) {
        // In the box for the time these are for the words in it.
        const bool isForWords = isTyping() && key != VirtualKey::S;
        switch (isForWords ? VirtualKey::None : key) {
            case VirtualKey::Z: run(shift ? Command::Redo : Command::Undo); return true;
            case VirtualKey::Y: run(Command::Redo); return true;
            case VirtualKey::C: run(Command::Copy); return true;
            case VirtualKey::S: run(Command::Save); return true;
            case VirtualKey::A: edit()([&] { model_.selectAll(); }); return true;
            default: return false;
        }
    }
    if (isTyping()) {
        return false;
    }
    if (pressInMode(key, shift)) {
        return true;
    }
    switch (key) {
        case VirtualKey::Delete: run(Command::Delete); return true;
        case VirtualKey::Space: run(Command::Play); return true;
        case VirtualKey::Left:
        case VirtualKey::Right: {
            const int by = key == VirtualKey::Left ? -1 : 1;
            if (!strip_.moveEnd(by) && (by > 0 || model_.current() > 0)) {
                edit()([&] { model_.select(model_.current() + static_cast<std::size_t>(by), shift); });
            }
            return true;
        }
        case VirtualKey::Home: edit()([&] { model_.select(0, shift); }); return true;
        case VirtualKey::End: edit()([&] { model_.select(model_.clip().frames.size() - 1, shift); }); return true;
        case VirtualKey::Enter: return strip_.dropEnd(true);
        case VirtualKey::Escape: return strip_.dropEnd(false);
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
    const int right = key == VirtualKey::Right ? 1 : key == VirtualKey::Left ? -1 : 0;
    const int down = key == VirtualKey::Down ? 1 : key == VirtualKey::Up ? -1 : 0;
    if (right == 0 && down == 0) {
        return false;
    }
    edit()([&] {
        model_.dragCrop(model_.cropFrame(), shift ? CropGrip::BottomRight : CropGrip::Whole, right, down);
    });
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
    edit()([&] {
        if (typed) {
            model_.setDelay(*typed);
        }
    });
}

void EditorWindow::changeDelay(int hundredths) {
    takeDelay();
    const auto& frames = model_.clip().frames;
    const Hundredths now = model_.delay().value_or(frames[model_.current()].delay);
    edit()([&] { model_.setDelay(now + Hundredths{hundredths}); });
}

// ---- What the window shows ----

void EditorWindow::refresh() {
    gif_.follow(model_.clip());
    showButtons();
    showSizes();
    showMode();
    showTimes();
    showFinished();
    showProblem();
    picture_.refresh();
    strip_.refresh();
    setPlaying();
}

void EditorWindow::showButtons() {
    for (const Button& button : buttons_) {
        const CommandLook look = model_.look(button.command);
        const auto& control = button.control;
        control.IsEnabled(look.isOn);
        if (const auto toggle = control.try_as<xaml::Controls::AppBarToggleButton>()) {
            toggle.IsChecked(look.isChecked);
            toggle.Label(look.words);
        } else if (const auto plain = control.try_as<xaml::Controls::AppBarButton>()) {
            plain.Label(look.words);
        }
        if (AutomationProperties::GetName(control) != look.name) {
            AutomationProperties::SetName(control, look.name);
            AutomationProperties::SetAcceleratorKey(control, button.key);
            setTip(control, button.key.empty() ? look.words : text(Text::TooltipWithShortcut, {look.words, button.key}));
        }
    }
    part<xaml::Controls::Button>(content_, L"Play").Content(box_value(model_.isPlaying() ? L"\uE769" : L"\uE768"));
}

void EditorWindow::showSizes() {
    const auto items = part<xaml::Controls::MenuFlyout>(content_, L"Sizes").Items();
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

void EditorWindow::showMode() {
    const Mode mode = model_.mode();
    part<xaml::UIElement>(content_, L"UsualRow").Visibility(visibleIf(mode == Mode::Usual));
    part<xaml::UIElement>(content_, L"ModeRow").Visibility(visibleIf(mode != Mode::Usual));
    part<xaml::UIElement>(content_, L"StrokeBar").Visibility(visibleIf(mode == Mode::Freezing));
    part<xaml::UIElement>(content_, L"Brush").Visibility(visibleIf(mode == Mode::Freezing));
    const Area& crop = model_.cropFrame();
    part<xaml::Controls::TextBlock>(content_, L"ModeWords")
        .Text(mode == Mode::Freezing
                  ? winrt::hstring(text(Text::FreezeHelp))
                  : winrt::hstring(text(Text::AreaSize, {std::to_wstring(crop.width()), std::to_wstring(crop.height())})));
    const bool showsChanges = model_.look(Command::ShowChanges).isChecked && mode != Mode::Cropping;
    part<xaml::UIElement>(content_, L"Note").Visibility(visibleIf(showsChanges));
    part<xaml::Controls::TextBlock>(content_, L"NoteWords").Text(text(Text::ShowChangesNote));
}

void EditorWindow::showTimes() {
    const std::size_t count = model_.clip().frames.size();
    part<xaml::Controls::TextBlock>(content_, L"Position").Text(framePosition(model_.current(), count));
    part<xaml::Controls::TextBlock>(content_, L"WidestPosition").Text(framePosition(count - 1, count));
    const std::optional<Hundredths> delay = model_.delay();
    const winrt::hstring words(delay ? secondsWords(*delay, decimalPoint()) : L"");
    const auto box = part<xaml::Controls::TextBox>(content_, L"Delay");
    if (words != delayShown_ || !isTyping()) {
        delayShown_ = words;
        box.Text(words);
    }
    const bool isOn = model_.mode() == Mode::Usual;
    for (const wchar_t* const name : {L"Delay", L"Longer", L"Shorter"}) {
        part<xaml::Controls::Control>(content_, name).IsEnabled(isOn);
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
}

void EditorWindow::showProblem() {
    std::optional<ProblemWords> words = ownProblem_;
    if (!words && life_.problem()) {
        words = problemWords(*life_.problem(), life_.place());
    }
    part<xaml::UIElement>(content_, L"Problem").Visibility(visibleIf(words.has_value()));
    const auto problem = part<xaml::Controls::TextBlock>(content_, L"ProblemWords");
    const winrt::hstring all(!words ? L"" : words->why.empty() ? words->what : words->what + L"\n" + words->why);
    if (problem.Text() != all) {
        problem.Text(all);
        announce(content_, all);
    }
    const bool isSaving = life_.isSaving();
    const auto ring = part<xaml::Controls::ProgressRing>(content_, L"SavingRing");
    if (ring.IsActive() != isSaving) {
        ring.IsActive(isSaving);
        part<xaml::UIElement>(content_, L"Saving").Visibility(visibleIf(isSaving));
        announce(content_, isSaving ? text(Text::FinishingGif) : std::wstring_view{});
    }
}

void EditorWindow::adaptToWidth() {
    const double width = content_.ActualWidth();
    part<xaml::UIElement>(content_, L"DelayWords").Visibility(visibleIf(width >= WithDelayWords));
    part<xaml::UIElement>(content_, L"FinishedWords").Visibility(visibleIf(width >= WithFinishedWords));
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
    const std::size_t before = model_.current();
    if (model_.play(now()) && model_.current() != before) {
        showTimes();
        picture_.refresh();
        strip_.follow();
    }
}

// ---- Saving, and the end ----

void EditorWindow::hear(const link::Message& message) {
    inbox_.add([this, message] {
        life_.hear(message, now());
        goOn();
    });
}

void EditorWindow::goOn() {
    if (!window_.window()) {
        return;
    }
    const std::optional<Time> next = life_.goOn(now());
    showProblem();
    if (next) {
        const auto wait = std::max<Time>(*next - now(), 1ms);
        timer_.Interval(std::chrono::duration_cast<winrt::Windows::Foundation::TimeSpan>(wait));
        timer_.Start();
    }
}

void EditorWindow::askToSave() {
    const auto answer = [this](EditorLife::Answer given) {
        inbox_.add([this, given] {
            life_.answered(given, now());
            goOn();
        });
    };
    if (question_) {  // the last one is still fading out
        answer(EditorLife::Answer::Cancel);
        return;
    }
    question_ = xaml::Controls::ContentDialog();
    question_.XamlRoot(window_.root().XamlRoot());
    question_.RequestedTheme(window_.root().RequestedTheme());
    question_.Content(box_value(text(Text::SaveChangesQuestion)));
    question_.PrimaryButtonText(text(Text::Save));
    question_.SecondaryButtonText(text(Text::DontSave));
    question_.CloseButtonText(text(Text::Cancel));
    question_.DefaultButton(xaml::Controls::ContentDialogButton::Primary);
    // Not when it has closed, because it takes its time for that. The first answer counts.
    question_.PrimaryButtonClick([answer](const auto&, const auto&) { answer(EditorLife::Answer::Save); });
    question_.SecondaryButtonClick([answer](const auto&, const auto&) { answer(EditorLife::Answer::DontSave); });
    question_.CloseButtonClick([answer](const auto&, const auto&) { answer(EditorLife::Answer::Cancel); });
    question_.Closing([answer](const auto&, const auto&) { answer(EditorLife::Answer::Cancel); });  // with Esc
    // One that is answered before it is quite open would stay open.
    question_.Opened([this](const auto&, const auto&) {
        inbox_.add([this] {
            if (question_ && !life_.isAsking()) {
                question_.Hide();
            }
        });
    });
    question_.Closed([this](const auto&, const auto&) { inbox_.add([this] { question_ = nullptr; }); });
    question_.ShowAsync();
}

void EditorWindow::hide() {
    if (model_.isPlaying()) {
        run(Command::Play);
    }
    ShowWindow(window_.window(), SW_HIDE);
}

void EditorWindow::show() {
    window_.show();
    if (!isUnseen_) {
        window_.bringForward();
    }
    showProblem();
}

void EditorWindow::end() { window_.close(); }

void EditorWindow::tellAboutSaving() {
    window_.setTitle(titleWords(life_.place()));
    showProblem();
}

}  // namespace snip::recorder::editor

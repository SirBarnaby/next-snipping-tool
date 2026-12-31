#include "recorder/editor/window/EditorWindow.h"

#include "core/FileNames.h"
#include "recorder/Background.h"
#include "recorder/DecimalPoint.h"
#include "recorder/FrameRenderer.h"
#include "recorder/KnownFailure.h"
#include "recorder/editor/EditorKeys.h"
#include "recorder/editor/window/Common.h"
#include "recorder/editor/window/Dense.h"
#include "recorder/editor/window/Markup.h"
#include "text/Text.h"
#include "win/Clock.h"
#include "win/EvenIfItFails.h"

#include <algorithm>
#include <chrono>
#include <limits>
#include <system_error>
#include <thread>
#include <utility>

namespace snip::recorder::editor {
namespace {

using controls::isDown;
using winrt::Windows::System::VirtualKey;
using xaml::Controls::TextBlock;
using namespace std::chrono_literals;

// More of them would each hold pictures of the whole screen, and hardly be quicker.
constexpr std::size_t MostThreads = 8;
constexpr auto BeforeProgress = 500ms;  // nobody has to read about what is over at once
constexpr auto CopiedShows = 2s;
constexpr double KeyMoves = 48;  // the picture, with an arrow key
constexpr int FarNudge = 10;     // of what was put on it, with Shift

// The parts of the window that F6 goes through.
constexpr const wchar_t* Regions[] = {L"CommandRow", L"OptionsRow", L"ToolsPlace", L"PicturePlace", L"Panel", L"PlayingRow", L"StripRow", L"StatusRow"};

winrt::Windows::Foundation::TimeSpan asTimeSpan(std::chrono::nanoseconds time) {
    return std::chrono::duration_cast<winrt::Windows::Foundation::TimeSpan>(time);
}

bool isArrow(VirtualKey key) { return key >= VirtualKey::Left && key <= VirtualKey::Down; }

struct Direction {
    int right = 0;
    int down = 0;
};

// Nowhere for any other key.
Direction directionOf(VirtualKey key) {
    switch (key) {
        case VirtualKey::Left: return {.right = -1};
        case VirtualKey::Right: return {.right = 1};
        case VirtualKey::Up: return {.down = -1};
        case VirtualKey::Down: return {.down = 1};
        default: return {};
    }
}

}  // namespace

controls::ControlsWindow::Options EditorWindow::options(const std::wstring& place, bool unseen) {
    return {.title = titleWords(place), .size = {1136, 788}, .least = {640, 480}, .unseen = unseen};
}

EditorWindow::EditorWindow(const Setup& setup, SaveDesk::App& app, std::unique_ptr<controls::ControlsWindow> window)
    : ownWindow_(window ? std::move(window)
                        : std::make_unique<controls::ControlsWindow>(options(setup.recording.saved.place, setup.unseen))),
      window_(*ownWindow_),
      content_(xaml::Markup::XamlReader::Load(windowMarkup()).as<xaml::Controls::Grid>()),
      doors_(setup.doors),
      recordedBytes_(setup.recording.gifBytes),
      model_(setup.recording.clip, setup.recording.edited, markPaint()),
      threads_(std::min(gif::EncodingThreads::countFor(std::thread::hardware_concurrency()), MostThreads),
               [this] { background_.join(); }),
      gif_(setup.recording.latest(), setup.recording.gifBytes, setup.newFile, threads_,
           [this] { inbox_.add([this] { hearFinished(); }); }, FinishedGif::ShortestWait, [this] { background_.join(); },
           setup.file, setup.recording.frameBytes),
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
             .offer = setup.offer,
             .hasFolder = setup.doors.hasFolder},
            gif_, app, *this),
      // Not from inside the question, since Windows' own window for files can open now.
      question_(window_, std::wstring(text(Text::SaveChangesQuestion)),
                [this](EditorLife::Answer answer) {
                    inbox_.add([this, answer] {
                        life_.answered(answer);
                        goOn();
                    });
                }),
      textPercent_(setup.textPercent),
      picture_(content_, model_, pictureDoors()),
      strip_(content_, model_, sizes_,
             [this](const auto& how) {
                 boxes_.settle();  // it was typed for the frames that were chosen until now
                 picture_.endWriting();
                 change(how);
             },
             later()),
      boxes_(content_, window_, model_, [this](const auto& how) { change(how); }, [this] { leave(); }),
      options_(content_, window_, model_, picture_,
               {.change = [this](const auto& how) { change(how); }, .settle = [this] { settle(); }, .leave = [this] { leave(); }}),
      menu_(model_, window_.isUnseen(),
            [this](const auto& how) {
                settle();
                change(how);
            },
            [this](Command command) { run(command); }) {
    bindCommands();
    bindKeys();
    bindStrip();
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

PictureView::Doors EditorWindow::pictureDoors() {
    return {.change = [this](const auto& how) { change(how); },
            .later = later(),
            .looked =
                [this] {
                    showPointed();
                    options_.showZoom();
                },
            .picked = [this](Rgb color) { takeColor(color); },
            .menu =
                [this](winrt::Windows::Foundation::Point at) {
                    const auto here = content_.TransformToVisual(nullptr).Inverse().TransformPoint(at);
                    model_.marks().hasChosen() ? menu_.openForMarks(content_, here) : menu_.open(content_, here);
                },
            .written = [this] { return gif_.known(); },
            .typed = [this] { showButtons(); }};
}

MarkPaint EditorWindow::markPaint() {
    return {.measured = [this](marks::Mark mark) { return painter().measured(std::move(mark)); },
            .picture = [this](const marks::Mark& mark) {
                return std::make_shared<const marks::MarkPicture>(painter().paint(mark, asRect(model_.clip().store->area())));
            }};
}

marks::MarkPainter& EditorWindow::painter() { return painter_ ? *painter_ : painter_.emplace(); }

void EditorWindow::change(const std::function<void()>& how) {
    ownProblem_.reset();
    try {
        how();
    } catch (const std::exception&) {  // these need new room on the disk, or Windows to paint
        const Tool tool = model_.tool();
        const Text what = tool == Tool::Blur     ? Text::CouldNotBlur
                          : tool == Tool::Fill   ? Text::CouldNotFill
                          : tool == Tool::Freeze ? Text::CouldNotFreeze
                                                 : Text::CouldNotDraw;
        ownProblem_ = problemWords(what, knownFailure(std::current_exception()));
    }
    refresh();
}

// ---- What the person does ----

void EditorWindow::bindCommands() {
    for (const auto& [command, name] : commandParts()) {
        const auto control = part<xaml::Controls::Primitives::ButtonBase>(content_, name);
        const auto words = content_.FindName(std::wstring(name) + L"Words").try_as<TextBlock>();
        AutomationProperties::SetAcceleratorKey(control, keyWords(command));
        control.Click([this, which = command](const auto&, const auto&) { run(meant(which)); });
        buttons_.push_back({.command = command, .control = control, .words = words});
    }
    for (const wchar_t* const name : {L"Sharp", L"OnlyChosen"}) {
        makeDense(part<xaml::Controls::CheckBox>(content_, name));
    }
}

void EditorWindow::bindKeys() {
    content_.KeyDown([this](const auto&, const auto& key) { hearKey(key); });
    window_.onKey([this](const auto& key) { hearKey(key); });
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

void EditorWindow::bindStrip() {
    constexpr int Step = 20;
    strip_.onClickBeside([this] { leave(); });
    strip_.onMenu([this](const xaml::UIElement& on, winrt::Windows::Foundation::Point at) { menu_.open(on, at); });
    const auto slider = part<xaml::Controls::Slider>(content_, L"StripSize");
    setName(window_, slider, std::wstring(text(Text::StripSize)));
    slider.Minimum(FrameStrip::SmallestSize);
    slider.Maximum(FrameStrip::LargestSize);
    slider.StepFrequency(Step);
    slider.LargeChange(Step);
    slider.SmallChange(Step);
    slider.Value(strip_.size());
    slider.ValueChanged([this](const auto&, const auto& change) { strip_.setSize(static_cast<int>(change.NewValue())); });
    makeDense(slider);
    for (const auto& [part, words, by] : {std::tuple(L"SmallerFrames", Text::SmallerFrames, -Step), std::tuple(L"LargerFrames", Text::LargerFrames, Step)}) {
        const auto button = editor::part<xaml::Controls::Button>(content_, part);
        setName(window_, button, std::wstring(text(words)));
        button.Click([this, slider, by](const auto&, const auto&) { slider.Value(strip_.size() + by); });
    }
}

// What never changes.
void EditorWindow::bindWords() {
    const auto close = part<xaml::Controls::Button>(content_, L"CloseProblem");
    setName(window_, close, std::wstring(text(Text::Close)));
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
    content_.SizeChanged([this](const auto&, const auto&) { fitRows(); });
}

void EditorWindow::run(Command command) {
    settle();
    switch (command) {
        case Command::Save:
        case Command::SaveAs:
        case Command::CopyGif: save(command); return;
        case Command::SaveFrame: saveFrame(); return;
        default: break;
    }
    const Tool before = model_.tool();
    change([&] { model_.run(command, now()); });
    if (model_.tool() != before) {
        leave();  // the button is gone, and the keys are for the picture now
    }
}

void EditorWindow::save(Command command) {
    if (command == Command::Save && !life_.canSave()) {
        return;
    }
    const auto act = [this, command] {
        switch (command) {
            case Command::Save: life_.save(); break;
            case Command::SaveAs: life_.saveAs(); break;
            default: life_.copy(); break;
        }
        showButtons();
        goOn();
    };
    // Not from inside the click or the key, if Windows' own window for files can open now.
    const bool asks = command == Command::SaveAs || (command == Command::Save && life_.asksForPlace());
    if (asks && !window_.isUnseen()) {
        inbox_.add(act);
    } else {
        act();
    }
}

void EditorWindow::saveFrame() {
    stopPlaying();
    inbox_.add([this, clip = model_.clip(), frame = model_.current()] {
        ownProblem_.reset();
        try {
            if (const auto file = doors_.saveFrame(window_.window(), life_.place(), frame, FrameRenderer(clip).render(clip.frames[frame]))) {
                showDone(text(Text::SavedOne, {folderName(folderOf(*file))}));
            }
        } catch (const std::exception&) {
            ownProblem_ = problemWords(Text::CouldNotSavePicture, knownFailure(std::current_exception()));
        }
        showProblem();
    });
}

void EditorWindow::takeColor(Rgb color) {
    bool wasForATool = false;
    change([&] { wasForATool = model_.pickColor(color); });
    if (wasForATool) {
        return;
    }
    doors_.copyWords(colorWords(color));
    showDone(text(Text::Copied));
}

void EditorWindow::settle() {
    boxes_.settle();
    options_.settle();
    picture_.endWriting();
    strip_.settle();
}

void EditorWindow::leave() { picture_.focus(); }

// What is only begun, but looks done to the person.
void EditorWindow::takeWhatShows() {
    settle();
    if (model_.hasCropToApply()) {
        run(Command::ApplyCrop);
    }
}

// What becomes of the editor is decided at once, so that whoever wants the window next hears the truth.
void EditorWindow::close() {
    takeWhatShows();
    life_.close();
    goOnSoon();
}

// ---- Keys ----

void EditorWindow::hearKey(const xaml::Input::KeyRoutedEventArgs& key) {
    if (!key.Handled() && !isDown(VirtualKey::Menu) && press(key.Key(), isDown(VirtualKey::Control), isDown(VirtualKey::Shift))) {
        key.Handled(true);
    }
}

xaml::DependencyObject EditorWindow::focused() const {
    const auto root = content_.XamlRoot();
    return root ? xaml::Input::FocusManager::GetFocusedElement(root).try_as<xaml::DependencyObject>() : nullptr;
}

bool EditorWindow::press(VirtualKey key, bool ctrl, bool shift) {
    const xaml::DependencyObject at = focused();
    if (key == VirtualKey::F6) {
        moveOn(shift);
        return true;
    }
    if (at.try_as<xaml::Controls::TextBox>() && !(ctrl && key == VirtualKey::S)) {
        return false;  // it is for the words in the box
    }
    if (ctrl) {
        if (pressToZoom(key)) {
            return true;
        }
        if (key == VirtualKey::C && !shift && !strip_.hasFocus()) {
            const Command copy = model_.meant(Command::Copy);
            run(copy == Command::Copy ? Command::CopyGif : copy);  // nobody has turned to the frames
            return true;
        }
    } else {
        if (at.try_as<xaml::Controls::ComboBox>()) {
            return false;  // it looks for words that begin like this
        }
        if (pressForMarks(key, shift)) {
            return true;
        }
        if (key == VirtualKey::Tab) {
            return false;
        }
        if (key == VirtualKey::Enter || key == VirtualKey::Escape) {
            return endWhatIsBegun(key == VirtualKey::Enter);
        }
        if (isArrow(key)) {
            return !at.try_as<xaml::Controls::Primitives::ButtonBase>() && pressArrow(key, shift);  // else to the next button
        }
        if (shift && (key == VirtualKey::Home || key == VirtualKey::End)) {
            change([&] { model_.select(key == VirtualKey::Home ? 0 : model_.clip().frames.size() - 1, true); });
            return true;
        }
        if (key == VirtualKey::D && !shift) {
            boxes_.focus(Setting::Delay);
            return true;
        }
    }
    const KeyPress press{.key = static_cast<int>(key), .ctrl = ctrl, .shift = shift};
    if (const std::optional<Tool> tool = toolOf(press)) {
        options_.choose(*tool);
        return true;
    }
    const std::optional<Command> command = commandOf(press);
    if (command) {
        run(meant(*command));
    }
    return command.has_value();
}

Command EditorWindow::meant(Command command) const { return strip_.hasFocus() ? command : model_.meant(command); }

// While the picture has the focus. Tab goes from one to the next, and after the last one on as usual.
bool EditorWindow::pressForMarks(VirtualKey key, bool shift) {
    marks::MarkHand& hand = model_.marks().hand();
    if (key == VirtualKey::Escape && (hand.isBusy() || model_.marks().hasChosen())) {
        change([&] { hand.isBusy() ? hand.release(false) : hand.letGo(); });
        return true;
    }
    if (!model_.isMarking() || !picture_.hasFocus() || hand.isBusy()) {
        return false;
    }
    if (key == VirtualKey::Tab) {
        bool isThere = false;
        change([&] { isThere = model_.chooseNextMark(!shift); });
        return isThere;
    }
    if (!model_.marks().hasChosen()) {
        return false;
    }
    if (key == VirtualKey::Enter) {
        change([&] { hand.writeInChosen(); });
        return hand.writing() != nullptr;
    }
    if (!isArrow(key)) {
        return false;
    }
    const auto [right, down] = directionOf(key);
    const int by = shift ? FarNudge : 1;
    change([&] { hand.nudge(right * by, down * by); });
    return true;
}

bool EditorWindow::pressToZoom(VirtualKey key) {
    switch (static_cast<int>(key)) {
        case '0':
        case VK_NUMPAD0: picture_.zoomTo(Zoom::Fit); return true;
        case '1':
        case VK_NUMPAD1: picture_.zoomTo(100); return true;
        case VK_OEM_PLUS:
        case VK_ADD: picture_.zoomBy(true); return true;
        case VK_OEM_MINUS:
        case VK_SUBTRACT: picture_.zoomBy(false); return true;
        default: return false;
    }
}

// With Enter or Esc. False if there is nothing of the kind.
bool EditorWindow::endWhatIsBegun(bool counts) {
    if (strip_.dropEnd(counts)) {
        return true;
    }
    if (model_.hasCropToApply()) {
        run(counts ? Command::ApplyCrop : Command::CancelCrop);
        return true;
    }
    if (model_.isDragging() && !counts) {
        change([this] { model_.endStroke(false); });
        return true;
    }
    if (model_.tool() == Tool::Select || (counts && model_.tool() != Tool::Crop)) {
        return false;
    }
    options_.choose(Tool::Select);
    return true;
}

// The end of the strip that has the focus, the frame for cropping, the picture, or on to the next frame.
bool EditorWindow::pressArrow(VirtualKey key, bool shift) {
    const auto [right, down] = directionOf(key);
    if (right != 0 && strip_.moveEnd(right)) {
        return true;
    }
    if (!strip_.hasFocus()) {
        if (model_.tool() == Tool::Crop) {  // with Shift its lower right corner, as when an area is chosen
            change([&] { model_.dragCrop(model_.cropFrame(), shift ? CropGrip::BottomRight : CropGrip::Whole, right, down); });
            return true;
        }
        if (model_.tool() == Tool::Hand && picture_.move(-right * KeyMoves, -down * KeyMoves)) {
            return true;
        }
    }
    if (right == 0) {
        return false;
    }
    if (right > 0 || model_.current() > 0) {
        change([&] { model_.select(model_.current() + static_cast<std::size_t>(right), shift); });
    }
    return true;
}

void EditorWindow::moveOn(bool back) {
    constexpr int Count = static_cast<int>(std::size(Regions));
    int now = -1;
    for (xaml::DependencyObject at = focused(); at && now < 0; at = xaml::Media::VisualTreeHelper::GetParent(at)) {
        const auto element = at.try_as<xaml::FrameworkElement>();
        const auto found = std::ranges::find_if(Regions, [&](const wchar_t* name) { return element && element.Name() == name; });
        now = found == std::end(Regions) ? -1 : static_cast<int>(found - std::begin(Regions));
    }
    now = now < 0 && back ? 0 : now;
    for (int i = 1; i <= Count; ++i) {
        const wchar_t* const name = Regions[(now + (back ? Count - i : i)) % Count];
        if (std::wstring_view(name) == L"StripRow" && strip_.focusFrame()) {
            return;  // or the first one there would be the start of the GIF, and an arrow key would cut off a frame
        }
        const auto next = xaml::Input::FocusManager::FindFirstFocusableElement(part<xaml::DependencyObject>(content_, name)).try_as<xaml::Controls::Control>();
        if (next && next.Focus(xaml::FocusState::Keyboard)) {
            return;
        }
    }
}

// ---- What the window shows ----

void EditorWindow::refresh() {
    gif_.follow(model_.clip());
    (void)sizes_.follow(model_.clip(), gif_.known());
    showButtons();
    boxes_.refresh();
    options_.refresh();
    showNote();
    picture_.refresh();
    options_.showZoom();
    showFinished();
    strip_.refresh();
    showProblem();
    setPlaying();
    sayWhereItIs();
    if (!painter_ && model_.isMarking() && model_.tool() != Tool::Select) {  // or the first mark would have to wait for it
        inbox_.add([this] { evenIfItFails([this] { painter().getReady(); }); });
    }
}

void EditorWindow::showButtons() {
    for (const Button& button : buttons_) {
        const CommandLook look = model_.look(meant(button.command));
        const auto& control = button.control;
        control.IsEnabled(look.isOn && (button.command != Command::Save || life_.canSave() || picture_.hasWords()));
        if (const auto toggle = control.try_as<xaml::Controls::Primitives::ToggleButton>()) {
            toggle.IsChecked(look.isChecked);
        }
        if (button.words) {
            button.words.Text(look.words);
        }
        if (AutomationProperties::GetName(control) != look.name) {
            setName(window_, control, look.name, keyWords(button.command));
        }
    }
    part<xaml::Controls::Button>(content_, L"Play").Content().as<xaml::Controls::FontIcon>().Glyph(model_.isPlaying() ? L"\uE769" : L"\uE768");
}

void EditorWindow::showNote() {
    part<xaml::UIElement>(content_, L"Note").Visibility(visibleIf(model_.look(Command::ShowChanges).isChecked));
    setWords(L"NoteWords", std::wstring(text(model_.comparedWith() || model_.isPlaying() ? Text::ShowChangesNote : Text::ShowChangesFirst)));
}

void EditorWindow::setWords(const wchar_t* name, const std::wstring& words) { part<TextBlock>(content_, name).Text(words); }

// Where it is in the GIF, and what is chosen.
void EditorWindow::showTimes() {
    const std::vector<ClipFrame>& frames = model_.clip().frames;
    const std::size_t current = model_.current();
    setWords(L"Position", framePosition(current, frames.size()));
    setWords(L"WidestPosition", framePosition(frames.size() - 1, frames.size()));
    Hundredths before{0};
    for (std::size_t i = 0; i < current; ++i) {
        before += frames[i].delay;
    }
    const std::wstring all = secondsWords(model_.clip().length(), decimalPoint());
    setWords(L"Moment", text(Text::TimePosition, {secondsWords(before, decimalPoint()), all}));
    setWords(L"WidestMoment", text(Text::TimePosition, {all, all}));
    setWords(L"Chosen", model_.isPlaying() ? std::wstring{} : chosenWords(model_.selectedCount(), sizes_.of(model_.selection()), decimalPoint()));
}

// The GIF was written, or couldn't be.
void EditorWindow::hearFinished() {
    if (sizes_.follow(model_.clip(), gif_.known())) {
        strip_.showSizes();
        picture_.refresh();  // its colors are known now too
    }
    showFinished();
}

void EditorWindow::showFinished() {
    constexpr double Pale = 0.4;  // until the new one is known
    const FinishedGif::Size size = gif_.size();
    const GifWords words = gifWords(model_.clip(), size.bytes, decimalPoint());
    setWords(L"PixelsOfGif", words.pixels);
    setWords(L"RateOfGif", words.rate);
    setWords(L"FramesOfGif", words.frames);
    setWords(L"LengthOfGif", words.length);
    setWords(L"ColorsOfGif", words.colors);
    setWords(L"SizeOfGif", words.size);
    setWords(L"SizeAsRecorded", recordedSizeWords(size.bytes, recordedBytes_, decimalPoint()));
    part<xaml::UIElement>(content_, L"SizeOfGif").Opacity(size.isOld ? Pale : 1);
    AutomationProperties::SetName(part<xaml::UIElement>(content_, L"Finished"), words.name);
    showTimes();

    // Every tool has other options.
    auto letters = static_cast<std::size_t>(model_.marks().shownTool().value_or(model_.tool()));
    for (const wchar_t* const name : {L"PixelsOfGif", L"RateOfGif", L"FramesOfGif", L"LengthOfGif", L"ColorsOfGif", L"SizeOfGif", L"SizeAsRecorded",
                                      L"WidestPosition", L"WidestMoment", L"Chosen", L"ToolHelp", L"OnlyChosenWords"}) {
        letters = letters * 31 + part<TextBlock>(content_, name).Text().size();
    }
    letters = letters * 31 + options_.groups();
    if (std::exchange(lettersInRows_, letters) != letters) {
        fitRows();
    }
}

void EditorWindow::showPointed() {
    const std::optional<PictureView::Pointed>& at = picture_.pointed();
    part<xaml::UIElement>(content_, L"PointPlace").Opacity(at ? 1 : 0);
    part<xaml::UIElement>(content_, L"PointColor").Opacity(at ? 1 : 0);  // and not gone, or the row would jump
    if (at) {
        setWords(L"PointPlace", text(Text::PlaceUnderPointer, {std::to_wstring(at->x), std::to_wstring(at->y)}));
        setWords(L"PointColorWords", colorWords(at->color));
        part<xaml::Controls::Border>(content_, L"PointColorShown").Background(xaml::Media::SolidColorBrush(controls::toColor(at->color)));
    }
}

void EditorWindow::showProblem() {
    std::optional<ProblemWords> words = ownProblem_;
    if (!words && life_.problem()) {
        words = problemWords(*life_.problem(), life_.place());
    }
    part<xaml::UIElement>(content_, L"Problem").Visibility(visibleIf(words.has_value()));
    const auto problem = part<TextBlock>(content_, L"ProblemWords");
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
        part<TextBlock>(content_, L"ProgressWords").Text(words);
        picture_.say(words);
    }
    const auto ring = part<xaml::Controls::ProgressRing>(content_, L"ProgressRing");
    ring.IsActive(isBusy);
    ring.Visibility(visibleIf(isBusy));
    part<xaml::UIElement>(content_, L"Progress").Visibility(visibleIf(isBusy));
}

void EditorWindow::showDone(std::wstring_view words) {
    part<TextBlock>(content_, L"ProgressWords").Text(words);
    part<xaml::UIElement>(content_, L"Progress").Visibility(xaml::Visibility::Visible);
    picture_.say(words);
    progressTimer_.Interval(CopiedShows);  // then showProgress() takes it away
    progressTimer_.Start();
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
    const int textPercent = textPercent_ != 0 ? textPercent_ : window_.look().textPercent;
    strip_.fit(textPercent);
    boxes_.fit(textPercent);
    options_.fit(textPercent);
    optionsFitIn_ = 0;
    fitRows();
}

void EditorWindow::fitRows() {
    if (content_.ActualWidth() <= 0) {
        return;
    }
    static constexpr const wchar_t* Commands[] = {L"PlayBackAndForthWords", L"ReverseWords", L"DeleteEveryOtherWords", L"ShowChangesWords",
                                                  L"ShowPointerWords",      L"SaveAsWords",  L"CopyGifWords",          L"SaveWords"};
    static constexpr const wchar_t* Options[] = {L"ToolHelp"};
    static constexpr const wchar_t* Playing[] = {L"Chosen", L"StripSize", L"MomentPlace", L"PositionPlace"};
    static constexpr const wchar_t* Status[] = {L"SizeAsRecorded", L"PointPlace", L"PointColor", L"ColorsOfGif", L"RateOfGif", L"LengthOfGif", L"FramesOfGif", L"PixelsOfGif"};
    leaveOut(L"CommandRow", Commands);
    options_.standIn(std::numeric_limits<double>::infinity());
    leaveOut(L"OptionsRow", Options);
    const xaml::Thickness around = part<xaml::Controls::Grid>(content_, L"OptionsRow").Padding();
    options_.standIn(content_.ActualWidth() - around.Left - around.Right);
    keepHeightOfOptions();
    leaveOut(L"PlayingRow", Playing);
    leaveOut(L"StatusRow", Status);
}

// With large text some tools need two rows for their options. The others leave that room then, or the picture
// would move up and down with every tool.
void EditorWindow::keepHeightOfOptions() {
    constexpr float Unlimited = std::numeric_limits<float>::infinity();
    constexpr double Least = 30;
    const auto row = part<xaml::Controls::Grid>(content_, L"OptionsRow");
    if (const double width = content_.ActualWidth(); std::exchange(optionsFitIn_, width) != width) {
        row.MinHeight(Least);
    }
    row.Measure({Unlimited, Unlimited});
    row.MinHeight(std::max<double>(row.MinHeight(), row.DesiredSize().Height));
    row.InvalidateMeasure();
}

// What matters least goes until the rest has room, whatever the size of the text.
void EditorWindow::leaveOut(const wchar_t* row, std::span<const wchar_t* const> leastFirst) {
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

std::optional<std::wstring> EditorWindow::choosePlace(const std::wstring& place) {
    stopPlaying();
    try {
        return doors_.choosePlace(window_.window(), place);
    } catch (const std::exception&) {
        MessageBeep(MB_ICONWARNING);  // Windows couldn't open it. The changes are still here
        return std::nullopt;
    }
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

void EditorWindow::tellCopied() { showDone(text(Text::Copied)); }

}  // namespace snip::recorder::editor

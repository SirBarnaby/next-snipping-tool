#include "draw/ProFace.h"

#include "controls/ArrowKeys.h"
#include "draw/DrawWindow.h"
#include "draw/ProMarkup.h"
#include "draw/StoredTools.h"
#include "editing/window/Dense.h"
#include "text/Text.h"
#include "theme/Look.h"
#include "win/Registry.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <optional>
#include <utility>

namespace snip::draw {
namespace {

namespace xaml = controls::xaml;
using controls::isDown;
using editing::Zoom;
using editing::part;
using editing::setName;
using winrt::Windows::System::VirtualKey;
using xaml::Controls::TextBlock;
using xaml::Controls::Primitives::ToggleButton;

constexpr double KeyMoves = 48;  // the picture, with an arrow key
constexpr int FirstTextSize = 24;  // at 100% scaling. A snip of a screen with another has larger words on it

// The parts of the window that F6 goes through.
constexpr const wchar_t* Regions[] = {L"CommandRow", L"OptionsRow", L"PicturePlace", L"StatusRow"};

// The step that comes nearest.
std::size_t nearestStep(std::uint32_t percent) {
    const auto away = [percent](std::uint32_t step) { return std::abs(std::log(static_cast<double>(step) / std::max(percent, 1U))); };
    return static_cast<std::size_t>(std::ranges::min_element(Zoom::Steps, {}, away) - Zoom::Steps.begin());
}

}  // namespace

ProFace::ProFace(DrawWindow& window)
    : window_(window),
      content_(xaml::Markup::XamlReader::Load(proMarkup()).as<xaml::Controls::Grid>()),
      rows_(content_),
      picture_(content_, window.model(), window.painter(), pictureDoors(),
               {.couldNotDraw = [this] { window_.sayCouldNotDraw(); },
                .begun =
                    [this] {
                        openOptions(false);
                        picture_.focus();
                    }}),
      boxes_(content_, window.window(), window.model(), {.settings = settingParts(), .groups = {}, .otherRows = {}},
             {.change = [this](const auto& how) { window_.change(how); }, .leave = [this] { picture_.focus(); }}),
      options_(content_, window.window(), window.model(), picture_,
               {.change = [this](const auto& how) { window_.change(how); }, .settle = [this] { settle(); }, .leave = [this] { picture_.focus(); }}),
      buttons_(content_, window.window(), commandParts(), keyWords, [this](Command command) { run(command); }) {
    marks::MarkHand& hand = window.model().hand();
    for (const marks::Tool tool : {marks::Tool::Words, marks::Tool::Step}) {
        marks::Style style = hand.style(tool);
        style.width = std::min(look::scaled(FirstTextSize, GetDpiForWindow(window.window().window())), editing::MarkLooks::limits(Setting::TextSize).most);
        hand.setStyle(tool, style);
    }
    bindKeys();
    bindRows();
    bindZoom();
}

SheetView::Doors ProFace::pictureDoors() {
    return {.change = [this](const auto& how) { window_.change(how); },
            .later = [this](std::function<void()> what) { window_.inbox().add(std::move(what)); },
            .looked =
                [this] {
                    rows_.showPointed(picture_.pointed());
                    showZoom();
                },
            .picked = [this](std::uint32_t color) { window_.change([&] { window_.model().pickColor(color); }); },
            .menu = [this](winrt::Windows::Foundation::Point at) { openMenu(content_.TransformToVisual(nullptr).Inverse().TransformPoint(at)); },
            .typed = [this] { showButtons(); }};
}

void ProFace::comes() {
    loadTools(window_.model(), [this](const wchar_t* name) { return readUserNumber(window_.setup().registry.c_str(), name); });
}

void ProFace::goes() {
    saveTools(window_.model(), [this](const wchar_t* name, std::uint32_t value) {
        RegSetKeyValueW(HKEY_CURRENT_USER, window_.setup().registry.c_str(), name, REG_DWORD, &value, sizeof value);
    });
}

// Here a pixel is a square when it shows larger than it is, so only whole multiples will do.
void ProFace::zoomTo(const Zoom& zoom) {
    picture_.show({.percent = zoom.percent > 100 ? (zoom.percent + 50) / 100 * 100 : zoom.percent, .middle = zoom.middle});
}

// ---- What the person does ----

void ProFace::bindKeys() {
    content_.KeyDown([this](const auto&, const auto& key) { hearKey(key); });
    content_.KeyUp([this](const auto&, const xaml::Input::KeyRoutedEventArgs& key) {
        if (key.Key() == VirtualKey::Shift) {
            picture_.fitPaper();
        }
    });
}

void ProFace::bindRows() {
    const auto& window = window_.window();
    const auto close = part<xaml::Controls::Button>(content_, L"CloseProblem");
    setName(window, close, std::wstring(text(Text::Close)));
    close.Click([this](const auto&, const auto&) { window_.closeProblem(); });
    const auto more = part<xaml::Controls::Button>(content_, L"More");
    setName(window, more, std::wstring(text(Text::MoreCommands)));
    more.Click([this](const auto&, const auto&) { openMore(); });
    const auto options = part<ToggleButton>(content_, L"MoreOptions");
    setName(window, options, std::wstring(text(Text::MoreOptions)));
    options.Click([this](const auto&, const auto&) { openOptions(!isOpen_); });
    // The picture has used it by then.
    part<xaml::UIElement>(content_, L"PicturePlace")
        .AddHandler(xaml::UIElement::PointerPressedEvent(),
                    winrt::box_value(xaml::Input::PointerEventHandler([this](const auto&, const auto&) { openOptions(false); })), true);
    content_.SizeChanged([this](const auto&, const auto&) { fitRows(); });
}

void ProFace::bindZoom() {
    const auto& window = window_.window();
    const auto slider = part<xaml::Controls::Slider>(content_, L"ZoomSlider");
    setName(window, slider, std::wstring(text(Text::ZoomSlider)));
    slider.Minimum(0);
    slider.Maximum(static_cast<double>(Zoom::Steps.size() - 1));
    slider.LargeChange(1);
    slider.ValueChanged([this](const auto&, const auto& change) {
        if (!isShowingZoom_) {
            picture_.zoomTo(Zoom::Steps[static_cast<std::size_t>(std::lround(change.NewValue()))]);
        }
    });
    editing::makeDense(slider);
    for (const auto& [name, words, isLarger] : {std::tuple(L"ZoomSmaller", Text::ZoomOut, false), std::tuple(L"ZoomLarger", Text::ZoomIn, true)}) {
        const auto button = part<xaml::Controls::Button>(content_, name);
        setName(window, button, std::wstring(text(words)), text(Text::CtrlKey, {isLarger ? L"+" : L"-"}));
        button.Click([this, up = isLarger](const auto&, const auto&) { picture_.zoomBy(up); });
    }
}

void ProFace::run(Command command) {
    const Tool before = window_.model().tool();
    window_.run(command);
    if (window_.model().tool() != before) {
        picture_.focus();  // the button is gone, and the keys are for the picture now
    }
}

void ProFace::settle() {
    boxes_.settle();
    options_.settle();
    picture_.endWriting();
}

// ---- Menus ----

void ProFace::openMenu(winrt::Windows::Foundation::Point at) {
    using enum Command;
    menu_ = editing::newMenu(window_.window().isUnseen());
    if (window_.model().hand().chosen().empty()) {
        add(Copy);
        add(SaveAs);
        addLine();
        add(Rotate);
    } else {
        add(Duplicate);
        add(Delete);
        addLine();
        add(ToFront);
        add(ToBack);
        addLine();
        if (window_.isOn(UseLook)) {
            add(UseLook);
        }
    }
    add(ChooseAll);
    menu_.ShowAt(content_, at);
}

void ProFace::openMore() {
    menu_ = editing::newMenu(window_.window().isUnseen());
    menu_.Placement(xaml::Controls::Primitives::FlyoutPlacementMode::BottomEdgeAlignedRight);
    for (const Command command : {Command::New, Command::OpenFile, Command::OpenWith, Command::Print, Command::Share, Command::Settings}) {
        add(command);
    }
    addLine();
    add(Command::EasyMode);
    menu_.ShowAt(part<xaml::FrameworkElement>(content_, L"More"));
}

void ProFace::add(Command command) {
    editing::CommandLook look = window_.model().look(command);
    look.isOn = window_.isOn(command);
    editing::addCommand(menu_.Items(), look, keyWords(command), iconOf(command), [this, command] { run(command); });
}

void ProFace::addLine() const { menu_.Items().Append(xaml::Controls::MenuFlyoutSeparator()); }

// ---- Keys ----

void ProFace::hearKey(const xaml::Input::KeyRoutedEventArgs& key) {
    if (key.Key() == VirtualKey::Shift) {
        picture_.fitPaper();
    }
    if (!key.Handled() && !isDown(VirtualKey::Menu) && press(key.Key(), isDown(VirtualKey::Control), isDown(VirtualKey::Shift))) {
        key.Handled(true);
    }
}

bool ProFace::press(VirtualKey key, bool ctrl, bool shift) {
    const xaml::DependencyObject at = rows_.focused();
    if (key == VirtualKey::F6) {
        rows_.moveOn(Regions, shift);
        return true;
    }
    if (at.try_as<xaml::Controls::TextBox>() && !(ctrl && key == VirtualKey::S)) {
        return false;  // it is for the words in the box
    }
    if (ctrl) {
        if (picture_.pressToZoom(key)) {
            return true;
        }
    } else {
        if (key == VirtualKey::Escape && isOpen_) {
            openOptions(false);
            return true;
        }
        if (picture_.pressForMarks(key, shift)) {
            return true;
        }
        if (key == VirtualKey::Tab) {
            return false;
        }
        if (key == VirtualKey::Enter || key == VirtualKey::Escape) {
            return endWhatIsBegun(key == VirtualKey::Enter);
        }
        if (controls::isArrow(key)) {
            return !at.try_as<xaml::Controls::Primitives::ButtonBase>() && pressArrow(key, shift);  // else to the next button
        }
    }
    const KeyPress press{.key = static_cast<int>(key), .ctrl = ctrl, .shift = shift};
    if (const std::optional<Tool> tool = toolOf(press)) {
        options_.choose(*tool);
        return true;
    }
    const std::optional<Command> command = commandOf(press);
    if (command) {
        run(*command);
    }
    return command.has_value();
}

// With Enter or Esc. False if there is nothing of the kind.
bool ProFace::endWhatIsBegun(bool counts) {
    const DrawModel& model = window_.model();
    if (model.hasCropToApply()) {
        run(counts ? Command::ApplyCrop : Command::CancelCrop);
        return true;
    }
    if (model.tool() == Tool::Select || (counts && model.tool() != Tool::Crop)) {
        return false;
    }
    options_.choose(Tool::Select);
    return true;
}

// The frame for cropping, and with Shift its lower right corner, as when an area is chosen. Or the picture.
bool ProFace::pressArrow(VirtualKey key, bool shift) {
    DrawModel& model = window_.model();
    const auto [right, down] = controls::directionOf(key);
    if (model.tool() == Tool::Crop) {
        window_.change([&] { model.dragCrop(model.cropFrame(), shift ? CropGrip::BottomRight : CropGrip::Whole, right, down); });
        return true;
    }
    return model.tool() == Tool::Hand && picture_.move(-right * KeyMoves, -down * KeyMoves);
}

// ---- What the window shows ----

void ProFace::refresh() {
    showButtons();
    boxes_.refresh();
    options_.refresh();
    picture_.refresh();
    showZoom();
    showStatus();
    sayWhereItIs();
}

void ProFace::showButtons() {
    buttons_.show([this](Command command) {
        editing::CommandLook look = window_.model().look(command);
        look.isOn = window_.isOn(command);
        return look;
    });
    rows_.setWords(L"SavedState", std::wstring(text(window_.isOn(Command::Save) ? Text::SnipNotSaved : Text::SnipIsSaved)));
}

void ProFace::showProblem(const std::wstring& words) { rows_.showProblem(words, picture_); }

void ProFace::showStatus() {
    const DrawModel& model = window_.model();
    const Extent size = finishedSize(model.sheet());
    const std::size_t count = model.sheet().marks.size();
    const std::size_t chosen = model.hand().chosen().size();
    const std::wstring pixels = text(Text::AreaSize, {std::to_wstring(size.width), std::to_wstring(size.height)});
    const std::wstring marks = count == 0 ? std::wstring{} : count == 1 ? std::wstring(text(Text::MarksOne)) : text(Text::MarksOther, {std::to_wstring(count)});
    const std::wstring many = chosen == 0 ? std::wstring{} : text(Text::ChosenMarks, {std::to_wstring(chosen)});
    rows_.setWords(L"SizeOfSnip", pixels);
    rows_.setWords(L"CountOfMarks", marks);
    rows_.setWords(L"ChosenCount", many);
    std::wstring all = pixels;
    for (const std::wstring& each : {marks, many, std::wstring(part<TextBlock>(content_, L"SavedState").Text())}) {
        all += each.empty() ? each : L", " + each;
    }
    editing::AutomationProperties::SetName(part<xaml::UIElement>(content_, L"Finished"), all);

    // Every tool has other options.
    auto letters = static_cast<std::size_t>(model.shownTool().value_or(model.tool()));
    for (const wchar_t* const name : {L"SizeOfSnip", L"CountOfMarks", L"ChosenCount", L"SavedState", L"ToolWords", L"ToolHelp"}) {
        letters = letters * 31 + part<TextBlock>(content_, name).Text().size();
    }
    letters = letters * 31 + options_.groups();
    if (std::exchange(lettersInRows_, letters) != letters) {
        isOpen_ = false;
        fitRows();
    }
}

void ProFace::showZoom() {
    options_.showZoom();
    isShowingZoom_ = true;
    part<xaml::Controls::Slider>(content_, L"ZoomSlider").Value(static_cast<double>(nearestStep(picture_.percent())));
    isShowingZoom_ = false;
}

// For whoever goes from mark to mark, or moves the frame for cropping.
void ProFace::sayWhereItIs() {
    std::wstring now = picture_.name();
    if (!picture_.isDragging() && now != said_) {
        picture_.say(now);
        said_ = std::move(now);
    }
}

void ProFace::fitLook(const WindowsLook& look) {
    picture_.fit(look.accent);
    boxes_.fit(look.textPercent);
    options_.fit(look.textPercent);
    rows_.forgetHeight();
    fitRows();
}

void ProFace::openOptions(bool isOpen) {
    if (isOpen != isOpen_) {
        isOpen_ = isOpen;
        fitRows();
    }
    part<ToggleButton>(content_, L"MoreOptions").IsChecked(isOpen_);  // a click on it changes that by itself
}

void ProFace::fitRows() {
    if (content_.ActualWidth() <= 0) {
        return;
    }
    static constexpr const wchar_t* Commands[] = {L"PinWords", L"CopyWords", L"SaveAsWords", L"SaveWords"};
    static constexpr const wchar_t* Status[] = {L"ZoomSlider", L"PointPlace", L"PointColor", L"SavedState", L"ChosenCount", L"CountOfMarks"};
    rows_.leaveOut(L"CommandRow", Commands);
    isOpen_ = rows_.foldOptions(options_, isOpen_) && isOpen_;
    part<ToggleButton>(content_, L"MoreOptions").IsChecked(isOpen_);
    // Beside the first of the rows.
    part<xaml::FrameworkElement>(content_, L"BesideOptions").VerticalAlignment(isOpen_ ? xaml::VerticalAlignment::Top : xaml::VerticalAlignment::Center);
    rows_.leaveOut(L"StatusRow", Status);
}

}  // namespace snip::draw

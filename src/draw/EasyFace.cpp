#include "draw/EasyFace.h"

#include "controls/Parts.h"
#include "draw/DrawWindow.h"
#include "draw/EasyMarkup.h"
#include "draw/Menus.h"
#include "marks/InkStrokes.h"
#include "text/Text.h"
#include "win/Registry.h"

#include <winrt/Windows.UI.Input.h>
#include <winrt/Windows.UI.Xaml.Data.h>
#include <winrt/Windows.UI.Xaml.Interop.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace snip::draw {
namespace {

namespace xaml = controls::xaml;
using controls::isDown;
using controls::part;
using controls::visibleIf;
using editing::Zoom;
using recorder::asRect;
using winrt::Windows::System::VirtualKey;
using winrt::Windows::UI::Core::CoreInputDeviceTypes;
using xaml::Automation::AutomationProperties;
using xaml::Controls::AppBarButton;
using xaml::Controls::InkToolbarTool;

constexpr double EraserReach = 4;
constexpr double Free = 24;            // on each side of the snip
constexpr double LargestZoom = 4;      // of its real size
constexpr double SmallestFactor = 0.1;  // that Windows can do
constexpr double Nearly = 1.001;

constexpr std::uint32_t Ground = 0xC8C8C8;  // also in dark
constexpr std::uint32_t GroundInHighContrast = 0x383838;
constexpr std::uint32_t GroundWhileCropping = 0x505050;

constexpr wchar_t FingerName[] = L"Finger";  // whether one draws, as it is stored

// With the letter that it has after Alt.
struct Button {
    std::wstring_view name;
    Command command{};
    const wchar_t* letter = L"";
    bool isInMenu = false;  // where it has its words, and its keys at the right
};
constexpr Button Buttons[] = {
    {L"Undo", Command::Undo, L"U"},
    {L"Redo", Command::Redo, L"D"},
    {L"Save", Command::Save, L"S"},
    {L"Copy", Command::Copy, L"C"},
    {L"Share", Command::Share, L"A"},
    {L"Apply", Command::ApplyCrop},
    {L"Cancel", Command::CancelCrop},
    {L"OpenFile", Command::OpenFile, L"F", true},
    {L"SaveAs", Command::SaveAs, L"A", true},
    {L"OpenWith", Command::OpenWith, L"O", true},
    {L"Print", Command::Print, L"P", true},
    {L"Settings", Command::Settings, L"S", true},
    {L"ProMode", Command::ProMode, L"M", true},
};

struct Tooled {
    InkToolbarTool tool{};
    char letter = 0;  // with Ctrl
    const wchar_t* afterAlt = L"";
};
constexpr Tooled InkTools[] = {
    {InkToolbarTool::BallpointPen, 'B', L"B"},
    {InkToolbarTool::Pencil, 'I', L"I"},
    {InkToolbarTool::Highlighter, 'H', L"H"},
    {InkToolbarTool::Eraser, 'E', L"E"},
};

constexpr int Seconds[] = {0, 3, 10};  // until another snip is taken

// For somebody who has only a finger to draw with.
bool drawsWithFinger() noexcept {
    const int has = GetSystemMetrics(SM_DIGITIZER);
    return (has & (NID_INTEGRATED_TOUCH | NID_EXTERNAL_TOUCH)) != 0 && (has & (NID_INTEGRATED_PEN | NID_EXTERNAL_PEN)) == 0;
}

// What stands over the slider while it is moved.
struct Percent : winrt::implements<Percent, xaml::Data::IValueConverter> {
    using Any = winrt::Windows::Foundation::IInspectable;
    using Type = xaml::Interop::TypeName;
    [[nodiscard]] Any Convert(const Any& value, const Type& /*as*/, const Any& /*with*/, const winrt::hstring& /*language*/) const {
        return winrt::box_value(text(Text::PercentValue, {std::to_wstring(std::lround(winrt::unbox_value<double>(value)))}));
    }
    [[nodiscard]] Any ConvertBack(const Any& value, const Type& /*as*/, const Any& /*with*/, const winrt::hstring& /*language*/) const { return value; }
};

winrt::Windows::Foundation::Rect inSheet(const Rect& each) {
    return {static_cast<float>(each.left), static_cast<float>(each.top), static_cast<float>(each.width()), static_cast<float>(each.height())};
}

// Also those in the menu.
std::vector<AppBarButton> buttonsIn(const xaml::Controls::Grid& content) {
    std::vector<AppBarButton> found;
    for (const wchar_t* const name : {L"Steps", L"Results"}) {
        const auto bar = part<xaml::Controls::CommandBar>(content, name);
        for (const auto& all : {bar.PrimaryCommands(), bar.SecondaryCommands()}) {
            for (const auto& each : all) {
                found.push_back(each.as<AppBarButton>());
            }
        }
    }
    return found;
}

double widthOf(const xaml::UIElement& group) {
    constexpr float Unlimited = std::numeric_limits<float>::infinity();
    group.Measure({Unlimited, Unlimited});
    const double width = group.DesiredSize().Width;
    group.InvalidateMeasure();
    return width;
}

}  // namespace

EasyFace::EasyFace(DrawWindow& window)
    : window_(window),
      content_(xaml::Markup::XamlReader::Load(easyMarkup()).as<xaml::Controls::Grid>()),
      buttons_(buttonsIn(content_)),
      ink_(part<xaml::Controls::InkCanvas>(content_, L"Ink")),
      tools_(part<xaml::Controls::InkToolbar>(content_, L"Tools")),
      touch_(part<xaml::Controls::Primitives::ToggleButton>(content_, L"TouchWriting")),
      room_(part<xaml::Controls::ScrollViewer>(content_, L"Room")),
      corners_(part<xaml::Controls::Canvas>(content_, L"CropFrame"),
               {.frame = [this] { return window_.model().cropFrame(); },
                .drag =
                    [this](const editing::Area& from, CropGrip grip, int right, int down) {
                        window_.model().dragCrop(from, grip, right, down);
                        showCropFrame();
                    }}),
      pens_(tools_, window.window(), window.setup().registry),
      copied_(button(L"Copy").Icon().as<xaml::Controls::FontIcon>(), part<xaml::UIElement>(content_, L"Copied")),
      paper_(ink_, {.drawn = [this](const Strokes& strokes) { takeStrokes(strokes); },
                    .rubbed =
                        [this](InkPaper::Point at, bool isPress) {
                            const Point on = controls::toPoint(at);
                            rub({on.x + paperCorner_.x, on.y + paperCorner_.y}, isPress);
                        },
                    .menu = [this](InkPaper::Point at) { openMenu(ink_.TransformToVisual(content_).TransformPoint(at)); }}) {
    AutomationProperties::SetName(part<xaml::Controls::Image>(content_, L"Picture"), winrt::hstring(text(Text::SnipName)));
    tools_.TargetInkCanvas(ink_);
    bindButtons();
    bindNew();
    bindTools();
    bindZoom();
    bindRoom();
    tools_.Loaded([this](const auto&, const auto&) { hearLoaded(); });
}

EasyFace::~EasyFace() { *isThere_ = false; }

AppBarButton EasyFace::button(std::wstring_view name) const {
    return *std::ranges::find(buttons_, name, [](const AppBarButton& each) { return each.Name(); });
}

// Each time that it comes. The tools have no pens before the first one, nor does anything here take the keys.
void EasyFace::hearLoaded() {
    const bool isFirst = !pens_.areThere();
    pens_.load();
    useTool();
    fitRows();
    room_.Focus(xaml::FocusState::Pointer);  // without a frame around it before anybody has used a key
    if (isFirst) {
        for (const Tooled& each : InkTools) {
            if (const auto tool = tools_.GetToolButton(each.tool)) {
                tool.AccessKey(each.afterAlt);
            }
        }
        if (const auto control = rulers()) {
            control.RegisterPropertyChangedCallback(xaml::Controls::InkToolbarStencilButton::SelectedStencilProperty(),
                                                    [this](const auto&, const auto&) { placeRulers(); });
        }
        // The window hears of another scaling before its controls do.
        content_.XamlRoot().Changed([this, isThere = isThere_](const auto&, const auto&) {
            if (*isThere) {
                fit();
            }
        });
    }
    fit();
}

bool EasyFace::isCropping() const { return window_.model().tool() == Tool::Crop; }

// Nothing is chosen here, and whatever draws is one of Windows' own tools.
void EasyFace::comes() {
    window_.model().hand().letGo();
    window_.model().choose(Tool::Select);
}

void EasyFace::goes() {
    pens_.save();
    keepUserNumber(window_.setup().registry.c_str(), FingerName, touch_.IsChecked().Value() ? 1 : 0);
}

void EasyFace::fitLook(const WindowsLook& /*look*/) {
    showGroups();
    fitRows();
    fit();
}

// ---- What the person does ----

void EasyFace::bindButtons() {
    const auto& window = window_.window();
    for (const Button& each : Buttons) {
        const AppBarButton control = button(each.name);
        const std::wstring words = each.command == Command::ApplyCrop ? std::wstring(text(Text::Apply)) : window_.model().look(each.command).name;
        const std::wstring keys = keyWords(each.command);
        control.Label(words);
        control.AccessKey(each.letter);
        AutomationProperties::SetName(control, words);
        AutomationProperties::SetAcceleratorKey(control, keys);
        if (each.isInMenu) {
            control.KeyboardAcceleratorTextOverride(keys);
        } else {
            window.setTip(control, keys.empty() ? words : text(Text::TooltipWithShortcut, {words, keys}));
        }
        control.Click([this, command = each.command](const auto&, const auto&) { runHere(command); });
    }
    const auto close = part<xaml::Controls::Button>(content_, L"CloseProblem");
    AutomationProperties::SetName(close, winrt::hstring(text(Text::Close)));
    close.Click([this](const auto&, const auto&) { window_.closeProblem(); });

    // Before the controls get them, since a scrolling area takes some for itself. Only a button keeps its Enter.
    content_.PreviewKeyDown([this](const auto&, const auto& key) { hearKey(key); });
    content_.SizeChanged([this](const auto&, const auto&) { fitRows(); });
}

void EasyFace::bindNew() {
    const auto control = part<xaml::Controls::SplitButton>(content_, L"New");
    const std::wstring keys = keyWords(Command::New);
    AutomationProperties::SetName(control, winrt::hstring(text(Text::New)));
    AutomationProperties::SetAcceleratorKey(control, keys);
    control.AccessKey(L"N");
    window_.window().setTip(control, text(Text::TooltipWithShortcut, {std::wstring(text(Text::NewSnip)), keys}));
    control.Click([this](const auto&, const auto&) { window_.run(Command::New); });
    const auto menu = control.Flyout().as<xaml::Controls::MenuFlyout>();
    menu.ShouldConstrainToRootBounds(window_.window().isUnseen());
    for (const int seconds : Seconds) {
        const xaml::Controls::MenuFlyoutItem item;
        item.Text(seconds == 0 ? std::wstring(text(Text::SnipNow)) : text(Text::SnipInSeconds, {std::to_wstring(seconds)}));
        item.Click([this, seconds](const auto&, const auto&) { window_.takeNew(seconds); });
        menu.Items().Append(item);
    }
}

void EasyFace::bindTools() {
    const auto& window = window_.window();
    touch_.IsChecked(readUserNumber(window_.setup().registry.c_str(), FingerName).value_or(drawsWithFinger() ? 1 : 0) != 0);
    touch_.AccessKey(L"T");
    AutomationProperties::SetName(touch_, winrt::hstring(text(Text::TouchWriting)));
    window.setTip(touch_, std::wstring(text(Text::TouchWriting)));
    touch_.Click([this](const auto&, const auto&) { useFinger(); });
    useFinger();

    const auto crop = part<xaml::Controls::Button>(content_, L"Crop");
    crop.AccessKey(L"R");
    AutomationProperties::SetName(crop, winrt::hstring(text(Text::Crop)));
    window.setTip(crop, std::wstring(text(Text::Crop)));
    crop.Click([this](const auto&, const auto&) { window_.change([this] { window_.model().choose(Tool::Crop); }); });

    tools_.EraseAllClicked([this](const auto&, const auto&) { window_.change([this] { window_.model().drawing().eraseAll(); }); });
    tools_.ActiveToolChanged([this](const auto&, const auto&) { useTool(); });
    tools_.IsStencilButtonCheckedChanged([this](const auto&, const auto&) { placeRulers(); });
}

void EasyFace::bindZoom() {
    const AppBarButton control = button(L"Zoom");
    const std::wstring words(text(Text::ZoomSlider));
    control.Label(words);
    control.AccessKey(L"Z");
    AutomationProperties::SetName(control, words);
    window_.window().setTip(control, words);
    const auto menu = control.Flyout().as<xaml::Controls::Flyout>();
    menu.ShouldConstrainToRootBounds(window_.window().isUnseen());
    menu.Opening([this](const auto&, const auto&) { showZoom(); });
    const auto inside = menu.Content().as<xaml::Controls::StackPanel>().Children();
    slider_ = inside.GetAt(0).as<xaml::Controls::Slider>();
    AutomationProperties::SetName(slider_, words);
    slider_.ThumbToolTipValueConverter(winrt::make<Percent>());
    slider_.ValueChanged([this](const auto&, const auto& change) {
        if (!isShowingZoom_) {
            zoomTo({.percent = static_cast<std::uint32_t>(std::lround(change.NewValue())), .middle = middleOfView()});
        }
    });
    const auto real = inside.GetAt(1).as<xaml::Controls::Button>();
    const std::wstring keys = text(Text::CtrlKey, {L"1"});
    real.Content(winrt::box_value(text(Text::ViewActualSize)));
    AutomationProperties::SetAcceleratorKey(real, keys);
    window_.window().setTip(real, text(Text::TooltipWithShortcut, {std::wstring(text(Text::ViewActualSize)), keys}));
    real.Click([this](const auto&, const auto&) { zoomTo({.percent = 100, .middle = middleOfView()}); });
}

void EasyFace::bindRoom() {
    room_.SizeChanged([this](const auto&, const auto&) { fit(); });
    room_.ViewChanged([this](const auto&, const auto&) {
        isFitted_ = isFitted_ || room_.ZoomFactor() <= best_ * Nearly;
        showCropFrame();  // it keeps its size on the screen
        showZoom();
    });
    room_.DirectManipulationStarted([this](const auto&, const auto&) { isFitted_ = false; });
    room_.PointerWheelChanged([this](const auto&, const auto&) { isFitted_ = isFitted_ && !isDown(VirtualKey::Control); });
    room_.ContextRequested([this](const auto&, const xaml::Input::ContextRequestedEventArgs& request) {
        InkPaper::Point at{};
        if (!request.TryGetPosition(content_, at)) {  // it was the key
            at = room_.TransformToVisual(content_).TransformPoint({static_cast<float>(room_.ActualWidth() / 2), static_cast<float>(room_.ActualHeight() / 2)});
        }
        request.Handled(true);
        openMenu(at);
    });
}

void EasyFace::hearKey(const xaml::Input::KeyRoutedEventArgs& key) {
    const auto focused = content_.XamlRoot() ? xaml::Input::FocusManager::GetFocusedElement(content_.XamlRoot()) : nullptr;
    const bool isForButton = key.Key() == VirtualKey::Enter && focused && focused.try_as<xaml::Controls::Primitives::ButtonBase>();
    // AltGr counts as Ctrl and Alt, and writes a letter on many keyboards.
    if (!isForButton && !isDown(VirtualKey::Menu)) {
        key.Handled(press(key.Key(), isDown(VirtualKey::Control), isDown(VirtualKey::Shift)));
    }
}

bool EasyFace::press(VirtualKey key, bool ctrl, bool shift) {
    if (ctrl && !shift && pressToZoom(key)) {
        return true;
    }
    const auto tool = std::ranges::find(InkTools, static_cast<int>(key), &Tooled::letter);
    if (ctrl && !shift && !isCropping() && tool != std::end(InkTools)) {
        tools_.ActiveTool(tools_.GetToolButton(tool->tool));
        return true;
    }
    // Only those that have a button here.
    const std::optional<Command> command = commandOf({.key = static_cast<int>(key), .ctrl = ctrl, .shift = shift});
    const bool isHere = command && (command == Command::New || std::ranges::find(Buttons, command, &Button::command) != std::end(Buttons));
    if (!isHere || (!ctrl && !isCropping())) {
        return false;
    }
    runHere(*command);
    return true;
}

bool EasyFace::pressToZoom(VirtualKey key) {
    const auto now = static_cast<std::uint32_t>(std::lround(percent()));
    Zoom next{.percent = Zoom::Fit, .middle = middleOfView()};
    switch (static_cast<int>(key)) {
        case '0':
        case VK_NUMPAD0: break;
        case '1':
        case VK_NUMPAD1: next.percent = 100; break;
        case VK_OEM_PLUS:
        case VK_ADD: next.percent = *std::ranges::find_if(Zoom::Steps, [now](std::uint32_t step) { return step > now || step >= 100 * LargestZoom; }); break;
        case VK_OEM_MINUS:
        case VK_SUBTRACT: next.percent = *std::prev(std::ranges::lower_bound(Zoom::Steps, std::max(now, Zoom::Steps.front() + 1))); break;
        default: return false;
    }
    zoomTo(next);
    return true;
}

// Apply says that this is it, also if nobody has moved the frame.
void EasyFace::runHere(Command command) { window_.run(command == Command::ApplyCrop && !window_.isOn(command) ? Command::CancelCrop : command); }

void EasyFace::useTool() {
    const auto active = tools_.ActiveTool();
    const bool isEraser = active && active.try_as<xaml::Controls::InkToolbarEraserButton>();
    paper_.use(isCropping() ? InkPaper::Use::Nothing : isEraser ? InkPaper::Use::Erasing : InkPaper::Use::Drawing);
}

// Or it moves the picture.
void EasyFace::useFinger() {
    const CoreInputDeviceTypes others = CoreInputDeviceTypes::Mouse | CoreInputDeviceTypes::Pen;
    ink_.InkPresenter().InputDeviceTypes(touch_.IsChecked().Value() ? others | CoreInputDeviceTypes::Touch : others);
}

void EasyFace::takeStrokes(const Strokes& strokes) {
    marks::Marks lines;
    for (const auto& stroke : strokes) {
        lines.push_back(marks::moved(marks::markOf(stroke), paperCorner_.x, paperCorner_.y));
    }
    window_.change([&] { window_.model().addLines(std::move(lines)); });
}

void EasyFace::rub(Point at, bool isPress) {
    const double reach = EraserReach / static_cast<double>(room_.ZoomFactor());
    // There is no tool for a blur here, so nobody could bring one back.
    window_.change([&] { window_.model().rub(at.x, at.y, reach, isPress, DrawModel::Rubs::AllButBlurs); });
}

// Of the right button, a finger that rests there, or the key for menus.
void EasyFace::openMenu(InkPaper::Point at) {
    if (!isCropping()) {
        menu_ = snipMenu(window_, {}, [this](Command command) { window_.run(command); });
        menu_.ShowAt(content_, at);
    }
}

void EasyFace::dragCrop(CropGrip grip, int right, int down) {
    window_.model().dragCrop(window_.model().cropFrame(), grip, right, down);
    showCropFrame();
}

// ---- What the window shows ----

void EasyFace::refresh() {
    showPicture();
    showSheet();
    showGroups();
    showButtons();
}

void EasyFace::showPicture() {
    const marks::Marks marks = window_.model().painted();
    const int turns = window_.model().sheet().turns;
    if (bitmap_ && marks == onScreen_ && turns == turns_) {
        return;
    }
    try {
        controls::copyInto(bitmap_, window_.painter().shown(turns, marks));
    } catch (const std::exception&) {  // Windows paints the marks, and that can fail
        window_.sayCouldNotDraw();
        return;
    }
    const auto picture = part<xaml::Controls::Image>(content_, L"Picture");
    if (picture.Source() != bitmap_) {
        picture.Source(bitmap_);
    }
    onScreen_ = marks;
    turns_ = turns;
}

void EasyFace::showSheet() {
    // While the frame is chosen the whole snip shows, so that it can also get larger again.
    const DrawModel& model = window_.model();
    const editing::Area seen = model.shownFraming().crop;
    const Rect place = asRect(seen);
    const Extent whole = model.drawing().picture();
    const auto picture = part<xaml::Controls::Image>(content_, L"Picture");
    controls::place(picture, 0, 0, whole.width, whole.height);
    xaml::Media::RectangleGeometry inside;
    inside.Rect(inSheet(place));
    picture.Clip(inside);
    controls::place(part<xaml::FrameworkElement>(content_, L"CropFrame"), 0, 0, whole.width, whole.height);

    const auto shown = part<xaml::Controls::Grid>(content_, L"Shown");
    shown.Width(place.width());
    shown.Height(place.height());
    const Border& border = model.sheet().border;
    border_ = isCropping() ? 0 : static_cast<double>(border.width) * place.width() / model.shownFraming().width();
    const auto edge = part<xaml::Controls::Border>(content_, L"Edge");
    edge.BorderThickness({border_, border_, border_, border_});
    edge.BorderBrush(xaml::Media::SolidColorBrush(controls::toColor(border.color)));
    // As large as what shows of it, or Windows would cut off what reaches further.
    const auto sheet = part<xaml::Controls::Canvas>(content_, L"Sheet");
    sheet.Width(place.width());
    sheet.Height(place.height());
    xaml::Media::TranslateTransform shift;
    shift.X(-place.left);
    shift.Y(-place.top);
    sheet.RenderTransform(shift);

    useTool();
    if (std::exchange(seen_, seen) != seen) {
        isFitted_ = true;
        fit();
    }
    showCropFrame();
}

// While it is cropped there is only what belongs to that.
void EasyFace::showGroups() {
    const bool crops = isCropping();
    for (const wchar_t* const name : {L"LeftGroup", L"MiddleGroup"}) {
        part<xaml::UIElement>(content_, name).Visibility(visibleIf(!crops));
    }
    for (const wchar_t* const name : {L"Save", L"Copy", L"Share"}) {
        button(name).Visibility(visibleIf(!crops));
    }
    for (const wchar_t* const name : {L"Apply", L"Cancel"}) {
        button(name).Visibility(visibleIf(crops));
    }
    using xaml::Controls::CommandBarOverflowButtonVisibility;
    part<xaml::Controls::CommandBar>(content_, L"Results")
        .OverflowButtonVisibility(crops ? CommandBarOverflowButtonVisibility::Collapsed : CommandBarOverflowButtonVisibility::Visible);
    const std::uint32_t ground = crops ? GroundWhileCropping : window_.window().look().highContrast ? GroundInHighContrast : Ground;
    part<xaml::Controls::Grid>(content_, L"Ground").Background(xaml::Media::SolidColorBrush(controls::toColor(ground)));
    if (std::exchange(wasCropping_, crops) != crops) {
        room_.Focus(xaml::FocusState::Pointer);  // the button that had it is gone. No frame after Esc either
        fitRows();  // the window or the text may have another size by now
    }
}

void EasyFace::showButtons() {
    for (const Button& each : Buttons) {
        // Apply is also for whoever is content with the frame as it is.
        button(each.name).IsEnabled(each.command == Command::ApplyCrop || window_.isOn(each.command));
    }
    part<xaml::Controls::SplitButton>(content_, L"New").IsEnabled(window_.isOn(Command::New));
}

void EasyFace::showProblem(const std::wstring& words) {
    part<xaml::UIElement>(content_, L"Problem").Visibility(visibleIf(!words.empty()));
    part<xaml::Controls::TextBlock>(content_, L"ProblemWords").Text(words);
}

void EasyFace::showCopied() {
    copied_.show(window_.window().look().animations);
    controls::announce(button(L"Copy"), text(Text::Copied));
}

// Without room for all three groups beside each other, the first and the last go to the lower edge.
void EasyFace::fitRows() {
    if (content_.ActualWidth() <= 0 || isCropping()) {
        return;  // it is as wide as it was, or nobody knows how much of it there would be
    }
    const auto left = part<xaml::FrameworkElement>(content_, L"LeftGroup");
    const auto middle = part<xaml::FrameworkElement>(content_, L"MiddleGroup");
    const auto right = part<xaml::FrameworkElement>(content_, L"Results");
    const bool isNarrow = widthOf(left) + widthOf(middle) + widthOf(right) > content_.ActualWidth();
    using xaml::Controls::Grid;
    Grid::SetRow(left, isNarrow ? 4 : 1);
    Grid::SetRow(right, isNarrow ? 4 : 1);
    Grid::SetColumn(middle, isNarrow ? 0 : 1);
    Grid::SetColumnSpan(middle, isNarrow ? 3 : 1);
}

void EasyFace::showCropFrame() {
    const double unit = 1 / static_cast<double>(room_.ZoomFactor());
    if (!isCropping()) {
        corners_.hide();
        AutomationProperties::SetName(room_, L"");
        return;
    }
    corners_.show(seen_, unit);
    const editing::Area frame = window_.model().cropFrame();
    AutomationProperties::SetName(room_, winrt::hstring(text(Text::CropArea, {std::to_wstring(frame.width()), std::to_wstring(frame.height())})));
}

xaml::Controls::InkToolbarStencilButton EasyFace::rulers() const {
    return tools_.GetMenuButton(xaml::Controls::InkToolbarMenuKind::Stencil).try_as<xaml::Controls::InkToolbarStencilButton>();
}

// The ruler lies across the middle of what is in view and the protractor in the middle of it, and then the person moves
// them. Only one of them shows, but at this moment Windows doesn't say yet which one.
void EasyFace::placeRulers() {
    const auto control = rulers();
    if (!control) {
        return;
    }
    const editing::Spot middle = middleOfView();
    const auto place = [&](const auto& which, double right, double down) {
        which.Transform({1, 0, 0, 1, static_cast<float>(middle.x - paperCorner_.x - right), static_cast<float>(middle.y - paperCorner_.y - down)});
    };
    if (const auto ruler = control.Ruler()) {
        ruler.Length(std::max(ruler.Length(), ink_.Width()));
        place(ruler, ruler.Length() / 2, 0);
    }
    if (const auto protractor = control.Protractor()) {
        place(protractor, protractor.Radius(), protractor.Radius());
    }
}

// ---- How large it shows ----

// Of the finished snip, which can have another size than what shows of it.
double EasyFace::realFactor() const {
    const editing::Framing framing = window_.model().shownFraming();
    return static_cast<double>(framing.width()) / framing.crop.width() / room_.XamlRoot().RasterizationScale();
}

double EasyFace::percent() const { return room_.XamlRoot() ? 100 * room_.ZoomFactor() / realFactor() : 100; }

editing::Zoom EasyFace::zoom() const {
    if (isFitted_ || !room_.XamlRoot()) {
        return wanted_.value_or(Zoom{});
    }
    return {.percent = static_cast<std::uint32_t>(std::lround(percent())), .middle = middleOfView()};
}

void EasyFace::zoomTo(const Zoom& zoom) {
    wanted_ = zoom;
    fit();
}

editing::Spot EasyFace::middleOfView() const {
    const double factor = room_.ZoomFactor();
    const auto middle = [&](double offset, double room, std::uint32_t size) {
        const double all = size + 2 * border_;
        return (all * factor <= room ? all / 2 : (offset + room / 2) / factor) - border_;
    };
    return {.x = seen_.left + middle(room_.HorizontalOffset(), room_.ActualWidth(), seen_.width()),
            .y = seen_.top + middle(room_.VerticalOffset(), room_.ActualHeight(), seen_.height())};
}

void EasyFace::showAt(double factor, std::optional<editing::Spot> middle) {
    const auto offset = [&](double at, double room) { return std::max(0.0, (at + border_) * factor - room / 2); };
    const editing::Spot at = middle.value_or(middleOfView());
    room_.ChangeView(offset(at.x - seen_.left, room_.ActualWidth()), offset(at.y - seen_.top, room_.ActualHeight()), static_cast<float>(factor), true);
}

void EasyFace::fit() {
    if (!room_.XamlRoot() || room_.ActualWidth() <= 0 || seen_.empty()) {
        return;
    }
    isFitted_ = isFitted_ || room_.ZoomFactor() <= best_ * Nearly;
    const double real = realFactor();
    const double across = (room_.ActualWidth() - 2 * Free) / (seen_.width() + 2 * border_);
    const double along = (room_.ActualHeight() - 2 * Free) / (seen_.height() + 2 * border_);
    best_ = std::max(std::min({real, across, along}), SmallestFactor);
    const double largest = std::max(LargestZoom * real, best_);
    if (room_.MinZoomFactor() != static_cast<float>(best_) || room_.MaxZoomFactor() != static_cast<float>(largest)) {
        room_.MinZoomFactor(static_cast<float>(SmallestFactor));  // never above the largest
        room_.MaxZoomFactor(static_cast<float>(largest));
        room_.MinZoomFactor(static_cast<float>(best_));
    }
    if (const std::optional<Zoom> wanted = std::exchange(wanted_, std::nullopt)) {
        const double factor = std::clamp(wanted->percent / 100.0 * real, best_, largest);
        isFitted_ = factor <= best_ * Nearly;
        if (!isFitted_) {
            showAt(factor, wanted->middle);
        }
    }
    if (isFitted_) {
        showAt(best_, std::nullopt);
    }
    coverRoom();
    showZoom();
}

// Windows' ink covers all of the room, for its ruler and for lines that come in from beside the snip.
void EasyFace::coverRoom() {
    if (paper_.isDrawing()) {
        return;  // it would move under the pen
    }
    const Extent whole = window_.model().drawing().picture();
    const auto from = [this](std::uint32_t start, std::uint32_t end, double room) { return std::min(0.0, std::floor((start + end) / 2.0 - room / best_ / 2)); };
    const auto to = [this](std::uint32_t start, std::uint32_t end, double room, std::uint32_t size) {
        return std::max<double>(size, std::ceil((start + end) / 2.0 + room / best_ / 2));
    };
    const double left = from(seen_.left, seen_.right, room_.ActualWidth());
    const double top = from(seen_.top, seen_.bottom, room_.ActualHeight());
    paperCorner_ = {static_cast<int>(left), static_cast<int>(top)};
    controls::place(ink_, left, top, to(seen_.left, seen_.right, room_.ActualWidth(), whole.width) - left,
                    to(seen_.top, seen_.bottom, room_.ActualHeight(), whole.height) - top);
}

void EasyFace::showZoom() {
    if (!room_.XamlRoot()) {
        return;
    }
    const double least = std::floor(100 * best_ / realFactor());
    isShowingZoom_ = true;
    slider_.Maximum(100 * LargestZoom);
    slider_.Minimum(least);
    const double now = isFitted_ ? least : std::round(percent());
    if (std::abs(slider_.Value() - now) >= 1) {
        slider_.Value(now);
    }
    isShowingZoom_ = false;
}

}  // namespace snip::draw

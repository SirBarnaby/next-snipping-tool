#include "draw/EasyFace.h"

#include "controls/ArrowKeys.h"
#include "controls/Parts.h"
#include "draw/DrawWindow.h"
#include "draw/EasyMarkup.h"
#include "marks/InkStrokes.h"
#include "text/Text.h"
#include "theme/Look.h"
#include "win/Registry.h"

#include <winrt/Windows.UI.Input.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace snip::draw {
namespace {

namespace xaml = controls::xaml;
using controls::isDown;
using controls::part;
using controls::place;
using controls::toColor;
using controls::visibleIf;
using recorder::asRect;
using winrt::Windows::System::VirtualKey;
using winrt::Windows::UI::Core::CoreInputDeviceTypes;
using xaml::Automation::AutomationProperties;
using xaml::Controls::InkToolbarPenButton;
using xaml::Controls::InkToolbarTool;

constexpr double GripReach = 12;  // on the screen, whatever the zoom
constexpr double EraserReach = 4;
constexpr double Margin = 24;  // around the snip

struct Button {
    std::wstring_view name;
    std::optional<Command> command;  // nothing for the tool with which it is cropped
    Text words;
    std::wstring_view letter;       // with Ctrl
    std::optional<Text> key = {};  // or a key by itself
};
constexpr Button Buttons[] = {
    {L"Undo", Command::Undo, Text::Undo, L"Z"},
    {L"Redo", Command::Redo, Text::Redo, L"Y"},
    {L"Crop", std::nullopt, Text::Crop, L""},
    {L"Copy", Command::Copy, Text::Copy, L"C"},
    {L"Save", Command::Save, Text::Save, L"S"},
    {L"SaveAs", Command::SaveAs, Text::SaveAs, L"Shift+S"},
    {L"Done", Command::ApplyCrop, Text::Done, L"", Text::EnterKey},
    {L"Cancel", Command::CancelCrop, Text::Cancel, L"", Text::EscKey},
};

// A finger moves the sheet if there is a pen. Otherwise it has to draw.
bool hasPenToDrawWith() noexcept { return (GetSystemMetrics(SM_DIGITIZER) & (NID_INTEGRATED_PEN | NID_EXTERNAL_PEN)) != 0; }

winrt::Windows::Foundation::Rect inSheet(const Rect& each) {
    return {static_cast<float>(each.left), static_cast<float>(each.top), static_cast<float>(each.width()), static_cast<float>(each.height())};
}

}  // namespace

EasyFace::EasyFace(DrawWindow& window)
    : window_(window),
      content_(xaml::Markup::XamlReader::Load(EasyMarkup).as<xaml::Controls::Grid>()),
      ink_(part<xaml::Controls::InkCanvas>(content_, L"Ink")),
      tools_(part<xaml::Controls::InkToolbar>(content_, L"Tools")),
      room_(part<xaml::Controls::ScrollViewer>(content_, L"Room")),
      cropFrame_(part<xaml::Controls::Canvas>(content_, L"CropFrame")),
      paper_(ink_, {.drawn = [this](const Strokes& strokes) { takeStrokes(strokes); },
                    .rubbed = [this](InkPaper::Point at, bool isPress) { rub(controls::toPoint(at), isPress); }}) {
    const auto picture = part<xaml::Controls::Image>(content_, L"Picture");
    AutomationProperties::SetName(picture, winrt::hstring(text(Text::SnipName)));
    ink_.InkPresenter().InputDeviceTypes(hasPenToDrawWith() ? CoreInputDeviceTypes::Mouse | CoreInputDeviceTypes::Pen
                                                            : CoreInputDeviceTypes::Mouse | CoreInputDeviceTypes::Pen | CoreInputDeviceTypes::Touch);
    tools_.TargetInkCanvas(ink_);
    bind();
    bindRoom();
    bindCropFrame();
    tools_.Loaded([this](const auto&, const auto&) { hearLoaded(); });
}

EasyFace::~EasyFace() { *isThere_ = false; }

// Each time that it comes. The tools have no pens before the first one, nor does anything here take the keys.
void EasyFace::hearLoaded() {
    const bool isFirst = pens_.empty();
    loadPen();
    fitRow();
    room_.Focus(xaml::FocusState::Programmatic);
    if (isFirst) {
        // The window hears of another scaling before its controls do.
        content_.XamlRoot().Changed([this, isThere = isThere_](const auto&, const auto&) {
            if (*isThere && isFitted_) {
                fit();
            }
        });
    }
}

bool EasyFace::isCropping() const { return window_.model().tool() == Tool::Crop; }

// Nothing is chosen here, and whatever draws is one of Windows' own tools.
void EasyFace::comes() {
    window_.model().hand().letGo();
    window_.model().choose(Tool::Select);
}

void EasyFace::fitLook(const WindowsLook& look) {
    fitBars(look.textPercent);
    if (isFitted_) {
        fit();
    }
}

// ---- What the person does ----

void EasyFace::bind() {
    for (const Button& each : Buttons) {
        const auto button = part<xaml::Controls::AppBarButton>(content_, each.name);
        const std::wstring words(text(each.words));
        const std::wstring keys = each.key               ? std::wstring(text(*each.key))
                                  : each.letter.empty() ? std::wstring{}
                                                         : text(Text::CtrlKey, {each.letter});
        button.Label(words);
        AutomationProperties::SetName(button, words);
        AutomationProperties::SetAcceleratorKey(button, keys);
        window_.window().setTip(button, keys.empty() ? words : text(Text::TooltipWithShortcut, {words, keys}));
        button.Click([this, command = each.command](const auto&, const auto&) {
            command ? runHere(*command) : window_.change([this] { window_.model().choose(Tool::Crop); });
        });
    }
    const auto close = part<xaml::Controls::Button>(content_, L"CloseProblem");
    AutomationProperties::SetName(close, winrt::hstring(text(Text::Close)));
    close.Click([this](const auto&, const auto&) { window_.closeProblem(); });
    const auto more = part<xaml::Controls::AppBarButton>(content_, L"More");
    AutomationProperties::SetName(more, winrt::hstring(text(Text::MoreCommands)));
    window_.window().setTip(more, std::wstring(text(Text::MoreCommands)));
    more.Click([this](const auto&, const auto&) { openMore(); });

    tools_.EraseAllClicked([this](const auto&, const auto&) { window_.change([this] { window_.model().drawing().eraseAll(); }); });
    tools_.ActiveToolChanged([this](const auto&, const auto&) { useTool(); });

    // Before the controls get them, since a scrolling area takes the arrow keys for itself. Only a
    // button keeps its Enter.
    content_.PreviewKeyDown([this](const auto&, const auto& key) { hearKey(key); });
    content_.SizeChanged([this](const auto&, const auto&) { fitRow(); });
}

void EasyFace::openMore() {
    menu_ = xaml::Controls::MenuFlyout();
    menu_.ShouldConstrainToRootBounds(window_.window().isUnseen());
    menu_.Placement(xaml::Controls::Primitives::FlyoutPlacementMode::BottomEdgeAlignedRight);
    for (const Command command : {Command::Settings, Command::ProMode}) {
        if (command == Command::ProMode) {
            menu_.Items().Append(xaml::Controls::MenuFlyoutSeparator());
        }
        const xaml::Controls::MenuFlyoutItem item;
        item.Text(window_.model().look(command).name);
        item.IsEnabled(window_.isOn(command));
        item.Click([this, command](const auto&, const auto&) { window_.run(command); });
        menu_.Items().Append(item);
    }
    menu_.ShowAt(part<xaml::FrameworkElement>(content_, L"More"));
}

void EasyFace::bindRoom() {
    room_.SizeChanged([this](const auto&, const auto&) {
        if (isFitted_) {
            fit();
        }
    });
    room_.ViewChanged([this](const auto&, const auto&) { showCropFrame(); });  // it keeps its size on the screen
    room_.DirectManipulationStarted([this](const auto&, const auto&) { isFitted_ = false; });
    room_.PointerWheelChanged([this](const auto&, const auto&) { isFitted_ = isFitted_ && !isDown(VirtualKey::Control); });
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
    if (isCropping() && !ctrl && controls::isArrow(key)) {  // they move the frame, and with Shift its lower right corner
        const auto [right, down] = controls::directionOf(key);
        dragCrop(shift ? CropGrip::BottomRight : CropGrip::Whole, right, down);
        return true;
    }
    // Only those that have a button here.
    const std::optional<Command> command = commandOf({.key = static_cast<int>(key), .ctrl = ctrl, .shift = shift});
    const bool isHere = command && std::ranges::find(Buttons, command, &Button::command) != std::end(Buttons);
    if (!isHere || (!ctrl && !isCropping())) {
        return false;
    }
    runHere(*command);
    return true;
}

// Done says that this is it, also if nobody has moved the frame.
void EasyFace::runHere(Command command) { window_.run(command == Command::ApplyCrop && !window_.isOn(command) ? Command::CancelCrop : command); }

void EasyFace::useTool() {
    const auto active = tools_.ActiveTool();
    const bool isEraser = active && active.try_as<xaml::Controls::InkToolbarEraserButton>();
    paper_.use(isCropping() ? InkPaper::Use::Nothing : isEraser ? InkPaper::Use::Erasing : InkPaper::Use::Drawing);
}

void EasyFace::takeStrokes(const Strokes& strokes) {
    marks::Marks lines;
    for (const auto& stroke : strokes) {
        lines.push_back(marks::markOf(stroke));
    }
    window_.change([&] { window_.model().addLines(std::move(lines)); });
}

void EasyFace::rub(Point at, bool isPress) {
    const double reach = EraserReach / static_cast<double>(room_.ZoomFactor());
    // There is no tool for a blur here, so nobody could bring one back.
    window_.change([&] { window_.model().rub(at.x, at.y, reach, isPress, DrawModel::Rubs::AllButBlurs); });
}

// ---- What the window shows ----

void EasyFace::refresh() {
    showPicture();
    showSheet();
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
    for (const xaml::FrameworkElement& each : {part<xaml::FrameworkElement>(content_, L"Picture"), xaml::FrameworkElement(ink_), part<xaml::FrameworkElement>(content_, L"CropFrame")}) {
        controls::place(each, 0, 0, whole.width, whole.height);
    }
    const auto shown = part<xaml::Controls::Grid>(content_, L"Shown");
    shown.Width(place.width());
    shown.Height(place.height());
    const Border& border = model.sheet().border;
    const double around = isCropping() ? 0 : static_cast<double>(border.width) * place.width() / model.shownFraming().width();
    const auto edge = part<xaml::Controls::Border>(content_, L"Edge");
    edge.BorderThickness({around, around, around, around});
    edge.BorderBrush(xaml::Media::SolidColorBrush(toColor(border.color)));
    // Only what is on the paper ends there. The handles over it reach a little further.
    xaml::Media::RectangleGeometry inside;
    inside.Rect(inSheet(place));
    part<xaml::Controls::Canvas>(content_, L"Paper").Clip(inside);
    // As large as what shows of it, or Windows would cut off what reaches further.
    const auto sheet = part<xaml::Controls::Canvas>(content_, L"Sheet");
    sheet.Width(place.width());
    sheet.Height(place.height());
    xaml::Media::TranslateTransform shift;
    shift.X(-place.left);
    shift.Y(-place.top);
    sheet.RenderTransform(shift);

    const auto row = part<xaml::UIElement>(content_, L"UsualRow");
    const bool isBack = !isCropping() && row.Visibility() == xaml::Visibility::Collapsed;
    row.Visibility(visibleIf(!isCropping()));
    part<xaml::UIElement>(content_, L"CropRow").Visibility(visibleIf(isCropping()));
    if (isBack) {
        fitRow();  // the window or the text may have another size by now
    }
    useTool();
    showCropFrame();
    if (std::exchange(seen_, seen) != seen) {
        isFitted_ = true;
        fit();
    }
}

void EasyFace::showButtons() {
    for (const Button& each : Buttons) {
        // Done is also for whoever is content with the frame as it is.
        const bool isDone = each.command == Command::ApplyCrop;
        part<xaml::Controls::Control>(content_, each.name).IsEnabled(isDone || !each.command || window_.isOn(*each.command));
    }
}

void EasyFace::showProblem(const std::wstring& words) {
    part<xaml::UIElement>(content_, L"Problem").Visibility(visibleIf(!words.empty()));
    part<xaml::Controls::TextBlock>(content_, L"ProblemWords").Text(words);
}

void EasyFace::fitBars(int textPercent) {
    for (const wchar_t* const name : {L"Results", L"CropChoices"}) {
        controls::fitToWords(part<xaml::Controls::CommandBar>(content_, name), textPercent);
    }
    fitRow();
}

// In a narrow window or with large text there isn't room for the words beside the last icons.
void EasyFace::fitRow() {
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

// Real size, or smaller if there isn't room for that.
void EasyFace::fit() {
    if (!room_.XamlRoot() || room_.ActualWidth() <= 0) {
        return;
    }
    const double real = 1 / room_.XamlRoot().RasterizationScale();
    const double across = (room_.ActualWidth() - 2 * Margin) / seen_.width();
    const double along = (room_.ActualHeight() - 2 * Margin) / seen_.height();
    const double zoom = std::clamp(std::min({real, across, along}), 0.1, 8.0);
    room_.ChangeView(nullptr, nullptr, static_cast<float>(zoom), true);
}

// ---- The frame for cropping ----

void EasyFace::bindCropFrame() {
    const auto frame = part<xaml::Controls::Canvas>(content_, L"CropFrame");
    const auto at = [frame](const xaml::Input::PointerRoutedEventArgs& pointer) { return controls::toPoint(pointer.GetCurrentPoint(frame).Position()); };
    const auto grip = [this](Point point) {
        return gripAt(asRect(window_.model().cropFrame()), point, std::max(1, static_cast<int>(GripReach / room_.ZoomFactor())));
    };
    frame.PointerPressed([this, frame, at, grip](const auto&, const auto& pointer) {
        const Point point = at(pointer);
        if (const auto held = isCropping() ? grip(point) : std::nullopt) {
            drag_ = {.from = window_.model().cropFrame(), .grip = *held, .start = point};
            frame.CapturePointer(pointer.Pointer());
            pointer.Handled(true);  // or the sheet would move under it
        }
    });
    frame.PointerMoved([this, at, grip](const auto&, const auto& pointer) {
        const Point point = at(pointer);
        if (drag_ && isCropping()) {
            window_.model().dragCrop(drag_->from, drag_->grip, point.x - drag_->start.x, point.y - drag_->start.y);
            showCropFrame();
        } else if (isCropping()) {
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

void EasyFace::dragCrop(CropGrip grip, int right, int down) {
    window_.model().dragCrop(window_.model().cropFrame(), grip, right, down);
    showCropFrame();
}

void EasyFace::showCropFrame() {
    if (!isCropping()) {
        cropFrame_.hide();
        controls::showCropCursor(std::nullopt);
        AutomationProperties::SetName(room_, L"");
        return;
    }
    const Rect frame = asRect(window_.model().cropFrame());
    cropFrame_.show(inSheet(asRect(window_.model().shownFraming().crop)), inSheet(frame), 1 / static_cast<double>(room_.ZoomFactor()));
    const std::wstring width = std::to_wstring(frame.width());
    const std::wstring height = std::to_wstring(frame.height());
    part<xaml::Controls::TextBlock>(content_, L"CropWords").Text(text(Text::AreaSize, {width, height}));
    AutomationProperties::SetName(room_, winrt::hstring(text(Text::CropArea, {width, height})));
}

// ---- The pen that was used last ----

namespace {

constexpr std::pair<InkToolbarTool, const wchar_t*> WindowsPens[] = {
    {InkToolbarTool::BallpointPen, L"Pen"},
    {InkToolbarTool::Pencil, L"Pencil"},
    {InkToolbarTool::Highlighter, L"Highlighter"},
};
constexpr wchar_t ToolName[] = L"Tool";
constexpr wchar_t ColorName[] = L"Ink";  // after the name of the pen: 0xRRGGBB
constexpr wchar_t WidthName[] = L"Width";

int widthOf(const InkToolbarPenButton& pen) { return std::max(1, static_cast<int>(std::lround(pen.SelectedStrokeWidth()))); }

// The place in the palette that comes nearest.
int nearestTo(const winrt::Windows::Foundation::Collections::IVector<xaml::Media::Brush>& palette, winrt::Windows::UI::Color wanted) {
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

void EasyFace::findPens() {
    for (const auto& [tool, name] : WindowsPens) {
        if (const auto pen = tools_.GetToolButton(tool).try_as<InkToolbarPenButton>()) {
            pens_.push_back({.button = pen, .name = name});
        }
    }
}

// As the menu of a pen opens in high contrast, Windows shows other colors there, chooses the first of them,
// and says so as if a person had done it. From then on only what changes while the menu is open counts.
void EasyFace::colorChanged(std::size_t pen) {
    Pen& changed = pens_[pen];
    wasInHighContrast_ = wasInHighContrast_ || window_.window().look().highContrast;
    const auto brush = changed.button.SelectedBrush() ? changed.button.SelectedBrush().try_as<xaml::Media::SolidColorBrush>() : nullptr;
    if (brush && (changed.isMenuOpen || !wasInHighContrast_)) {
        const auto color = brush.Color();
        const auto now = static_cast<std::uint32_t>(color.R) << 16 | static_cast<std::uint32_t>(color.G) << 8 | color.B;
        changed.isNew = changed.isNew || now != changed.color;
        changed.color = now;
    }
}

void EasyFace::bindPen(std::size_t pen) {
    pens_[pen].button.RegisterPropertyChangedCallback(InkToolbarPenButton::SelectedBrushProperty(),
                                                      [this, pen](const auto&, const auto&) { colorChanged(pen); });
    if (const auto menu = xaml::Controls::Primitives::FlyoutBase::GetAttachedFlyout(pens_[pen].button)) {
        // A moment later, when Windows is done with it.
        menu.Opened([this, pen, isThere = isThere_, here = content_.Dispatcher()](const auto&, const auto&) {
            here.RunAsync(winrt::Windows::UI::Core::CoreDispatcherPriority::Low, [this, pen, isThere] {
                if (*isThere) {
                    pens_[pen].isMenuOpen = true;
                }
            });
        });
        menu.Closed([this, pen, isThere = isThere_](const auto&, const auto&) {
            if (*isThere) {
                pens_[pen].isMenuOpen = false;
            }
        });
    }
}

// As it was stored last, which can have been in Pro mode.
void EasyFace::loadPen() {
    const bool isFirst = pens_.empty();
    if (isFirst) {
        findPens();
    }
    const auto read = [this](const std::wstring& name) { return readUserNumber(window_.setup().registry.c_str(), name.c_str()); };
    for (std::size_t i = 0; i < pens_.size(); ++i) {
        const InkToolbarPenButton pen = pens_[i].button;
        const std::wstring name = pens_[i].name;
        const auto color = read(name + ColorName);
        const auto place = read(name + L"Color");  // in the list, as it was stored at first
        const auto width = read(name + WidthName);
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
        pens_[i].width = widthOf(pen);
        if (isFirst) {
            bindPen(i);
        }
    }
    const auto last = read(ToolName);
    for (const auto& [tool, name] : WindowsPens) {
        if (last == static_cast<std::uint32_t>(tool)) {
            tools_.ActiveTool(tools_.GetToolButton(tool));
        }
    }
    useTool();
}

void EasyFace::savePen() const {
    if (pens_.empty()) {
        return;  // it was closed at once
    }
    const auto write = [this](const std::wstring& name, std::uint32_t value) {
        RegSetKeyValueW(HKEY_CURRENT_USER, window_.setup().registry.c_str(), name.c_str(), REG_DWORD, &value, sizeof value);
    };
    for (const Pen& pen : pens_) {
        if (pen.isNew) {
            write(pen.name + ColorName, pen.color);
        }
        if (const int width = widthOf(pen.button); width != pen.width) {  // Pro mode has wider ones, and keeps them
            write(pen.name + WidthName, static_cast<std::uint32_t>(width));
        }
    }
    if (const auto active = tools_.ActiveTool()) {
        write(ToolName, static_cast<std::uint32_t>(active.ToolKind()));
    }
}

}  // namespace snip::draw

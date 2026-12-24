// The tools of the window for drawing that Windows' own ink doesn't have: arrow, box, text and blur.

#include "draw/DrawWindow.h"

#include "controls/Parts.h"
#include "draw/Markup.h"
#include "text/Text.h"
#include "theme/AccentLine.h"
#include "theme/Look.h"

#include <winrt/Windows.Devices.Input.h>
#include <winrt/Windows.Foundation.Numerics.h>
#include <winrt/Windows.UI.Input.h>
#include <winrt/Windows.UI.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <random>
#include <ranges>
#include <utility>

namespace snip::draw {

namespace {

namespace xaml = controls::xaml;
using controls::isDown;
using controls::part;
using controls::place;
using controls::toColor;
using controls::visibleIf;
using winrt::Windows::System::VirtualKey;
using winrt::Windows::UI::Input::Inking::InkDrawingAttributes;
using winrt::Windows::UI::Input::Inking::InkInputProcessingMode;
using winrt::Windows::UI::Input::Inking::InkPoint;
using winrt::Windows::UI::Input::Inking::InkStrokeBuilder;
using winrt::Windows::UI::Input::Inking::PenTipShape;
using xaml::Automation::AutomationProperties;
using xaml::Controls::InkToolbarPenButton;

constexpr int ClickReach = 4;  // on the screen. Who moves less than this has only clicked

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

double distanceTo(const winrt::Windows::Foundation::Point& a, const winrt::Windows::Foundation::Point& b, Point at) {
    const double across = b.X - a.X;
    const double down = b.Y - a.Y;
    const double length = across * across + down * down;
    const double along = length > 0 ? std::clamp(((at.x - a.X) * across + (at.y - a.Y) * down) / length, 0.0, 1.0) : 0;
    return std::hypot(a.X + along * across - at.x, a.Y + along * down - at.y);
}

bool isNear(const InkStroke& stroke, Point at) {
    constexpr float Reach = 4;
    // Most of them are somewhere else, and that is quickly said.
    const auto place = stroke.BoundingRect();
    if (at.x < place.X - Reach || at.x > place.X + place.Width + Reach || at.y < place.Y - Reach || at.y > place.Y + place.Height + Reach) {
        return false;
    }
    const double most = std::max(stroke.DrawingAttributes().Size().Width, stroke.DrawingAttributes().Size().Height) / 2 + Reach;
    const auto points = stroke.GetInkPoints();
    for (std::uint32_t i = 0; i < points.Size(); ++i) {
        if (distanceTo(points.GetAt(i > 0 ? i - 1 : 0).Position(), points.GetAt(i).Position(), at) <= most) {
            return true;
        }
    }
    return false;
}

}  // namespace

void DrawWindow::addTools() {
    // The way Windows writes its own icons there, so that they grow with the text as those do.
    const auto add = [this](Tool tool, const xaml::Controls::InkToolbarToolButton& button, const wchar_t* glyph, double size, Text words) {
        const xaml::Controls::TextBlock icon;
        icon.Text(glyph);
        icon.FontFamily(xaml::Media::FontFamily(look::font::Icons));
        icon.FontSize(size);
        icon.LineHeight(size);
        icon.LineStackingStrategy(xaml::LineStackingStrategy::BlockLineHeight);
        icon.TextLineBounds(xaml::TextLineBounds::Tight);
        icon.HighContrastAdjustment(xaml::ElementHighContrastAdjustment::None);
        AutomationProperties::SetAccessibilityView(icon, xaml::Automation::Peers::AccessibilityView::Raw);
        button.Content(icon);
        AutomationProperties::SetName(button, winrt::hstring(text(words)));
        window_.setTip(button, std::wstring(text(words)));
        own_[static_cast<std::size_t>(tool)] = button;
        tools_.Children().Append(button);
    };
    // Windows sorts them by their kind, and puts pens before the eraser. So the blur is a pen too, only
    // without colors and widths.
    const auto pen = [](bool hasMenu) {
        const xaml::Controls::InkToolbarCustomPenButton button;
        button.CustomPen(winrt::make<ShapePen>());
        if (hasMenu) {
            button.ConfigurationContent(xaml::Controls::InkToolbarPenConfigurationControl());
        }
        return button;
    };
    // Their pictures are 16 high then, like those of Windows' own.
    add(Tool::Arrow, pen(true), L"\uE72A", 20, Text::ArrowTool);
    xaml::Media::RotateTransform up;
    up.Angle(-45);
    const auto arrow = buttonOf(Tool::Arrow).Content().as<xaml::Controls::TextBlock>();
    arrow.RenderTransformOrigin({0.5f, 0.5f});
    arrow.RenderTransform(up);
    add(Tool::Box, pen(true), L"\uE739", 16, Text::BoxTool);
    add(Tool::Text, pen(true), L"\uE8D2", 20, Text::TextTool);
    add(Tool::Blur, pen(false), L"\uEB42", 16, Text::BlurTool);
}

void DrawWindow::bindTools() {
    const auto making = part<xaml::Controls::Canvas>(content_, L"Making");
    line_.IsHitTestVisible(false);
    const auto brush = [resources = xaml::Application::Current().Resources()](const wchar_t* name) {
        return resources.Lookup(winrt::box_value(name)).as<xaml::Media::Brush>();
    };
    const auto solid = [](look::Color color) { return xaml::Media::SolidColorBrush({255, color.red, color.green, color.blue}); };
    const auto accent = brush(L"SystemControlHighlightAccentBrush");
    const std::array<xaml::Media::Brush, 3> strokes{solid(look::DoubleOutline::OuterColor), accent, solid(look::DoubleOutline::InnerColor)};
    for (std::size_t i = 0; i < frame_.size(); ++i) {
        frame_[i].Stroke(strokes[i]);
        frame_[i].IsHitTestVisible(false);
    }
    removeBlur_.Background(accent);
    removeBlur_.Foreground(brush(L"SystemControlHighlightAltChromeWhiteBrush"));  // white, but for high contrast
    const xaml::Controls::FontIcon icon;
    icon.Glyph(L"\uE711");
    removeBlur_.Content(icon);
    removeBlur_.Padding({});
    removeBlur_.MinWidth(0);
    AutomationProperties::SetName(removeBlur_, winrt::hstring(text(Text::RemoveBlur)));
    window_.setTip(removeBlur_, std::wstring(text(Text::RemoveBlur)));
    removeBlur_.Click([this](const auto&, const auto&) { removeBlur(); });
    for (const xaml::UIElement& each : {xaml::UIElement(line_), xaml::UIElement(frame_[0]), xaml::UIElement(frame_[1]),
                                        xaml::UIElement(frame_[2]), xaml::UIElement(removeBlur_)}) {
        each.Visibility(xaml::Visibility::Collapsed);
        making.Children().Append(each);
    }

    tools_.ActiveToolChanged([this](const auto&, const auto&) { useTool(); });
    // While one of our tools is chosen, this lies over the ink and takes the pointer. The ink would do it
    // too, but no program can say what the pointer looks like there.
    const bool hasPen = hasPenToDrawWith();
    place(making, 0, 0, setup_.picture.width(), setup_.picture.height());
    if (hasPen) {
        making.ManipulationMode(xaml::Input::ManipulationModes::System);  // a finger moves the sheet
    }
    const auto at = [making](const xaml::Input::PointerRoutedEventArgs& pointer) { return controls::toPoint(pointer.GetCurrentPoint(making).Position()); };
    const auto draws = [this](const xaml::Input::PointerRoutedEventArgs& pointer) { return drawsWith_ == pointer.Pointer().PointerId(); };
    making.PointerPressed([this, making, at, hasPen](const auto&, const xaml::Input::PointerRoutedEventArgs& pointer) {
        const bool isFinger = pointer.Pointer().PointerDeviceType() == winrt::Windows::Devices::Input::PointerDeviceType::Touch;
        if (!tool_ || drawsWith_ || pointer.GetCurrentPoint(making).Properties().IsRightButtonPressed() || (isFinger && hasPen)) {
            return;
        }
        (void)making.CancelDirectManipulations();  // a pen would move the sheet too
        if (!making.CapturePointer(pointer.Pointer())) {
            return;  // nobody would hear where it is let go
        }
        drawsWith_ = pointer.Pointer().PointerId();
        room_.Focus(xaml::FocusState::Programmatic);  // the keys are for the sheet now
        press(at(pointer));
        showPointer();
        pointer.Handled(true);
    });
    making.PointerMoved([this, making, at, draws](const auto&, const xaml::Input::PointerRoutedEventArgs& pointer) {
        if (pointer.OriginalSource() == making) {
            showPointer();
        } else if (!writing_) {
            controls::showCursor(winrt::Windows::UI::Core::CoreCursorType::Arrow);  // over the button of a blur
        }
        if (draws(pointer)) {
            moveTo(at(pointer), isDown(VirtualKey::Shift));
        }
    });
    making.PointerReleased([this, making, draws](const auto&, const xaml::Input::PointerRoutedEventArgs& pointer) {
        if (draws(pointer)) {
            drawsWith_.reset();
            letGo();
            showPointer();
            making.ReleasePointerCapture(pointer.Pointer());
        }
    });
    making.PointerCaptureLost([this, draws](const auto&, const xaml::Input::PointerRoutedEventArgs& pointer) {
        if (draws(pointer)) {
            drawsWith_.reset();
            making_.reset();
            showMaking();
        }
    });
    making.PointerExited([](const auto&, const auto&) { controls::showCursor(winrt::Windows::UI::Core::CoreCursorType::Arrow); });

    if (const auto button = buttonOf(Tool::Text).try_as<InkToolbarPenButton>()) {
        button.RegisterPropertyChangedCallback(InkToolbarPenButton::SelectedStrokeWidthProperty(), [this](const auto&, const auto&) { showWriting(); });
    }

    // Windows' eraser knows only its own strokes. This says where it is, on a thread of Windows' own.
    using winrt::Windows::UI::Input::Inking::Core::CoreInkIndependentInputSource;
    eraserInput_ = CoreInkIndependentInputSource::Create(ink_.InkPresenter());
    const auto pass = [this, isErasing = isErasing_, here = content_.Dispatcher()](bool isPress) {
        return [this, isErasing, here, isPress](const auto&, const winrt::Windows::UI::Core::PointerEventArgs& pointer) {
            if (*isErasing && pointer.CurrentPoint().IsInContact()) {
                here.RunAsync(winrt::Windows::UI::Core::CoreDispatcherPriority::Normal, [this, isErasing, at = controls::toPoint(pointer.CurrentPoint().Position()), isPress] {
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

void DrawWindow::showPointer() const {
    using winrt::Windows::UI::Core::CoreCursorType;
    if (tool_ && tool_ != Tool::Text) {
        controls::showCross(window_.look().accent);
    } else {
        controls::showCursor(tool_ ? CoreCursorType::IBeam : CoreCursorType::Arrow);
    }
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
    // Without a background it lets everything through to the ink.
    part<xaml::Controls::Canvas>(content_, L"Making")
        .Background(tool_ ? xaml::Media::SolidColorBrush(winrt::Windows::UI::Colors::Transparent()) : nullptr);
    ink_.InkPresenter().InputProcessingConfiguration().Mode(tool_      ? InkInputProcessingMode::None
                                                            : isEraser ? InkInputProcessingMode::Erasing
                                                                       : InkInputProcessingMode::Inking);
}

void DrawWindow::choose(Tool tool) {
    tools_.ActiveTool(buttonOf(tool));
    useTool();
}

std::pair<std::uint32_t, int> DrawWindow::penOf(Tool tool) const {
    const auto pen = std::ranges::find(pens_, buttonOf(tool), &Pen::button);
    return pen == pens_.end() ? std::pair{0U, 1} : std::pair{pen->color, std::max(1, static_cast<int>(std::lround(pen->button.SelectedStrokeWidth())))};
}

template <typename Kind>
std::optional<Kind> DrawWindow::markAt(Point at) {
    for (const Mark& mark : drawing_.now().marks | std::views::reverse) {
        const auto* const wanted = std::get_if<Kind>(&mark);
        if ((wanted || std::holds_alternative<Blur>(mark)) && boundsOf(mark).contains(at)) {
            return wanted ? std::optional(*wanted) : std::nullopt;  // nobody sees what lies under a blur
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
                     .words = tool_ == Tool::Text ? markAt<Words>(at) : std::nullopt,
                     .blur = tool_ == Tool::Blur ? markAt<Blur>(at) : std::nullopt};
}

void DrawWindow::moveTo(Point at, bool isEven) {
    if (making_) {
        making_->to = !isEven || tool_ == Tool::Text ? at : tool_ == Tool::Arrow ? evenArrow(making_->from, at) : evenBox(making_->from, at);
        showMaking();
    }
}

void DrawWindow::letGo() {
    if (!making_) {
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
                chooseBlur(made.blur);
            } else {
                std::random_device chance;
                step([&] { drawing_.blur(Rect::between(made.from, made.to), static_cast<std::uint64_t>(chance()) << 32 | chance()); });
            }
            break;
        default: letGoOfWords(made, isClick); break;
    }
}

void DrawWindow::letGoOfWords(const Making& made, bool isClick) {
    if (!made.words) {
        const auto [color, size] = penOf(Tool::Text);
        // The pointer is in the middle of the line, as it is over words that are there.
        beginWriting({.at = {made.to.x, made.to.y - size * 2 / 3}, .text = {}, .color = color, .size = size}, std::nullopt);
        return;
    }
    if (isClick) {
        beginWriting(*made.words, made.words);
        return;
    }
    // Not so far that nobody could take hold of them again.
    Words words = *made.words;
    const Rect& whole = drawing_.picture();
    const int line = words.size * 4 / 3;
    words.at = {std::clamp(words.at.x + made.to.x - made.from.x, whole.left, std::max(whole.left, whole.right - words.size)),
                std::clamp(words.at.y + made.to.y - made.from.y, whole.top - line / 2, std::max(whole.top, whole.bottom - line))};
    step([&] { drawing_.rewrite(*made.words, words); });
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
    } else if (making_ && making_->words) {
        around = boundsOf(*making_->words)
                     .moved(making_->to.x - making_->from.x, making_->to.y - making_->from.y);
    } else if (chosenBlur_) {
        around = chosenBlur_->area;
    }
    // Nothing is dimmed here, so the accent has an edge on both sides, each one pixel of the screen wide.
    const double pixel = unit / (room_.XamlRoot() ? room_.XamlRoot().RasterizationScale() : 1);
    double inside = 0;
    for (std::size_t i = 0; i < frame_.size(); ++i) {
        frame_[i].Visibility(visibleIf(around.has_value()));
        if (around) {
            const double width = i == 1 ? look::LineWidth * unit : look::EdgeWidth * pixel;
            frame_[i].StrokeThickness(width);
            place(frame_[i], around->left + inside, around->top + inside, std::max(0.0, around->width() - 2 * inside),
                  std::max(0.0, around->height() - 2 * inside));
            inside += width;
        }
    }
    removeBlur_.Visibility(visibleIf(chosenBlur_.has_value()));
    if (chosenBlur_) {
        constexpr double Side = 28;
        const double size = Side * unit;
        const Rect seen = around->intersected(drawing_.now().crop);
        place(removeBlur_, std::max<double>(seen.left, seen.right - size), seen.top, size, size);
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

void DrawWindow::beginWriting(const Words& words, std::optional<Words> instead) {
    const auto pen = buttonOf(Tool::Text).as<InkToolbarPenButton>();
    if (instead) {
        // The menu of the tool speaks of these words now.
        pen.SelectedStrokeWidth(words.size);
        if (pen.Palette()) {
            pen.SelectedBrushIndex(nearestTo(pen.Palette(), toColor(words.color)));
        }
        if (const auto known = std::ranges::find(pens_, buttonOf(Tool::Text), &Pen::button); known != pens_.end()) {
            known->color = words.color;
            known->isNew = true;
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
                       .instead = std::move(instead),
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

void DrawWindow::chooseBlur(const std::optional<Blur>& which) {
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

Rect DrawWindow::chosenBlurPlace() const { return chosenBlur_ ? chosenBlur_->area : Rect{}; }

// Windows' eraser takes the strokes that it knows once it is moved over them. This is for a click on
// one, and for everything else.
void DrawWindow::eraseAt(Point at, bool isPress) {
    if (isPress) {
        hasErasedBlur_ = false;
        // If it took something with this very click after all, that is enough for one.
        constexpr auto SameClick = std::chrono::milliseconds(100);
        if (snip::now() - windowsErasedAt_ < SameClick) {
            return;
        }
    } else if (hasErasedBlur_) {
        return;  // what was hidden there is only seen now, and stays until the next touch
    }
    const Sheet& sheet = drawing_.now();
    for (std::size_t i = sheet.marks.size(); i-- > 0;) {
        const Mark mark = sheet.marks[i];
        const auto* const stroke = std::get_if<StrokeNumber>(&mark);
        if (stroke ? !isNear(strokes_[*stroke], at) : !boundsOf(mark).contains(at)) {
            continue;
        }
        if (stroke && !isPress) {
            const Layers layers = layersOf(sheet, [&](const Mark& each) { return boundsOf(each); });
            if (std::ranges::find(layers.strokes, i) != layers.strokes.end()) {
                return;  // it takes that one itself, and the next touch what lies below
            }
        }
        // A blur hides something, so rubbing over it isn't enough.
        const bool isBlur = std::holds_alternative<Blur>(mark);
        if (isPress || !isBlur) {
            hasErasedBlur_ = isBlur;
            step([&] { drawing_.remove(mark); });
        }
        return;
    }
}

}  // namespace snip::draw

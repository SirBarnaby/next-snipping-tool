#include "marks/MarkLayer.h"

#include "controls/CropFrameView.h"
#include "text/Text.h"
#include "theme/Look.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <variant>

namespace snip::marks {
namespace {

namespace xaml = controls::xaml;
using xaml::Automation::AutomationProperties;
using xaml::Controls::Canvas;
using xaml::Media::SolidColorBrush;
using xaml::Shapes::Polyline;

constexpr double HandleSide = 10;
constexpr double Marker = 0.5;  // how much of what is under a highlighter still shows

// It looks like the words themselves, so nothing moves once they are done.
constexpr wchar_t WritingMarkup[] = LR"(
<Border xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation" xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml">
  <TextBox AcceptsReturn="True" TextWrapping="Wrap" IsSpellCheckEnabled="False" IsTextScaleFactorEnabled="False" Padding="0"
           BorderThickness="0" MinWidth="24" MinHeight="0" Background="Transparent" UseSystemFocusVisuals="False"
           ScrollViewer.HorizontalScrollMode="Disabled" ScrollViewer.VerticalScrollMode="Disabled"
           ScrollViewer.HorizontalScrollBarVisibility="Disabled" ScrollViewer.VerticalScrollBarVisibility="Disabled">
    <TextBox.Resources>
      <SolidColorBrush x:Key="TextControlBackground" Color="Transparent"/>
      <SolidColorBrush x:Key="TextControlBackgroundPointerOver" Color="Transparent"/>
      <SolidColorBrush x:Key="TextControlBackgroundFocused" Color="Transparent"/>
    </TextBox.Resources>
  </TextBox>
</Border>)";

// The line around a chosen one shows on any picture, since one of its two colors does.
constexpr wchar_t ChosenMarkup[] = LR"(
<Canvas xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation">
  <Rectangle Stroke="White" StrokeThickness="1"/>
  <Rectangle Stroke="{ThemeResource SystemControlHighlightAccentBrush}" StrokeThickness="1" StrokeDashArray="3,3"/>
</Canvas>)";
constexpr wchar_t HandleMarkup[] = LR"(
<Ellipse xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation" Stroke="White" StrokeThickness="2"
         Fill="{ThemeResource SystemControlHighlightAccentBrush}"/>)";

SolidColorBrush brush(std::uint32_t color) { return SolidColorBrush(controls::toColor(color)); }

xaml::Media::Brush brush(const std::optional<std::uint32_t>& color) { return color ? brush(*color).as<xaml::Media::Brush>() : nullptr; }

// Two marks can be shown by the same element, one after the other.
bool isAlike(const Mark& a, const Mark& b) {
    const auto* const one = std::get_if<Shape>(&a.what);
    const auto* const other = std::get_if<Shape>(&b.what);
    const auto* const photo = std::get_if<Photo>(&a.what);
    return a.id == b.id && a.what.index() == b.what.index() && (!one || one->kind == other->kind) &&
           (!photo || photo->picture == std::get<Photo>(b.what).picture);
}

void round(const Polyline& line) {
    line.StrokeLineJoin(xaml::Media::PenLineJoin::Round);
    line.StrokeStartLineCap(xaml::Media::PenLineCap::Round);
    line.StrokeEndLineCap(xaml::Media::PenLineCap::Round);
}

void showLine(const Polyline& line, const Shape& shape, const Style& style) {
    line.Points().Clear();
    const float half = halfPixel(style);
    for (const Spot& spot : lineOf(shape, style.width)) {
        line.Points().Append({spot.x + half, spot.y + half});
    }
    line.Stroke(brush(style.color));
    line.StrokeThickness(style.width);
}

// The line of a XAML shape lies inside it, and ours on its edge.
void showFigure(const xaml::Shapes::Shape& figure, const Shape& shape, const Style& style) {
    const Rect frame = Rect::between(shape.from, shape.to);
    const double around = style.width / 2.0 - halfPixel(style);
    controls::place(figure, frame.left - around, frame.top - around, frame.width() + style.width, frame.height() + style.width);
    figure.Stroke(brush(style.color));
    figure.StrokeThickness(style.width);
    figure.Fill(brush(style.fill));
    if (const auto box = figure.try_as<xaml::Shapes::Rectangle>()) {
        box.RadiusX(roundness(style, frame));
        box.RadiusY(roundness(style, frame));
    }
}

// How a line is stretched, without where it lies.
Shift stretchOf(const Ink& ink) noexcept {
    Shift stretch = ink.shift;
    stretch.byX = stretch.byY = 0;
    return stretch;
}

// Returns how many of them it has now, and `has` is how many it had `before`. A line that only grows or goes
// elsewhere keeps what it has.
std::size_t showInk(const Polyline& line, const Ink& ink, const Style& style, const Ink& before, std::size_t has) {
    const auto points = line.Points();
    const std::vector<InkSpot>& spots = *ink.spots;
    // This is done to the points, since a transform would stretch the pen too.
    const Shift stretch = stretchOf(ink);
    const auto isSame = [&](std::size_t i) {
        const auto point = points.GetAt(static_cast<std::uint32_t>(i));
        const Spot spot = shifted(spots[i], stretch);
        return point.X == spot.x && point.Y == spot.y;
    };
    if (has < 2 || has > spots.size() || stretch != stretchOf(before) || !isSame(has - 1)) {
        points.Clear();
        has = 0;
    }
    for (; has < spots.size(); ++has) {
        const Spot spot = shifted(spots[has], stretch);
        points.Append({spot.x, spot.y});
    }
    if (has == 1) {
        const Spot spot = shifted(spots[0], stretch);
        points.Append({spot.x + 0.01f, spot.y});  // a line without length wouldn't show
    }
    xaml::Media::TranslateTransform place;
    place.X(ink.shift.byX);
    place.Y(ink.shift.byY);
    line.RenderTransform(place);
    line.Stroke(brush(style.color));
    line.StrokeThickness(std::max(ink.pen.width, ink.pen.height));
    return has;
}

void showStep(const xaml::Controls::Grid& all, const Step& step, const Style& style) {
    const int reach = reachOfStep(style);
    controls::place(all, step.at.x - reach, step.at.y - reach, 2 * reach, 2 * reach);
    all.Children().GetAt(0).as<xaml::Shapes::Ellipse>().Fill(brush(style.color));
    const auto number = all.Children().GetAt(1).as<xaml::Controls::TextBlock>();
    number.Text(std::to_wstring(step.number));
    const int font = numberFont(step, style);
    number.FontSize(font);
    number.Margin({0, 0, 0, 2.0 * DigitsBelowMiddle * font});
    number.Foreground(brush(numberColor(style)));
}

void showWords(const xaml::Controls::Border& all, const Words& words, const Style& style) {
    const int beside = besideWords(style);
    Canvas::SetLeft(all, words.at.x - beside);
    Canvas::SetTop(all, words.at.y);
    all.Padding({static_cast<double>(beside), 0, static_cast<double>(beside), 0});
    all.Background(brush(style.fill));
    all.CornerRadius({style.corner * 1.0, style.corner * 1.0, style.corner * 1.0, style.corner * 1.0});
}

// It turns around its middle, so its sides change places before.
void showPhoto(const xaml::Controls::Image& all, const Photo& photo) {
    const Rect& place = photo.place;
    const bool isSideways = photo.turns % 2 != 0;
    const double wide = isSideways ? place.height() : place.width();
    const double tall = isSideways ? place.width() : place.height();
    controls::place(all, (place.left + place.right - wide) / 2, (place.top + place.bottom - tall) / 2, wide, tall);
    xaml::Media::RotateTransform turn;
    turn.Angle(90.0 * photo.turns);
    all.RenderTransform(turn);
}

xaml::Controls::TextBlock textBlock() {
    const xaml::Controls::TextBlock words;
    words.FontFamily(xaml::Media::FontFamily(look::font::Words));
    words.IsTextScaleFactorEnabled(false);
    return words;
}

}  // namespace

// Windows' own for the same place of the crop frame. The ends of a line have none.
void showGripCursor(Grip grip) {
    static_assert(static_cast<int>(Grip::Whole) == static_cast<int>(CropGrip::Whole) &&
                  static_cast<int>(Grip::BottomRight) == static_cast<int>(CropGrip::BottomRight));
    controls::showCropCursor(grip > Grip::BottomRight ? CropGrip::Whole : static_cast<CropGrip>(grip));
}

MarkLayer::MarkLayer(const Canvas& canvas, Doors doors) : doors_(std::move(doors)) {
    marks_.RenderTransform(transform_);
    chosen_.IsHitTestVisible(false);
    canvas.Children().Append(marks_);
    canvas.Children().Append(chosen_);
}

void MarkLayer::fit(const Place& place) {
    if (place != place_) {
        place_ = place;
        transform_.Matrix({place.across, 0, 0, place.down, place.left, place.top});
    }
}

// ---- Those that are being made or changed ----

xaml::FrameworkElement MarkLayer::make(const Mark& mark) {
    if (std::holds_alternative<Words>(mark.what)) {
        const xaml::Controls::Border words;
        const auto inside = textBlock();
        inside.TextWrapping(xaml::TextWrapping::Wrap);
        words.Child(inside);
        return words;
    }
    if (std::holds_alternative<Step>(mark.what)) {
        const xaml::Controls::Grid step;
        step.Children().Append(xaml::Shapes::Ellipse());
        const auto number = textBlock();
        number.HorizontalAlignment(xaml::HorizontalAlignment::Center);
        number.VerticalAlignment(xaml::VerticalAlignment::Center);
        step.Children().Append(number);
        return step;
    }
    if (const auto* const shape = std::get_if<Shape>(&mark.what)) {
        if (shape->kind == Shape::Kind::Box || isEffect(*shape)) {
            return xaml::Shapes::Rectangle();
        }
        if (shape->kind == Shape::Kind::Ellipse) {
            return xaml::Shapes::Ellipse();
        }
    }
    if (const auto* const photo = std::get_if<Photo>(&mark.what)) {
        xaml::Media::Imaging::WriteableBitmap pixels{nullptr};
        controls::copyInto(pixels, *photo->picture);
        const xaml::Controls::Image picture;
        picture.Source(pixels);
        picture.Stretch(xaml::Media::Stretch::Fill);
        picture.RenderTransformOrigin({0.5f, 0.5f});
        return picture;
    }
    const Polyline line;
    round(line);
    return line;
}

void MarkLayer::update(Shown& shown, const Mark& mark) {
    const xaml::FrameworkElement& element = shown.element;
    const Style& style = mark.style;
    double opacity = style.opacity / 100.0;
    if (const auto* const ink = std::get_if<Ink>(&mark.what)) {
        shown.spots = showInk(element.as<Polyline>(), *ink, style, std::get<Ink>(shown.mark.what), shown.spots);
        opacity *= ink->pen.kind == Pen::Kind::Highlighter ? Marker : 1;
    } else if (const auto* const shape = std::get_if<Shape>(&mark.what)) {
        isStraight(*shape) ? showLine(element.as<Polyline>(), *shape, style) : showFigure(element.as<xaml::Shapes::Shape>(), *shape, style);
    } else if (const auto* const words = std::get_if<Words>(&mark.what)) {
        const auto all = element.as<xaml::Controls::Border>();
        showWords(all, *words, style);
        const auto inside = all.Child().as<xaml::Controls::TextBlock>();
        inside.Text(words->text);
        inside.FontSize(style.width);
        inside.Foreground(brush(style.color));
        inside.MaxWidth(std::max(1, words->room));
    } else if (const auto* const photo = std::get_if<Photo>(&mark.what)) {
        showPhoto(element.as<xaml::Controls::Image>(), *photo);
    } else {
        showStep(element.as<xaml::Controls::Grid>(), std::get<Step>(mark.what), style);
    }
    element.Opacity(opacity);
    shown.mark = mark;
}

void MarkLayer::show(const Marks& marks) {
    const bool areAlike = std::ranges::equal(shown_, marks, isAlike, &Shown::mark);
    if (!areAlike) {
        const auto children = marks_.Children();
        for (const Shown& each : shown_) {
            if (std::uint32_t place = 0; children.IndexOf(each.element, place)) {
                children.RemoveAt(place);
            }
        }
        shown_.clear();
        for (const Mark& mark : marks) {
            const auto element = make(mark);
            element.IsHitTestVisible(false);
            children.Append(element);
            shown_.push_back({.mark = mark, .element = element});
        }
    }
    for (std::size_t i = 0; i < marks.size(); ++i) {
        if (!areAlike || marks[i] != shown_[i].mark) {
            update(shown_[i], marks[i]);
        }
    }
}

// ---- Those that are chosen ----

void MarkLayer::showChosen(const Marks& marks) {
    std::vector<Rect> frames;
    for (const Mark& mark : marks) {
        const auto* const shape = std::get_if<Shape>(&mark.what);
        // A line that is alone has a handle at each end, and a frame would only hide it.
        if (marks.size() > 1 || !shape || !isStraight(*shape)) {
            frames.push_back(frameOf(mark));
        }
    }
    const std::vector<Handle> handles = marks.size() == 1 ? handlesOf(marks.front()) : std::vector<Handle>{};
    // What is there already only goes elsewhere, since this comes with each move of the mouse.
    const auto fill = [this](std::vector<xaml::FrameworkElement>& elements, std::size_t count, const wchar_t* markup) {
        while (elements.size() < count) {
            elements.push_back(xaml::Markup::XamlReader::Load(markup).as<xaml::FrameworkElement>());
            chosen_.Children().Append(elements.back());
        }
        for (std::size_t i = 0; i < elements.size(); ++i) {
            elements[i].Visibility(controls::visibleIf(i < count));
        }
    };
    fill(frames_, frames.size(), ChosenMarkup);
    fill(handles_, handles.size(), HandleMarkup);

    const auto across = [this](int x) { return std::round(place_.left + x * place_.across); };
    const auto down = [this](int y) { return std::round(place_.top + y * place_.down); };
    for (std::size_t i = 0; i < frames.size(); ++i) {
        const Rect& frame = frames[i];
        for (const auto& line : frames_[i].as<Canvas>().Children()) {
            controls::place(line.as<xaml::FrameworkElement>(), across(frame.left), down(frame.top), std::max(1.0, across(frame.right) - across(frame.left)),
                            std::max(1.0, down(frame.bottom) - down(frame.top)));
        }
    }
    for (std::size_t i = 0; i < handles.size(); ++i) {
        Canvas::SetZIndex(handles_[i], 1);
        controls::place(handles_[i], across(handles[i].at.x) - HandleSide / 2, down(handles[i].at.y) - HandleSide / 2, HandleSide, HandleSide);
    }
}

// ---- Words ----

void MarkLayer::write(const Mark* words) {
    if (!words) {
        if (writing_) {
            changed_.revoke();
            pressed_.revoke();
            // Otherwise Windows gives the keys to whatever comes first in the window.
            if (writing_.FocusState() != xaml::FocusState::Unfocused) {
                doors_.left();
            }
            if (std::uint32_t place = 0; marks_.Children().IndexOf(ground_, place)) {
                marks_.Children().RemoveAt(place);
            }
            writing_ = nullptr;
            ground_ = nullptr;
        }
        return;
    }
    if (!writing_) {
        ground_ = xaml::Markup::XamlReader::Load(WritingMarkup).as<xaml::Controls::Border>();
        writing_ = ground_.Child().as<xaml::Controls::TextBox>();
        AutomationProperties::SetName(writing_, winrt::hstring(text(Text::TextTool)));
        writing_.FontFamily(xaml::Media::FontFamily(look::font::Words));
        const std::wstring& before = std::get<Words>(words->what).text;
        writing_.Text(before);
        writing_.SelectionStart(static_cast<int>(before.size()));
        // The box has another color for each of its states.
        for (const wchar_t* const state : {L"TextControlForeground", L"TextControlForegroundPointerOver", L"TextControlForegroundFocused"}) {
            writing_.Resources().Insert(winrt::box_value(state), color_);
        }
        writing_.Foreground(color_);
        writing_.Loaded([](const auto& loaded, const auto&) { loaded.template as<xaml::Controls::Control>().Focus(xaml::FocusState::Programmatic); });
        changed_ = writing_.TextChanged(winrt::auto_revoke, [this](const auto&, const auto&) { doors_.changed(); });
        pressed_ = writing_.PreviewKeyDown(winrt::auto_revoke, [this](const auto&, const xaml::Input::KeyRoutedEventArgs& key) {
            if (key.Key() == winrt::Windows::System::VirtualKey::Escape) {
                key.Handled(true);
                doors_.ended();
            }
        });
        marks_.Children().Append(ground_);
    }
    showWriting(*words);
}

void MarkLayer::showWriting(const Mark& mark) {
    const auto& words = std::get<Words>(mark.what);
    showWords(ground_, words, mark.style);
    ground_.Opacity(mark.style.opacity / 100.0);
    writing_.FontSize(mark.style.width);
    writing_.MaxWidth(std::max(24, words.room));
    color_.Color(controls::toColor(mark.style.color));
}

void MarkLayer::focus() const {
    if (writing_) {
        writing_.Focus(xaml::FocusState::Programmatic);
    }
}

std::wstring MarkLayer::written() const { return writing_ ? std::wstring(writing_.Text()) : std::wstring{}; }

void MarkLayer::type(std::wstring_view words) const {
    if (writing_) {
        writing_.Text(words);
    }
}

bool MarkLayer::isInWriting(const winrt::Windows::Foundation::Point& at) const {
    if (!writing_) {
        return false;
    }
    const double x = (at.X - place_.left) / place_.across - Canvas::GetLeft(ground_);
    const double y = (at.Y - place_.top) / place_.down - Canvas::GetTop(ground_);
    return x >= 0 && y >= 0 && x < ground_.ActualWidth() && y < ground_.ActualHeight();
}

}  // namespace snip::marks

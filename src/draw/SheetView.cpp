#include "draw/SheetView.h"

#include "draw/Pictures.h"
#include "marks/InkStrokes.h"
#include "text/Text.h"

#include <winrt/Windows.Foundation.Numerics.h>
#include <winrt/Windows.UI.Input.h>

#include <algorithm>
#include <exception>
#include <memory>
#include <utility>
#include <vector>

namespace snip::draw {
namespace {

namespace xaml = controls::xaml;
using editing::part;
using winrt::Windows::System::VirtualKey;

constexpr double BesidePicture = 16;
constexpr double EraserReach = 6;
constexpr double WidestTip = 100;  // of Windows' ink. A wider one is drawn without it

}  // namespace

SheetView::SheetView(const xaml::FrameworkElement& window, DrawModel& model, SheetPainter& painter, Doors doors, Paper paper)
    : PictureRoom(window, model, std::move(doors)),
      model_(model),
      painter_(painter),
      own_(std::move(paper)),
      border_(part<xaml::Controls::Border>(window, L"SnipBorder")),
      canvas_(part<xaml::Controls::InkCanvas>(window, L"Ink")),
      paper_(canvas_, paperDoors()) {
    using winrt::Windows::UI::Core::CoreInputDeviceTypes;
    canvas_.InkPresenter().InputDeviceTypes(CoreInputDeviceTypes::Mouse | CoreInputDeviceTypes::Pen | CoreInputDeviceTypes::Touch);
    paper_.use(InkPaper::Use::Nothing);
}

InkPaper::Doors SheetView::paperDoors() {
    return {.drawn = [this](const Strokes& strokes) { takeStrokes(strokes); },
            .rubbed = [this](Point at, bool isPress) { rub(inRoom(at), isPress); },
            .pointed =
                [this](std::optional<Point> at) {
                    showPointed(at ? std::optional(inRoom(*at)) : std::nullopt);
                    fitPaper();
                },
            .begun = [this] { own_.begun(); },
            .menu = [this](Point at) { openMenu(inRoom(at)); }};
}

// ---- What shows ----

void SheetView::makePicture() {
    Made wanted{.turns = model_.sheet().turns, .marks = model_.painted(), .crop = model_.shownFraming().crop, .size = place()->made()};
    if (wanted == made_) {
        take(shown());  // it may show elsewhere or larger now, such as at 200% instead of 100%
        return;
    }
    try {
        auto picture = std::make_shared<const Image>(partOf(painter_.shown(wanted.turns, wanted.marks), wanted.crop, wanted.size, painter_.isOpaque()));
        made_ = std::move(wanted);
        take(std::move(picture));
    } catch (const std::exception&) {  // Windows paints the marks, and that can fail
        own_.couldNotDraw();
    }
}

bool SheetView::hasAllMarks() { return made_ && made_->marks == model_.painted(); }

bool SheetView::isOutdated() const { return !made_ || made_->crop != model_.shownFraming().crop; }

std::wstring SheetView::pictureName() const { return std::wstring(text(Text::SnipName)); }

double SheetView::brushSize() const { return model_.tool() == Tool::Eraser ? 2 * EraserReach : 0; }

void SheetView::showTool() {
    showBorder();
    fitPaper();
    showRuler();
}

// It is outside of the picture, as in the finished snip.
void SheetView::showBorder() {
    const Border& border = model_.sheet().border;
    const bool shows = border.width > 0 && model_.tool() != Tool::Crop;
    const double pixel = room().XamlRoot() ? 1 / room().XamlRoot().RasterizationScale() : 1.0;
    // Its room is as large as at the real size, whatever the zoom, or each of the two would change the other.
    const double most = std::min(ground().ActualWidth(), ground().ActualHeight()) / 4;
    setAround(BesidePicture + (shows ? std::min(border.width * pixel, most) : 0));
    border_.Visibility(editing::visibleIf(shows));
    if (shows) {
        const editing::Box& box = place()->box();
        const double width = std::max(border.width * box.width / model_.shownFraming().width(), pixel);
        editing::placeAt(border_, {.left = box.left - width, .top = box.top - width, .width = box.width + 2 * width, .height = box.height + 2 * width});
        border_.BorderThickness({width, width, width, width});
        border_.BorderBrush(xaml::Media::SolidColorBrush(controls::toColor(border.color)));
    }
}

// ---- Windows' own ink ----

SheetView::Point SheetView::inRoom(Point onPaper) const {
    return {onPaper.X - static_cast<float>(around()), onPaper.Y - static_cast<float>(around())};
}

// It lies over all the room there is, so that a line can come in from beside the picture.
void SheetView::fitPaper() {
    if (paper_.isDrawing() || !place()) {
        return;
    }
    const std::optional<marks::Tool> tool = DrawModel::isPen(model_.tool()) ? editing::handTool(model_.tool()) : std::nullopt;
    if (!tool) {
        paper_.use(InkPaper::Use::Nothing);
        return;
    }
    const Tip tip{.tool = *tool, .style = model_.hand().style(*tool), .scale = place()->scale()};
    const bool isStraight = controls::isDown(VirtualKey::Shift) && !model_.hasRuler();
    const bool isForWindows = !isStraight && !model_.hand().isBusy() && tip.style.width * tip.scale <= WidestTip;
    controls::place(canvas_, -around(), -around(), room().ActualWidth() + 2 * around(), room().ActualHeight() + 2 * around());
    if (isForWindows && tip != tip_) {
        const marks::Pen pen = marks::penOf(tip.tool, tip.style.width);
        auto look = marks::attributesOf(pen);
        const auto scale = static_cast<float>(tip.scale);
        look.Size({pen.width * scale, pen.height * scale});
        look.Color(controls::toColor(tip.style.color));
        look.DrawAsHighlighter(pen.kind == marks::Pen::Kind::Highlighter);
        canvas_.InkPresenter().UpdateDefaultDrawingAttributes(look);
        canvas_.Opacity(tip.style.opacity / 100.0);
        tip_ = tip;
    }
    paper_.use(isForWindows ? InkPaper::Use::Drawing : InkPaper::Use::Nothing);
}

void SheetView::showRuler() {
    const bool shows = model_.hasRuler();
    if (shows && !ruler_) {
        ruler_ = winrt::Windows::UI::Input::Inking::InkPresenterRuler(canvas_.InkPresenter());
        const double right = (room().ActualWidth() - ruler_.Length()) / 2 + around();
        const double down = (room().ActualHeight() - ruler_.Width()) / 2 + around();
        ruler_.Transform({1, 0, 0, 1, static_cast<float>(right), static_cast<float>(down)});
    }
    if (ruler_ && ruler_.IsVisible() != shows) {
        ruler_.IsVisible(shows);
    }
}

void SheetView::takeStrokes(const Strokes& strokes) {
    if (!tip_ || !place()) {
        return;
    }
    marks::Marks lines;
    for (const auto& stroke : strokes) {
        std::vector<marks::InkSpot> spots = marks::spotsOf(stroke);
        for (marks::InkSpot& spot : spots) {
            const Point at = inRoom({spot.x, spot.y});
            const editing::Spot there = place()->toRecorded(at.X, at.Y);
            spot.x = static_cast<float>(there.x);
            spot.y = static_cast<float>(there.y);
        }
        lines.push_back({.style = tip_->style, .what = marks::inkOf(std::move(spots), marks::penOf(tip_->tool, tip_->style.width))});
    }
    doors().change([&] { model_.addLines(std::move(lines)); });
}

// ---- The eraser, and the other end of a pen, which is one whatever is in hand ----

bool SheetView::isForTool(const PointerEvent& pointer) const {
    return model_.isMarking() && pointer.GetCurrentPoint(room()).Properties().IsEraser();
}

bool SheetView::useTool(Point at, const PointerEvent& /*pointer*/) {
    isRubbing_ = true;
    rub(at, true);
    return true;
}

void SheetView::moveTool(Point /*at*/, const PointerEvent& pointer) {
    if (!isRubbing_) {
        fitPaper();
        return;
    }
    // Everywhere it has been since, the newest first.
    const auto points = pointer.GetIntermediatePoints(room());
    doors().change([&] {
        for (std::uint32_t i = points.Size(); i-- > 0;) {
            const Point at = points.GetAt(i).Position();
            const editing::Spot there = place()->toRecorded(at.X, at.Y);
            model_.rub(there.x, there.y, EraserReach / place()->scale(), false);
        }
    });
}

void SheetView::rub(Point at, bool isPress) {
    if (!place()) {
        return;
    }
    const editing::Spot there = place()->toRecorded(at.X, at.Y);
    doors().change([&] { model_.rub(there.x, there.y, EraserReach / place()->scale(), isPress); });
}

}  // namespace snip::draw

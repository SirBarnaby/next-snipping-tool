#include "recorder/editor/window/PictureView.h"

#include "recorder/DecimalPoint.h"
#include "recorder/editor/EditorWords.h"
#include "text/Text.h"

#include <algorithm>
#include <iterator>
#include <random>
#include <utility>
#include <vector>

namespace snip::recorder::editor {
namespace {

constexpr std::size_t PicturesKept = 2;

// They show by themselves, see MarkLayer.
ClipFrame withoutHeld(ClipFrame frame, const marks::MarkHand& hand) {
    std::vector<marks::MarkId> held;
    std::ranges::transform(hand.held(), std::back_inserter(held), &marks::Mark::id);
    if (hand.writing()) {
        held.push_back(hand.writing()->id);
    }
    const auto isHere = [&](marks::MarkId id) { return std::ranges::find(held, id) != held.end(); };
    if (frame.marks && std::ranges::any_of(*frame.marks, isHere)) {
        std::vector<marks::MarkId> others;
        std::ranges::remove_copy_if(*frame.marks, std::back_inserter(others), isHere);
        frame.marks = std::make_shared<const std::vector<marks::MarkId>>(std::move(others));
    }
    return frame;
}

}  // namespace

PictureView::PictureView(const xaml::FrameworkElement& window, EditorModel& model, Doors doors, Written written)
    : PictureRoom(window, model, std::move(doors)),
      model_(model),
      written_(std::move(written)),
      stroke_(part<xaml::Shapes::Polyline>(window, L"Stroke")),
      hiding_(part<xaml::Controls::Canvas>(window, L"Hiding")),
      maker_(PicturesKept, [this, later = this->doors().later] { later([this] { showLatest(); }); }) {}

// ---- What shows ----

void PictureView::makePicture() {
    const View view = model_.shownView();
    isOutdated_ = isOutdated_ || view.crop != crop_;
    crop_ = view.crop;
    const auto& frames = model_.clip().frames;
    const std::optional<std::size_t> before = model_.comparedWith();
    wanted_ = {.frame = withoutHeld(frames[model_.current()], model_.marks().hand()), .before = before ? std::optional(frames[*before]) : std::nullopt};
    View look = view;
    if (!before) {
        look.colors = look.colors.toneOnly();  // the palette has the rest of them
    }
    maker_.want({.store = model_.clip().store,
                 .marks = model_.clip().marks,
                 .view = look,
                 .size = place()->made(),
                 .palette = before ? nullptr : palette()},
                {wanted_});
    showLatest();  // it may have been made before
}

void PictureView::showLatest() {
    const PictureMaker::Picture latest = maker_.latest();
    if (!latest || !place() || (latest == shown() && isOutdated_)) {
        return;
    }
    isOutdated_ = false;
    take(latest);
}

bool PictureView::hasAllMarks() {
    const PictureMaker::Picture made = maker_.find(wanted_);
    return made && made == shown();  // and not only made, or they would go for a moment
}

// The colors that the GIF can have, unless they are close enough to those that were recorded.
std::shared_ptr<const gif::Palette> PictureView::palette() {
    const ColorChoice& colors = model_.clip().view.colors;
    if (colors.keepsColors()) {
        return nullptr;
    }
    // One table for all frames is only known once all of them have been looked at.
    if (gif::needsAllColors(colors)) {
        const auto written = written_();
        if (written && written->written.palette && written->clip.view.colors == colors) {
            return written->written.palette;
        }
    }
    if (!palette_ || paletteOf_ != colors) {
        palette_ = std::make_shared<const gif::Palette>(gif::paletteFor(colors));
        paletteOf_ = colors;
    }
    return palette_;
}

std::wstring PictureView::pictureName() const {
    const auto& frames = model_.clip().frames;
    return frameName(model_.current(), frames.size(), frames[model_.current()].delay, decimalPoint());
}

// ---- The tools that only a GIF has ----

double PictureView::brushSize() const {
    return model_.tool() == Tool::Freeze ? model_.value(Setting::Brush).value_or(1) * (place() ? place()->scale() : 1) : 0;
}

void PictureView::showTool() {
    // The mask itself is as exact as the picture. This line shows the same while the brush moves.
    if (!model_.stroke()) {
        stroke_.Points().Clear();
    }
    stroke_.StrokeThickness(model_.value(Setting::Brush).value_or(1) * place()->scale());
    showHiding();
}

// What is about to be hidden.
void PictureView::showHiding() {
    const std::optional<Area> area = model_.hiding();
    hiding_.Visibility(visibleIf(area.has_value()));
    if (area) {
        const auto lines = place()->linesAround(*area);
        for (std::uint32_t i = 0; i < lines.size(); ++i) {
            const auto line = hiding_.Children().GetAt(i).as<xaml::Shapes::Rectangle>();
            editing::placeAt(line, lines[i].box);
            line.StrokeThickness(lines[i].thickness);
        }
    }
}

bool PictureView::useTool(Point at, const PointerEvent& /*pointer*/) {
    const Tool tool = model_.tool();
    if (tool != Tool::Freeze && tool != Tool::Blur && tool != Tool::Fill) {
        return false;
    }
    model_.beginStroke(place()->toRecorded(at.X, at.Y));
    if (tool == Tool::Freeze) {
        stroke_.Points().Clear();
        stroke_.Points().Append(at);
        stroke_.Points().Append({at.X + 0.01F, at.Y});  // a line without length wouldn't show
    }
    return true;
}

void PictureView::moveTool(Point at, const PointerEvent& pointer) {
    if (model_.stroke()) {
        // Everywhere the brush has been since, or a quick one would leave corners.
        const auto points = pointer.GetIntermediatePoints(room());
        for (std::uint32_t i = points.Size(); i-- > 0;) {
            const Point each = points.GetAt(i).Position();
            model_.moveStroke(place()->toRecorded(each.X, each.Y));
            stroke_.Points().Append(each);
        }
    } else if (model_.isDragging()) {
        model_.moveStroke(place()->toRecorded(at.X, at.Y));
        showHiding();
    }
}

void PictureView::endTool(bool counts) {
    std::random_device chance;
    doors().change([&] { model_.endStroke(counts, std::uint64_t{chance()} << 32 | chance()); });
}

}  // namespace snip::recorder::editor

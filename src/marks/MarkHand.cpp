#include "marks/MarkHand.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <memory>
#include <utility>

namespace snip::marks {
namespace {

constexpr double ClickReach = 4;  // in the window. Who moves less than this has only clicked
constexpr int Apart = 12;         // a copy from what it was made of
constexpr int LeftInside = 12;    // of a mark, or nobody could take hold of it again

constexpr std::uint32_t Red = 0xE81123;
constexpr std::uint32_t Yellow = 0xFFE600;

Point pointOf(const InkSpot& at) noexcept { return {static_cast<int>(std::lround(at.x)), static_cast<int>(std::lround(at.y))}; }

bool drawsByHand(Tool tool) noexcept { return tool == Tool::Pen || tool == Tool::Highlighter; }

std::optional<Shape::Kind> shapeOf(Tool tool) noexcept {
    switch (tool) {
        case Tool::Line: return Shape::Kind::Line;
        case Tool::Arrow: return Shape::Kind::Arrow;
        case Tool::Box: return Shape::Kind::Box;
        case Tool::Ellipse: return Shape::Kind::Ellipse;
        default: return std::nullopt;
    }
}

Pen penOf(Tool tool, int width) noexcept {
    const auto wide = static_cast<float>(width);
    if (tool == Tool::Highlighter) {
        return {.kind = Pen::Kind::Highlighter, .isSquare = true, .width = std::max(1.0f, wide / 3), .height = wide, .ignoresPressure = true};
    }
    return {.width = wide, .height = wide};
}

// Without the empty lines and spaces that nobody sees.
std::wstring trimmed(std::wstring_view words) {
    std::wstring text(words);
    std::ranges::replace(text, L'\r', L'\n');
    text.erase(text.find_last_not_of(L" \n\t") + 1);
    return text;
}

int nextNumber(const Marks& marks) {
    int last = 0;
    for (const Mark& mark : marks) {
        if (const auto* const step = std::get_if<Step>(&mark.what)) {
            last = std::max(last, step->number);
        }
    }
    return last + 1;
}

}  // namespace

Tool toolOf(const Mark& mark) noexcept {
    if (const auto* const ink = std::get_if<Ink>(&mark.what)) {
        return ink->pen.kind == Pen::Kind::Highlighter ? Tool::Highlighter : Tool::Pen;
    }
    if (const auto* const shape = std::get_if<Shape>(&mark.what)) {
        switch (shape->kind) {
            case Shape::Kind::Line: return Tool::Line;
            case Shape::Kind::Arrow: return Tool::Arrow;
            case Shape::Kind::Box: return Tool::Box;
            case Shape::Kind::Ellipse: return Tool::Ellipse;
        }
    }
    return std::holds_alternative<Words>(mark.what) ? Tool::Words : Tool::Step;
}

Mark restyled(Mark mark, const Style& style) {
    if (auto* const ink = std::get_if<Ink>(&mark.what); ink && style.width != mark.style.width) {
        const Pen tip = penOf(toolOf(mark), style.width);
        ink->pen.width = tip.width;
        ink->pen.height = tip.height;
    }
    mark.style = style;
    return mark;
}

MarkHand::MarkHand(Doors doors) : doors_(std::move(doors)) {
    styles_.fill({.color = Red, .width = 4});
    setStyle(Tool::Words, {.color = Red, .width = 24});
    setStyle(Tool::Highlighter, {.color = Yellow, .width = 24});
    setStyle(Tool::Step, {.color = Red, .width = 20});
}

void MarkHand::use(Tool tool) {
    if (tool == tool_) {
        return;
    }
    release(false);
    tool_ = tool;
    if (tool != Tool::Choose) {
        letGo();
    }
}

// ---- The pointer ----

bool MarkHand::isChosen(MarkId id) const noexcept { return std::ranges::find(chosen_, id) != chosen_.end(); }

std::optional<std::size_t> MarkHand::under(const Marks& marks, double x, double y, double reach) const {
    const auto found = markAt(marks, x, y, reach);
    return found && doors_.isHidden && doors_.isHidden(marks[*found].id, x, y) ? std::nullopt : found;
}

bool MarkHand::takes(const Mark& mark) const noexcept {
    return tool_ == Tool::Choose || (tool_ == Tool::Words && std::holds_alternative<Words>(mark.what));
}

// A handle of the one that is chosen, or a place where any of the chosen ones is painted.
std::optional<Grip> MarkHand::gripOf(const Marks& all, double x, double y, double reach) const {
    if (drawsByHand(tool_)) {
        return std::nullopt;  // the next line can begin right beside the last one
    }
    Marks mine;
    std::ranges::copy_if(all, std::back_inserter(mine), [this](const Mark& each) { return isChosen(each.id); });
    if (mine.size() == 1) {
        if (const auto handle = handleAt(mine.front(), x, y, reach)) {
            return handle;
        }
    }
    return under(mine, x, y, reach) ? std::optional(Grip::Whole) : std::nullopt;
}

std::optional<Grip> MarkHand::gripAt(double x, double y, double reach) const {
    const Marks all = doors_.marks();
    if (const auto grip = gripOf(all, x, y, reach)) {
        return grip;
    }
    const auto there = under(all, x, y, reach);
    return there && takes(all[*there]) ? std::optional(Grip::Whole) : std::nullopt;
}

void MarkHand::press(const InkSpot& at, double pixel, double reach, bool extends) {
    release(false);
    isDown_ = true;
    from_ = at_ = at;
    pixel_ = pixel;
    reach_ = reach;
    extends_ = extends;
    leaves_.reset();
    const Marks all = doors_.marks();
    if (!extends) {
        grip_ = gripOf(all, at.x, at.y, reach);
    }
    if (!grip_) {
        const auto there = under(all, at.x, at.y, reach);
        const bool isTaken = there && takes(all[*there]);
        if (!isTaken && !extends) {
            letGo();
        }
        if (isTaken) {
            const MarkId id = all[*there].id;
            if (!extends) {
                chosen_ = {id};
            } else if (isChosen(id)) {
                leaves_ = id;  // if it isn't dragged
            } else {
                chosen_.push_back(id);
            }
            grip_ = Grip::Whole;
        }
    }
    if (grip_) {
        before_ = chosenMarks();
    } else if (tool_ != Tool::Choose) {
        begin(at);
    }
}

void MarkHand::begin(const InkSpot& at) {
    const Style& look = style(tool_);
    if (drawsByHand(tool_)) {
        spots_ = {at};
        held_ = {{.style = look, .what = Ink{.spots = std::make_shared<const std::vector<InkSpot>>(spots_), .pen = penOf(tool_, look.width)}}};
    } else if (const auto kind = shapeOf(tool_)) {
        held_ = {{.style = look, .what = Shape{.kind = *kind, .from = pointOf(at), .to = pointOf(at)}}};
    } else if (tool_ == Tool::Step) {
        held_ = {{.style = look, .what = Step{.at = pointOf(at), .number = nextNumber(doors_.marks())}}};
    }
}

Point MarkHand::keptInside(int right, int down) const {
    const Rect picture = doors_.picture();
    Rect all;
    for (const Mark& mark : before_) {
        const Rect frame = frameOf(mark);
        all = all.united({frame.left, frame.top, std::max(frame.right, frame.left + 1), std::max(frame.bottom, frame.top + 1)});
    }
    const auto kept = [](int by, int start, int end, int first, int last) {
        const int least = first + LeftInside - end;
        const int most = last - LeftInside - start;
        return least <= most ? std::clamp(by, std::min(least, 0), std::max(most, 0)) : by;
    };
    return {kept(right, all.left, all.right, picture.left, picture.right), kept(down, all.top, all.bottom, picture.top, picture.bottom)};
}

void MarkHand::drag(int right, int down, bool isEven) {
    if (grip_ == Grip::Whole) {
        const Point by = keptInside(right, down);
        right = by.x;
        down = by.y;
    }
    held_.clear();
    for (const Mark& mark : before_) {
        Mark now = dragged(mark, *grip_, right, down, isEven);
        held_.push_back(grip_ != Grip::Whole && std::holds_alternative<Words>(now.what) ? doors_.measured(std::move(now)) : std::move(now));
    }
}

void MarkHand::move(std::span<const InkSpot> spots, bool isEven) {
    if (!isDown_ || spots.empty()) {
        return;
    }
    const InkSpot& at = spots.back();
    at_ = at;
    const Point start = pointOf(from_);
    const Point now = pointOf(at);
    if (grip_) {
        // A hand that trembles in a click moves nothing.
        if (!held_.empty() || std::hypot(at.x - from_.x, at.y - from_.y) >= ClickReach * pixel_) {
            drag(static_cast<int>(std::lround(at.x - from_.x)), static_cast<int>(std::lround(at.y - from_.y)), isEven);
        }
        return;
    }
    if (held_.empty()) {
        return;
    }
    Mark& mark = held_.front();
    if (auto* const shape = std::get_if<Shape>(&mark.what)) {
        shape->to = !isEven ? now : isStraight(*shape) ? evenLine(start, now) : evenBox(start, now);
    } else if (auto* const step = std::get_if<Step>(&mark.what)) {
        step->at = now;
    } else if (auto* const ink = std::get_if<Ink>(&mark.what)) {
        if (isEven) {
            const Point end = evenLine(start, now);
            spots_ = {from_, {.x = static_cast<float>(end.x), .y = static_cast<float>(end.y), .pressure = from_.pressure}};
        } else {
            spots_.insert(spots_.end(), spots.begin(), spots.end());
        }
        ink->spots = std::make_shared<const std::vector<InkSpot>>(spots_);
    }
}

void MarkHand::release(bool counts) {
    if (!std::exchange(isDown_, false)) {
        return;
    }
    if (counts) {
        finish(std::hypot(at_.x - from_.x, at_.y - from_.y) < ClickReach * pixel_);
    }
    grip_.reset();
    before_.clear();
    spots_.clear();
    held_.clear();
}

void MarkHand::finish(bool isClick) {
    if (grip_) {
        if (!held_.empty() && held_ != before_) {
            doors_.put(std::exchange(held_, {}), false);
        } else if (isClick && tool_ == Tool::Words) {
            (void)write(at_.x, at_.y, reach_);
        } else if (isClick && leaves_) {
            std::erase(chosen_, *leaves_);
        } else if (isClick && !extends_ && grip_ == Grip::Whole) {
            const Marks mine = chosenMarks();  // of several only this one
            if (const auto there = under(mine, at_.x, at_.y, reach_)) {
                chosen_ = {mine[*there].id};
            }
        }
        return;
    }
    if (tool_ == Tool::Words && !write(at_.x, at_.y, reach_)) {
        // The pointer is in the middle of the line, as it is over words that are there.
        const Style& look = style(tool_);
        const Point at{pointOf(at_).x, pointOf(at_).y - look.width * 2 / 3};
        writing_ = Mark{.style = look, .what = Words{.at = at, .text = {}, .room = std::max(look.width * 2, doors_.picture().right - at.x)}};
        return;
    }
    if (held_.empty()) {
        return;
    }
    if (isClick && shapeOf(tool_)) {
        const Marks all = doors_.marks();
        if (const auto there = under(all, at_.x, at_.y, reach_)) {
            chosen_ = {all[*there].id};
        }
        return;
    }
    Mark made = std::move(held_.front());
    held_.clear();
    made.id = doors_.newId();
    if (!drawsByHand(tool_)) {
        chosen_ = {made.id};
    }
    doors_.put({std::move(made)}, false);
}

// ---- Words ----

bool MarkHand::write(double x, double y, double reach) {
    const Marks all = doors_.marks();
    const auto there = under(all, x, y, reach);
    if (!there || !std::holds_alternative<Words>(all[*there].what)) {
        return false;
    }
    writing_ = all[*there];
    chosen_ = {writing_->id};
    return true;
}

Mark MarkHand::written(std::wstring_view text) const {
    Mark mark = *writing_;
    std::get<Words>(mark.what).text = trimmed(text);
    return mark;
}

bool MarkHand::isChanged(std::wstring_view text) const {
    if (!writing_) {
        return false;
    }
    if (writing_->id == 0) {
        return !trimmed(text).empty();
    }
    const Marks all = doors_.marks();
    const auto before = std::ranges::find(all, writing_->id, &Mark::id);
    return before == all.end() || *before != written(text);
}

bool MarkHand::writeInChosen() {
    const Marks chosen = chosenMarks();
    if (chosen.size() != 1 || !std::holds_alternative<Words>(chosen.front().what)) {
        return false;
    }
    writing_ = chosen.front();
    return true;
}

void MarkHand::endWriting(std::wstring_view text) {
    if (!writing_) {
        return;
    }
    const bool isChange = isChanged(text);
    Mark mark = written(text);
    writing_.reset();
    if (!isChange) {
        return;
    }
    if (std::get<Words>(mark.what).text.empty()) {
        doors_.remove({mark.id});
        return;
    }
    if (mark.id == 0) {
        mark.id = doors_.newId();
    }
    chosen_ = {mark.id};
    doors_.put({doors_.measured(std::move(mark))}, false);
}

void MarkHand::restyleWriting(const Style& style) {
    if (writing_) {
        writing_->style = style;
    }
}

// ---- Those that are chosen ----

std::vector<MarkId> MarkHand::chosen() const { return idsOf(chosenMarks()); }

Marks MarkHand::chosenMarks() const {
    if (chosen_.empty()) {
        return {};
    }
    Marks all = doors_.marks();
    std::erase_if(all, [this](const Mark& each) { return !isChosen(each.id); });
    return all;
}

void MarkHand::choose(std::vector<MarkId> ids) { chosen_ = std::move(ids); }

bool MarkHand::chooseNext(bool isForward) {
    const Marks all = doors_.marks();
    const auto now = std::ranges::find_if(all, [this](const Mark& each) { return isChosen(each.id); });
    const auto count = static_cast<std::ptrdiff_t>(all.size());
    std::ptrdiff_t next = isForward ? 0 : count - 1;
    if (now != all.end()) {
        next = now - all.begin() + (isForward ? 1 : -1);
    }
    if (next < 0 || next >= count) {
        letGo();
        return false;
    }
    chosen_ = {all[static_cast<std::size_t>(next)].id};
    return true;
}

void MarkHand::nudge(int right, int down) {
    before_ = chosenMarks();
    if (!before_.empty()) {
        const Point by = keptInside(right, down);
        Marks next;
        std::ranges::transform(before_, std::back_inserter(next), [by](const Mark& mark) { return moved(mark, by.x, by.y); });
        before_.clear();
        doors_.put(std::move(next), true);
    }
}

void MarkHand::removeChosen() {
    if (const std::vector<MarkId> ids = chosen(); !ids.empty()) {
        letGo();
        doors_.remove(ids);
    }
}

void MarkHand::add(Marks marks) {
    if (marks.empty()) {
        return;
    }
    const auto isThere = [all = doors_.marks()](Mark mark) {
        return std::ranges::any_of(all, [&](const Mark& each) {
            mark.id = each.id;
            return mark == each;
        });
    };
    while (std::ranges::any_of(marks, isThere)) {
        for (Mark& mark : marks) {
            mark = moved(std::move(mark), Apart, Apart);
        }
    }
    chosen_.clear();
    for (Mark& mark : marks) {
        mark.id = doors_.newId();
        chosen_.push_back(mark.id);
    }
    doors_.put(std::move(marks), false);
}

}  // namespace snip::marks

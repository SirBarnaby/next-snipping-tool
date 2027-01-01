#include "draw/DrawModel.h"

#include "editing/AddedPicture.h"
#include "editing/Sizes.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <ranges>
#include <utility>

namespace snip::draw {
namespace {

using marks::Mark;
using marks::Marks;

constexpr std::int32_t SmallestScale = 5;
constexpr std::int32_t LongestMark = 10'000;

std::int32_t number(std::uint32_t value) noexcept { return static_cast<std::int32_t>(value); }

bool isStep(const Mark& mark) noexcept { return std::holds_alternative<marks::Step>(mark.what); }
bool isLine(const Mark& mark) noexcept {
    const auto* const shape = std::get_if<marks::Shape>(&mark.what);
    return shape && marks::isStraight(*shape);
}

// Whether it draws in a color. What changes the picture under it has none.
bool drawsInColor(std::optional<marks::Tool> tool) noexcept {
    using enum marks::Tool;
    return tool && *tool != Choose && *tool != Blur && *tool != Dim && *tool != Photo;
}

}  // namespace

DrawModel::DrawModel(Extent picture, bool isChanged, Doors doors)
    : doors_(std::move(doors)), drawing_(picture, isChanged), hand_(handDoors()), looks_(hand_), chance_(doors_.chance()), cropFrame_(sheet().framing.crop) {}

marks::MarkHand::Doors DrawModel::handDoors() {
    return {.picture = [this] { return crop(); },
            .marks = [this] { return sheet().marks; },
            .put =
                [this](Marks marks, bool isNudge) {
                    for (Mark& mark : marks) {
                        if (auto* const shape = std::get_if<marks::Shape>(&mark.what); shape && marks::isBlur(mark) && shape->chance == 0) {
                            shape->chance = std::exchange(chance_, doors_.chance());
                        }
                    }
                    change([&](Sheet& sheet) { put(sheet, marks); }, isNudge ? std::optional(Setting::MarkPlace) : std::nullopt);
                },
            .remove = [this](const std::vector<MarkId>& ids) { change([&](Sheet& sheet) { remove(sheet, ids); }); },
            .newId = [this] { return drawing_.newId(); },
            .measured = [this](Mark mark) { return doors_.measured(std::move(mark)); },
            .isHidden = [this](MarkId id, double x, double y) { return isCovered(sheet(), id, x, y); }};
}

void DrawModel::change(const std::function<void(Sheet&)>& edit, std::optional<Setting> again) {
    applyCrop();
    drawing_.change(edit, again ? std::optional(Drawing::Series{.setting = again, .ids = hand_.chosen()}) : std::nullopt);
    cropFrame_ = sheet().framing.crop;
}

const Mark* DrawModel::chosenOne() const {
    const std::vector<MarkId> chosen = hand_.chosen();
    return chosen.size() == 1 && !hand_.writing() ? &*std::ranges::find(sheet().marks, chosen.front(), &Mark::id) : nullptr;
}

// ---- Commands ----

CommandLook DrawModel::look(Command command) const {
    const editing::ToolNames names = namesOf(command);
    CommandLook look{.words = std::wstring(text(names.words)), .name = std::wstring(text(names.name)), .isOn = isOn(command), .isChecked = false};
    if (command == Command::UseLook && look.isOn) {
        look.words = look.name = text(useLookFor(marks::toolOf(*chosenOne())));
    }
    return look;
}

bool DrawModel::isOn(Command command) const {
    const Marks chosen = hand_.chosenMarks();
    switch (command) {
        case Command::Undo: return drawing_.canUndo() || hasCropToApply();
        case Command::Redo: return drawing_.canRedo() && !hasCropToApply();
        case Command::Duplicate:
        case Command::Delete: return !chosen.empty();
        case Command::ToFront:
        case Command::ToBack: return std::ranges::any_of(chosen, [](const Mark& mark) { return !marks::isDim(mark); });
        case Command::UseLook: return chosenOne() && drawsInColor(marks::toolOf(*chosenOne()));
        case Command::ChooseAll: return !sheet().marks.empty();
        case Command::ApplyCrop: return hasCropToApply();
        case Command::CancelCrop: return tool_ == Tool::Crop;
        default: return true;
    }
}

void DrawModel::run(Command command) {
    if (!isOn(command)) {
        return;
    }
    const std::vector<MarkId> chosen = hand_.chosen();
    switch (command) {
        case Command::Undo: goBack(false); break;
        case Command::Redo: goBack(true); break;
        case Command::Duplicate: hand_.add(hand_.chosenMarks()); break;
        case Command::Delete: hand_.removeChosen(); break;
        case Command::ToFront:
        case Command::ToBack:
            change([&](Sheet& sheet) { reorder(sheet, chosen, command == Command::ToFront); });
            break;
        case Command::UseLook: hand_.setStyle(marks::toolOf(*chosenOne()), chosenOne()->style); break;
        case Command::ChooseAll:
            choose(Tool::Select);
            hand_.choose(marks::idsOf(sheet().marks));
            break;
        case Command::Rotate:
            hand_.release(false);
            applyCrop();
            drawing_.rotate();
            cropFrame_ = sheet().framing.crop;
            break;
        case Command::ApplyCrop: applyCrop(); break;
        case Command::CancelCrop:
            cropFrame_ = sheet().framing.crop;
            choose(Tool::Select);
            break;
        default: break;  // up to the window
    }
}

// What is only begun goes first.
void DrawModel::goBack(bool isForward) {
    hand_.release(false);
    if (!hasCropToApply()) {
        isForward ? drawing_.redo() : drawing_.undo();
    }
    cropFrame_ = sheet().framing.crop;
}

// ---- Settings ----

std::optional<std::int32_t> DrawModel::value(Setting setting) const {
    const Sheet& now = sheet();
    const Extent size = finishedSize(now);
    switch (setting) {
        case Setting::Width: return number(size.width);
        case Setting::Height: return number(size.height);
        case Setting::Scale: return number(now.framing.percent());
        case Setting::BorderWidth: return now.border.width;
        case Setting::BorderColor: return number(now.border.color);
        case Setting::CropLeft:
        case Setting::CropTop:
        case Setting::CropWidth:
        case Setting::CropHeight: return editing::cropValue(cropFrame_, setting);
        case Setting::Color:
            if (tool_ == Tool::PickColor && hand_.chosen().empty()) {
                return number(hand_.style(drewLast_).color);
            }
            break;
        default: break;
    }
    if (editing::MarkLooks::isMine(setting)) {
        return looks_.value(setting);
    }
    const Mark* const one = chosenOne();
    if (!one) {
        return std::nullopt;
    }
    const Rect frame = marks::frameOf(*one);
    switch (setting) {
        case Setting::MarkLeft: return frame.left - crop().left;
        case Setting::MarkTop: return frame.top - crop().top;
        case Setting::MarkWidth: return frame.width();
        case Setting::MarkHeight: return frame.height();
        default: return std::nullopt;
    }
}

Limits DrawModel::limits(Setting setting) const {
    const editing::Framing& framing = sheet().framing;
    const std::int32_t around = 2 * sheet().border.width;
    const Mark* const one = chosenOne();
    const Rect frame = one ? marks::frameOf(*one) : Rect{};
    const std::int32_t least = one && isLine(*one) ? 0 : 1;
    switch (setting) {
        case Setting::Width: return {1 + around, number(editing::Framing::longestFor(framing.crop.width())) + around};
        case Setting::Height: return {1 + around, number(editing::Framing::longestFor(framing.crop.height())) + around};
        case Setting::Scale: return {SmallestScale, number(editing::Framing::LargestPercent)};
        case Setting::BorderWidth: return {0, Border::Widest};
        case Setting::BorderColor: return {0, 0xFFFFFF};
        case Setting::CropLeft:
        case Setting::CropTop:
        case Setting::CropWidth:
        case Setting::CropHeight: return editing::cropLimits(cropFrame_, drawing_.picture(), setting);
        // So that some of it stays in the picture.
        case Setting::MarkLeft: return {1 - std::max(frame.width(), 1), crop().width() - 1};
        case Setting::MarkTop: return {1 - std::max(frame.height(), 1), crop().height() - 1};
        case Setting::MarkWidth:
        case Setting::MarkHeight: return {least, LongestMark};
        default: return editing::MarkLooks::limits(setting);
    }
}

bool DrawModel::isOn(Setting setting) const {
    const Mark* const one = chosenOne();
    switch (setting) {
        case Setting::Width:
        case Setting::Height:
        case Setting::Scale:
        case Setting::BorderWidth: return true;
        case Setting::BorderColor: return sheet().border.width > 0;
        case Setting::CropLeft:
        case Setting::CropTop:
        case Setting::CropWidth:
        case Setting::CropHeight: return tool_ == Tool::Crop;
        case Setting::MarkLeft:
        case Setting::MarkTop: return one != nullptr;
        case Setting::MarkWidth: return one && !isStep(*one);
        case Setting::MarkHeight: return one && !isStep(*one) && !std::holds_alternative<marks::Words>(one->what);
        case Setting::Color: return tool_ == Tool::PickColor || looks_.isOn(setting);
        default: return looks_.isOn(setting);
    }
}

void DrawModel::set(Setting setting, std::int32_t wanted) {
    if (!isOn(setting)) {
        return;
    }
    const auto [least, most] = limits(setting);
    const std::int32_t next = std::clamp(wanted, least, most);
    switch (setting) {
        case Setting::Width:
        case Setting::Height:
        case Setting::Scale:
            change(
                [&](Sheet& sheet) {
                    const std::int32_t around = setting == Setting::Scale ? 0 : 2 * sheet.border.width;
                    editing::setSize(sheet.framing, setting, next - around, true);
                },
                setting);
            return;
        case Setting::BorderWidth: change([next](Sheet& sheet) { sheet.border.width = next; }, setting); return;
        case Setting::BorderColor: change([next](Sheet& sheet) { sheet.border.color = static_cast<std::uint32_t>(next); }, setting); return;
        case Setting::CropLeft:
        case Setting::CropTop:
        case Setting::CropWidth:
        case Setting::CropHeight: cropFrame_ = editing::cropWith(cropFrame_, setting, next); return;
        case Setting::MarkLeft:
        case Setting::MarkTop:
        case Setting::MarkWidth:
        case Setting::MarkHeight: setPlace(setting, next); return;
        default: break;
    }
    if (setting == Setting::Color && tool_ == Tool::PickColor && hand_.chosen().empty()) {
        marks::Style style = hand_.style(drewLast_);
        style.color = static_cast<std::uint32_t>(next);
        hand_.setStyle(drewLast_, style);
        return;
    }
    if (Marks marks = looks_.set(setting, next); !marks.empty()) {
        std::ranges::transform(marks, marks.begin(), doors_.measured);
        change([&](Sheet& sheet) { put(sheet, marks); }, setting);
    }
}

void DrawModel::nudge(Setting setting, std::int32_t by) { set(setting, value(setting).value_or(limits(setting).least) + by); }

void DrawModel::setPlace(Setting setting, std::int32_t next) {
    const Mark& one = *chosenOne();
    const Rect frame = marks::frameOf(one);
    Mark mark;
    switch (setting) {
        case Setting::MarkLeft: mark = marks::moved(one, next + crop().left - frame.left, 0); break;
        case Setting::MarkTop: mark = marks::moved(one, 0, next + crop().top - frame.top); break;
        case Setting::MarkWidth: mark = marks::sized(one, next, frame.height()); break;
        default: mark = marks::sized(one, frame.width(), next); break;
    }
    mark = doors_.measured(std::move(mark));
    change([&](Sheet& sheet) { put(sheet, {mark}); }, setting);
}

// ---- Tools ----

CommandLook DrawModel::look(Tool tool) const {
    const editing::ToolNames names = editing::namesOf(tool);
    return {.words = std::wstring(text(names.words)),
            .name = std::wstring(text(names.name)),
            .isOn = true,
            .isChecked = tool == Tool::Ruler ? hasRuler() : tool == tool_};
}

void DrawModel::choose(Tool tool) {
    if (tool == Tool::Ruler) {
        hasRuler_ = !hasRuler();
        if (!isPen(tool_)) {
            choose(Tool::Pen);
        }
        return;
    }
    if (tool == tool_) {
        return;
    }
    hand_.release(false);
    settle();
    applyCrop();
    before_ = tool_;
    tool_ = tool;
    const std::optional<marks::Tool> same = editing::handTool(tool);
    drewLast_ = drawsInColor(same) ? *same : drewLast_;
    hand_.use(same.value_or(marks::Tool::Choose));
    // To look around, or for a color of theirs. Everything else is about something new.
    if (!same && tool != Tool::Hand && tool != Tool::Zoom && tool != Tool::PickColor) {
        hand_.letGo();
    }
    cropFrame_ = sheet().framing.crop;
}

void DrawModel::pickColor(std::uint32_t color) {
    if (tool_ != Tool::PickColor) {
        return;
    }
    const std::vector<MarkId> chosen = hand_.chosen();
    choose(!chosen.empty() || drawsInColor(editing::handTool(before_)) ? before_ : editing::toolOf(drewLast_));
    if (!chosen.empty()) {
        hand_.choose(chosen);
    }
    set(Setting::Color, number(color));
    settle();
}

// ---- Marks ----

void DrawModel::pressMarks(const marks::InkSpot& at, double pixel, double reach, bool extends) {
    settle();
    hand_.press(at, pixel, reach, extends);
}

void DrawModel::chooseMarkAt(double x, double y, double reach) {
    settle();
    hand_.chooseAt(x, y, reach);
}

bool DrawModel::chooseNextMark(bool isForward) {
    settle();
    return hand_.chooseNext(isForward);
}

void DrawModel::addPicture(Image picture) {
    choose(Tool::Select);
    hand_.add({editing::addedPicture(std::move(picture), crop())});
}

void DrawModel::addLines(Marks lines) {
    std::erase_if(lines, [this](const Mark& line) { return marks::touchedBy(line).intersected(crop()).empty(); });
    if (lines.empty()) {
        return;
    }
    std::ranges::for_each(lines, [this](Mark& line) { line.id = drawing_.newId(); });
    change([&](Sheet& sheet) { put(sheet, lines); });
}

Marks DrawModel::painted() const {
    Sheet shown = sheet();
    Marks dragged;
    std::vector<MarkId> away;
    for (const Mark& mark : hand_.held()) {
        if (!isPainted(mark)) {
            away.push_back(mark.id);
            continue;
        }
        dragged.push_back(mark);
        auto& shape = std::get<marks::Shape>(dragged.back().what);
        shape.chance = shape.chance == 0 && marks::isBlur(mark) ? chance_ : shape.chance;
    }
    if (hand_.writing()) {
        away.push_back(hand_.writing()->id);
    }
    remove(shown, away);
    put(shown, dragged);
    return shown.marks;
}

// ---- The eraser ----

void DrawModel::rub(double x, double y, double reach, bool isPress, Rubs what) {
    const editing::Spot from = isPress ? editing::Spot{x, y} : rubbedAt_;
    rubbedAt_ = {x, y};
    if (isPress) {
        settle();
        erased_.clear();
        isDoneErasing_ = false;
    }
    const double across = x - from.x;
    const double down = y - from.y;
    const int count = std::max(1, static_cast<int>(std::ceil(std::hypot(across, down) / reach)));
    for (int i = 1; i <= count && !isDoneErasing_; ++i) {
        isDoneErasing_ = erase(from.x + across * i / count, from.y + down * i / count, reach, isPress, what);
    }
}

bool DrawModel::erase(double x, double y, double reach, bool isPress, Rubs what) {
    for (const Mark& mark : sheet().marks | std::views::reverse) {
        if (!marks::isNear(mark, x, y, reach)) {
            continue;
        }
        const bool isEffect = isPainted(mark);
        const bool stays = marks::isBlur(mark) && what == Rubs::AllButBlurs;
        if (!stays && (isPress || !isEffect)) {
            erased_.push_back(mark.id);
            drawing_.remove(erased_, Drawing::Series{});
            return isEffect;
        }
        if (marks::isBlur(mark)) {
            return false;  // nobody can see what lies under it
        }
    }
    return false;
}

// ---- The picture ----

editing::Framing DrawModel::shownFraming() const {
    const Extent whole = drawing_.picture();
    return tool_ == Tool::Crop ? editing::Framing{.crop = {.right = whole.width, .bottom = whole.height}, .size = {}} : sheet().framing;
}

void DrawModel::dragCrop(const Area& from, CropGrip grip, int right, int down) {
    if (tool_ == Tool::Crop) {
        const Extent whole = drawing_.picture();
        cropFrame_ = recorder::asArea(draggedCrop(recorder::asRect(from), grip, right, down, {0, 0, number(whole.width), number(whole.height)}));
    }
}

void DrawModel::applyCrop() {
    if (hasCropToApply()) {
        tool_ = Tool::Select;
        drawing_.cropTo(recorder::asRect(cropFrame_));
        cropFrame_ = sheet().framing.crop;
    }
}

}  // namespace snip::draw

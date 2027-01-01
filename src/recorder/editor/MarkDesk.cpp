#include "recorder/editor/MarkDesk.h"

#include <algorithm>
#include <iterator>
#include <utility>

namespace snip::recorder::editor {
namespace {

using marks::Mark;
using marks::Marks;

}  // namespace

MarkDesk::MarkDesk(MarkPaint paint, Doors doors, marks::MarkId last)
    : paint_(std::move(paint)), doors_(std::move(doors)), last_(last), hand_(handDoors()), looks_(hand_) {}

marks::MarkHand::Doors MarkDesk::handDoors() {
    return {.picture = [this] { return asRect(doors_.clip().view.crop); },
            .marks = [this] { return shown(); },
            .put = [this](const Marks& marks, bool isNudge) { put(marks, isNudge); },
            .remove =
                [this](const std::vector<marks::MarkId>& ids) {
                    doors_.change(std::nullopt, [&](Clip& clip) { std::ranges::for_each(ids, [&](marks::MarkId id) { clip.removeMark(id); }); });
                },
            .newId = [this] { return ++last_; },
            .measured = [this](Mark mark) { return paint_.measured(std::move(mark)); }};
}

// Blur is something else here: it changes the pictures of the GIF at once.
std::optional<marks::Tool> MarkDesk::handTool(Tool tool) noexcept { return tool == Tool::Blur ? std::nullopt : editing::handTool(tool); }

void MarkDesk::use(Tool tool) {
    if (const auto same = handTool(tool)) {
        hand_.use(*same);
        return;
    }
    hand_.use(marks::Tool::Choose);
    // To look around, or for a color of theirs. Everything else is about the pictures.
    if (tool != Tool::Hand && tool != Tool::Zoom && tool != Tool::PickColor) {
        hand_.letGo();
    }
}

Marks MarkDesk::shown() const {
    Marks marks;
    for (const ClipMark& each : doors_.clip().marks) {
        if (isIn(doors_.frame().marks, each.mark.id)) {
            marks.push_back(each.mark);
        }
    }
    return marks;
}

ClipMark MarkDesk::painted(Mark mark) const {
    auto picture = paint_.picture(mark);
    return {.mark = std::move(mark), .picture = std::move(picture)};
}

void MarkDesk::put(const Marks& marks, bool isNudge) {
    std::vector<ClipMark> ready;
    std::ranges::transform(marks, std::back_inserter(ready), [this](const Mark& mark) { return painted(mark); });
    const std::vector<FrameRange> frames = doors_.meant();
    doors_.change(isNudge ? std::optional(Setting::MarkPlace) : std::nullopt, [&](Clip& clip) {
        for (ClipMark& mark : ready) {
            const bool isThere = std::ranges::any_of(clip.marks, [&](const ClipMark& each) { return each.mark.id == mark.mark.id; });
            isThere ? clip.changeMark(std::move(mark)) : clip.addMark(std::move(mark), frames);
        }
    });
}

// ---- Settings ----

void MarkDesk::set(Setting setting, std::int32_t value) {
    const Marks changed = looks_.set(setting, value);
    if (changed.empty()) {
        return;
    }
    std::vector<ClipMark> ready;
    std::ranges::transform(changed, std::back_inserter(ready), [&](const Mark& mark) { return painted(paint_.measured(mark)); });
    doors_.change(setting, [&](Clip& clip) { std::ranges::for_each(ready, [&](ClipMark& mark) { clip.changeMark(std::move(mark)); }); });
}

// ---- Commands ----

bool MarkDesk::isMine(Command command) noexcept {
    switch (command) {
        case Command::CutMarks:
        case Command::CopyMarks:
        case Command::PasteMarks:
        case Command::DuplicateMarks:
        case Command::DeleteMarks:
        case Command::ToFront:
        case Command::ToBack:
        case Command::ShowInAll:
        case Command::ShowInChosen: return true;
        default: return false;
    }
}

bool MarkDesk::isOn(Command command) const {
    switch (command) {
        case Command::PasteMarks: return !copied_.empty() && canPaint();
        case Command::ShowInAll:
        case Command::ShowInChosen: return hasChosen() && doors_.clip().frames.size() > 1;
        default: return hasChosen();
    }
}

bool MarkDesk::isChecked(Command command) const {
    const std::vector<marks::MarkId> chosen = hand_.chosen();
    const auto areOn = [&](const std::vector<FrameRange>& frames) {
        return !chosen.empty() && std::ranges::all_of(chosen, [&](marks::MarkId id) { return doors_.clip().framesWith(id) == frames; });
    };
    switch (command) {
        case Command::ShowInAll: return areOn({{.first = 0, .count = doors_.clip().frames.size()}});
        case Command::ShowInChosen: return areOn(doors_.chosen()) && !isChecked(Command::ShowInAll);
        default: return false;
    }
}

void MarkDesk::run(Command command) {
    const auto showOn = [this](const std::vector<FrameRange>& frames) {
        doors_.change(std::nullopt, [this, &frames, ids = hand_.chosen()](Clip& clip) {
            std::ranges::for_each(ids, [&](marks::MarkId id) { clip.showMark(id, frames); });
        });
    };
    switch (command) {
        case Command::CutMarks:
            copied_ = hand_.chosenMarks();
            hand_.removeChosen();
            break;
        case Command::CopyMarks: copied_ = hand_.chosenMarks(); break;
        case Command::PasteMarks: hand_.add(copied_); break;
        case Command::DuplicateMarks: hand_.add(hand_.chosenMarks()); break;
        case Command::DeleteMarks: hand_.removeChosen(); break;
        case Command::ToFront: reorder(true); break;
        case Command::ToBack: reorder(false); break;
        case Command::ShowInAll: showOn({{.first = 0, .count = doors_.clip().frames.size()}}); break;
        case Command::ShowInChosen: showOn(doors_.chosen()); break;
        default: break;
    }
}

// Among each other they stay as they are.
void MarkDesk::reorder(bool toFront) {
    std::vector<marks::MarkId> ids = hand_.chosen();
    if (!toFront) {
        std::ranges::reverse(ids);
    }
    doors_.change(std::nullopt, [&](Clip& clip) {
        for (const marks::MarkId id : ids) {
            toFront ? clip.bringToFront(id) : clip.sendToBack(id);
        }
    });
}

}  // namespace snip::recorder::editor

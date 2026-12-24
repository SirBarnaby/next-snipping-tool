#include "recorder/editor/EditorModel.h"

#include "recorder/gif/GifFormat.h"
#include "text/Text.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <string_view>
#include <utility>

namespace snip::recorder::editor {
namespace {

struct Names {
    Text words;
    Text name;
};

Names namesOf(Command command, bool isPlaying) {
    switch (command) {
        case Command::Undo: return {Text::Undo, Text::Undo};
        case Command::Redo: return {Text::Redo, Text::Redo};
        case Command::Delete: return {Text::DeleteFrameOne, Text::DeleteFrameOne};
        case Command::Crop: return {Text::Crop, Text::Crop};
        case Command::Resize: return {Text::Resize, Text::Resize};
        case Command::Freeze: return {Text::Freeze, Text::FreezePart};
        case Command::Blur: return {Text::BlurTool, Text::BlurPart};
        case Command::ShowPointer: return {Text::ShowPointer, Text::ShowPointer};
        case Command::ShowChanges: return {Text::ShowChanges, Text::ShowChanges};
        case Command::DeleteEveryOther: return {Text::DeleteEveryOther, Text::DeleteEveryOther};
        case Command::Speed: return {Text::Speed, Text::Speed};
        case Command::PlayBackAndForth: return {Text::BackAndForth, Text::BackAndForth};
        case Command::Copy: return {Text::Copy, Text::Copy};
        case Command::Save: return {Text::Save, Text::Save};
        case Command::PreviousFrame: return {Text::PreviousFrame, Text::PreviousFrame};
        case Command::Play: return isPlaying ? Names{Text::Pause, Text::Pause} : Names{Text::Play, Text::Play};
        case Command::NextFrame: return {Text::NextFrame, Text::NextFrame};
        case Command::Done: return {Text::Done, Text::Done};
        case Command::Cancel: break;
    }
    return {Text::Cancel, Text::Cancel};
}

}  // namespace

EditorModel::EditorModel(const Clip& recorded, const std::optional<Clip>& edited)
    : history_(recorded), saved_(edited.value_or(recorded)) {
    history_.change(saved_);
}

CommandLook EditorModel::look(Command command) const {
    const Names names = namesOf(command, isPlaying());
    CommandLook look{.words = std::wstring(text(names.words)),
                     .name = std::wstring(text(names.name)),
                     .isOn = isOn(command),
                     .isChecked = isChecked(command)};
    if (command == Command::Delete) {
        look.words = look.name = countedText(selectedCount(), Text::DeleteFrameOne, Text::DeleteFrameOther);
    }
    return look;
}

bool EditorModel::isOn(Command command) const {
    const bool usual = mode_ == Mode::Usual;
    const std::size_t frames = clip().frames.size();
    switch (command) {
        case Command::Undo: return usual ? history_.canUndo() : strokes_ > 0;
        case Command::Redo: return usual ? history_.canRedo() : strokesUndone_ > 0;
        case Command::Delete: return usual && selectedCount() < frames;
        case Command::Crop:
        case Command::Blur:
        case Command::Resize: return usual;
        case Command::Freeze: return usual && frames > 1;
        case Command::ShowPointer:
            return usual && std::ranges::any_of(clip().frames, [](const ClipFrame& frame) {
                       return frame.pointer.shape != nullptr;
                   });
        case Command::ShowChanges: return mode_ != Mode::Cropping && frames > 1;
        case Command::DeleteEveryOther:
        case Command::Speed: return usual && frames > 1;
        case Command::PlayBackAndForth: return usual && frames > 2;  // two are the same both ways
        case Command::Copy:
        case Command::Save: return mode_ != Mode::Cropping;
        case Command::PreviousFrame: return choice_.current > 0;
        case Command::Play: return !isPainting() && frames > 1;
        case Command::NextFrame: return choice_.current + 1 < frames;
        case Command::Done:
        case Command::Cancel: break;
    }
    return !usual;
}

bool EditorModel::isChecked(Command command) const {
    switch (command) {
        // One that can't be used now isn't on either, or it would look as if it did something.
        case Command::ShowPointer: return clip().view.showsPointer && isOn(command);
        case Command::ShowChanges: return showsChanges_ && isOn(command);
        case Command::PlayBackAndForth: return clip().playsBackAndForth && isOn(command);
        case Command::Crop: return mode_ == Mode::Cropping;
        case Command::Freeze: return mode_ == Mode::Freezing;
        case Command::Blur: return mode_ == Mode::Blurring;
        default: return false;
    }
}

void EditorModel::run(Command command, Time now) {
    if (!isOn(command)) {
        return;
    }
    switch (command) {
        case Command::Undo:
            leaveOff();
            history_.undo();
            if (isPainting()) {
                --strokes_;
                ++strokesUndone_;
                choice_ = choices_[strokes_].first;
            }
            keepSelectionInside();
            break;
        case Command::Redo:
            leaveOff();
            history_.redo();
            if (isPainting()) {
                choice_ = choices_[strokes_].second;
                ++strokes_;
                --strokesUndone_;
            }
            keepSelectionInside();
            break;
        case Command::Delete: {
            const std::size_t first = choice_.selection.front().first;
            change([this](Clip& clip) {
                for (std::size_t i = choice_.selection.size(); i-- > 0;) {  // the last ones first, so the places stay right
                    clip.remove(choice_.selection[i]);
                }
            });
            select(first);
            break;
        }
        case Command::Crop:
            cropFrame_ = clip().view.crop;
            beginMode(Mode::Cropping);
            break;
        case Command::Freeze:
            beginMode(Mode::Freezing);
            break;
        case Command::Blur:
            beginMode(Mode::Blurring);
            break;
        case Command::ShowPointer:
            change([](Clip& clip) { clip.view.showsPointer = !clip.view.showsPointer; });
            break;
        case Command::ShowChanges:
            showsChanges_ = !showsChanges_;
            // Everything in the first frame is new, so whoever turns it on there would see nothing.
            if (showsChanges_ && !isPlaying() && choice_.selection == std::vector{FrameRange{}}) {
                select(1);
            }
            break;
        case Command::DeleteEveryOther: {
            const std::size_t stays = choice_.current / 2;
            change([](Clip& clip) { clip.removeEveryOther(); });
            select(stays);
            break;
        }
        case Command::PlayBackAndForth:
            change([](Clip& clip) { clip.playsBackAndForth = !clip.playsBackAndForth; });
            break;
        case Command::PreviousFrame:
            step(-1);
            break;
        case Command::NextFrame:
            step(1);
            break;
        case Command::Play:
            isNudging_ = false;
            if (isPlaying()) {
                player_.stop();
            } else {
                select(choice_.current);  // while it plays only the one that shows is chosen
                player_.start(clip(), choice_.current, now);
            }
            break;
        case Command::Done:
            endMode(true);
            break;
        case Command::Cancel:
            endMode(false);
            break;
        case Command::Resize:  // these two need to know how much
        case Command::Speed:
        case Command::Copy:
        case Command::Save:
            break;
    }
}

void EditorModel::resize(std::uint32_t percent) {
    if (isOn(Command::Resize) && std::ranges::find(Percents, percent) != Percents.end()) {
        change([percent](Clip& clip) { clip.view.percent = percent; });
    }
}

void EditorModel::changeSpeed(std::uint32_t percent) {
    if (!isOn(Command::Speed) || std::ranges::find(Speeds, percent) == Speeds.end()) {
        return;
    }
    std::vector<std::size_t> stayed;
    change([&](Clip& clip) { stayed = clip.changeSpeed(percent); });
    // The frame that shows, or the one that took its time.
    const auto after = std::ranges::upper_bound(stayed, choice_.current);
    select(static_cast<std::size_t>(after - stayed.begin()) - 1);
}

// Playing and a drag that isn't finished end with every edit, because the frames may be others
// after it.
void EditorModel::leaveOff() noexcept {
    isNudging_ = false;
    player_.stop();
    trim_.reset();
    stroke_.reset();
    hidesFrom_.reset();
}

template <typename Edit>
void EditorModel::change(const Edit& edit) {
    leaveOff();
    Clip next = clip();
    edit(next);
    history_.change(std::move(next));
    keepSelectionInside();
}

std::size_t EditorModel::selectedCount() const noexcept {
    std::size_t count = 0;
    for (const FrameRange& range : choice_.selection) {
        count += range.count;
    }
    return count;
}

void EditorModel::select(std::size_t frame, bool extends) {
    isNudging_ = false;
    player_.stop();
    choice_.current = std::min(frame, clip().frames.size() - 1);
    if (!extends) {
        choice_.anchor = choice_.current;
    }
    const auto [first, last] = std::minmax(choice_.current, choice_.anchor);
    choice_.selection = {{.first = first, .count = last - first + 1}};
    choice_.isForAll = first == last;
}

void EditorModel::choose(std::vector<FrameRange> frames, std::size_t current) {
    select(current);
    std::ranges::sort(frames, {}, &FrameRange::first);
    std::vector<FrameRange> chosen;
    for (const FrameRange& range : frames) {
        const std::size_t end = std::min(range.first + range.count, clip().frames.size());
        if (range.first >= end) {
            continue;
        }
        if (chosen.empty() || range.first > chosen.back().first + chosen.back().count) {
            chosen.push_back({.first = range.first, .count = end - range.first});
        } else {
            chosen.back().count = std::max(chosen.back().count, end - chosen.back().first);
        }
    }
    if (!chosen.empty()) {
        choice_.selection = std::move(chosen);
        choice_.isForAll = selectedCount() == 1;
    }
}

void EditorModel::selectAll() {
    select(0);
    select(clip().frames.size() - 1, true);
}

void EditorModel::step(std::ptrdiff_t by) { select(choice_.current + static_cast<std::size_t>(by)); }

void EditorModel::keepSelectionInside() noexcept {
    const std::size_t count = clip().frames.size();
    choice_.current = std::min(choice_.current, count - 1);
    choice_.anchor = std::min(choice_.anchor, count - 1);
    std::erase_if(choice_.selection, [count](const FrameRange& range) { return range.first >= count; });
    if (choice_.selection.empty()) {
        choice_.selection = {{.first = choice_.current}};
    }
    FrameRange& last = choice_.selection.back();
    last.count = std::min(last.count, count - last.first);
}

std::optional<Hundredths> EditorModel::delay() const {
    const auto& frames = clip().frames;
    const Hundredths first = frames[choice_.selection.front().first].delay;
    const bool isSame = std::ranges::all_of(choice_.selection, [&](const FrameRange& range) {
        const auto begin = frames.begin() + static_cast<std::ptrdiff_t>(range.first);
        return std::all_of(begin, begin + static_cast<std::ptrdiff_t>(range.count),
                           [first](const ClipFrame& frame) { return frame.delay == first; });
    });
    return isSame ? std::optional(first) : std::nullopt;
}

void EditorModel::setDelay(Hundredths delay) {
    if (mode_ == Mode::Usual) {
        change([&](Clip& clip) { setDelayIn(clip, delay); });
    }
}

void EditorModel::nudgeDelay(Hundredths by) {
    if (mode_ != Mode::Usual) {
        return;
    }
    const Hundredths wanted = delay().value_or(clip().frames[choice_.current].delay) + by;
    if (isNudging_) {
        leaveOff();
        Clip next = clip();
        setDelayIn(next, wanted);
        isNudging_ = history_.amend(std::move(next));
    } else {
        const Clip before = clip();
        setDelay(wanted);
        isNudging_ = clip() != before;
    }
}

void EditorModel::setDelayIn(Clip& clip, Hundredths delay) const {
    const Hundredths possible = std::clamp(delay, ShortestDelay, gif::LongestDelay);
    for (const FrameRange& range : choice_.selection) {
        clip.setDelay(range, possible);
    }
}

std::optional<EditorModel::Time> EditorModel::play(Time now) {
    if (!isPlaying()) {
        return std::nullopt;
    }
    choice_.current = choice_.anchor = player_.frameAt(now);
    choice_.selection = {{.first = choice_.current}};
    return player_.nextFrame();
}

void EditorModel::dragTrim(TrimEnd end, std::size_t frame) {
    if (mode_ != Mode::Usual) {
        return;
    }
    player_.stop();
    const FrameRange now = kept();
    std::size_t first = now.first;
    std::size_t last = now.first + now.count - 1;
    if (end == TrimEnd::Start) {
        first = std::min(frame, last);
    } else {
        last = std::clamp(frame, first, clip().frames.size() - 1);
    }
    trim_ = {.first = first, .count = last - first + 1};
    select(end == TrimEnd::Start ? first : last);  // what the end will look like
}

void EditorModel::endTrim(bool counts) {
    const std::optional<FrameRange> stays = std::exchange(trim_, std::nullopt);
    if (stays && counts) {
        const std::size_t shown = choice_.current - stays->first;
        change([&](Clip& clip) { clip.trimTo(*stays); });
        select(shown);
    }
}

FrameRange EditorModel::kept() const noexcept {
    return trim_.value_or(FrameRange{.first = 0, .count = clip().frames.size()});
}

void EditorModel::setCropFrame(const Area& frame) {
    const Area inside = overlap(frame, clip().store->area());
    if (mode_ == Mode::Cropping && !inside.empty()) {
        cropFrame_ = inside;
    }
}

void EditorModel::dragCrop(const Area& from, CropGrip grip, int right, int down) {
    setCropFrame(asArea(draggedCrop(asRect(from), grip, right, down, asRect(clip().store->area()))));
}

void EditorModel::setBrushSize(int size) noexcept { brushSize_ = std::clamp(size, SmallestBrush, LargestBrush); }

void EditorModel::beginStroke(Mask::Point at) {
    if (mode_ == Mode::Blurring) {
        hidesFrom_ = strokeAt_ = at;
    }
    if (mode_ == Mode::Freezing) {
        stroke_.emplace(clip().store->width(), clip().store->height());
        strokeAt_ = at;
        moveStroke(at);
    }
}

void EditorModel::moveStroke(Mask::Point to) {
    if (stroke_) {
        stroke_->paint(strokeAt_, to, brushSize_);
    }
    strokeAt_ = to;
}

std::optional<Area> EditorModel::hiding() const noexcept {
    if (!hidesFrom_) {
        return std::nullopt;
    }
    const auto [left, right] = std::minmax(hidesFrom_->x, strokeAt_.x);
    const auto [top, bottom] = std::minmax(hidesFrom_->y, strokeAt_.y);
    constexpr double Meant = 3;  // less is a hand that trembles in a click
    if (right - left < Meant && bottom - top < Meant) {
        return std::nullopt;
    }
    const auto edge = [](double place) { return static_cast<std::uint32_t>(std::max(place, 0.0)); };
    const Area place = overlap({.left = edge(std::floor(left)), .top = edge(std::floor(top)), .right = edge(std::ceil(right)), .bottom = edge(std::ceil(bottom))},
                               clip().view.crop);
    return place.empty() ? std::nullopt : std::optional(place);
}

void EditorModel::endStroke(bool counts, std::uint64_t chance) {
    const std::optional<Area> place = hiding();
    hidesFrom_.reset();
    const std::optional<Mask> painted = std::exchange(stroke_, std::nullopt);
    if (!counts || (!painted && !place)) {
        return;
    }
    const Clip before = clip();
    const Choice chosen = choice_;
    painted ? freeze(*painted) : hide(*place, chance);
    if (clip() != before) {
        choices_.resize(strokes_);
        choices_.emplace_back(chosen, choice_);
        ++strokes_;
        strokesUndone_ = 0;
    }
}

void EditorModel::freeze(const Mask& painted) {
    change([&](Clip& clip) {
        if (isForAll()) {
            clip.freezeAll(choice_.current, painted);
            return;
        }
        for (const FrameRange& range : choice_.selection) {
            clip.freeze(range, painted);
        }
    });
}

void EditorModel::hide(const Area& area, std::uint64_t chance) {
    const std::vector<FrameRange> all{{.first = 0, .count = clip().frames.size()}};
    Choice next = choice_;
    change([&](Clip& clip) {
        const auto stayed = clip.hide(isForAll() ? all : choice_.selection, choice_.current, area, chance);
        // The same frame as before, or the one that it has become a part of.
        const auto placeOf = [&stayed](std::size_t frame) {
            return static_cast<std::size_t>(std::ranges::upper_bound(stayed, frame) - stayed.begin()) - 1;
        };
        next.current = placeOf(choice_.current);
        next.anchor = placeOf(choice_.anchor);
        for (FrameRange& range : next.selection) {
            const std::size_t first = placeOf(range.first);
            range = {.first = first, .count = placeOf(range.first + range.count - 1) - first + 1};
        }
    });
    choice_ = std::move(next);
}

void EditorModel::beginMode(Mode mode) {
    leaveOff();
    mode_ = mode;
    choice_.isForAll = selectedCount() == 1;
    strokes_ = strokesUndone_ = 0;
    choices_.clear();
}

void EditorModel::endMode(bool counts) {
    const Mode ended = std::exchange(mode_, Mode::Usual);
    leaveOff();
    if (ended == Mode::Cropping && counts) {
        change([this](Clip& clip) { clip.view.crop = cropFrame_; });
    }
    if (ended != Mode::Cropping && !counts && strokes_ > 0) {
        for (; strokes_ > 0; --strokes_) {
            history_.undo();
        }
        choice_ = choices_.front().first;
    }
    strokes_ = strokesUndone_ = 0;
}

View EditorModel::shownView() const {
    View view = clip().view;
    if (mode_ == Mode::Cropping) {
        view.crop = clip().store->area();
        view.percent = 100;
    }
    return view;
}

std::optional<std::size_t> EditorModel::comparedWith() const noexcept {
    const bool compares = showsChanges_ && mode_ != Mode::Cropping && choice_.current > 0;
    return compares ? std::optional(choice_.current - 1) : std::nullopt;
}

}  // namespace snip::recorder::editor

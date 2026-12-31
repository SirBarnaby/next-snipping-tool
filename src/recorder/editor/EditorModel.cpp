#include "recorder/editor/EditorModel.h"

#include "recorder/gif/GifFormat.h"
#include "text/Text.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <numeric>
#include <utility>

namespace snip::recorder::editor {
namespace {

struct Names {
    Text words;
    Text name;
};

Names namesOf(Command command) {
    switch (command) {
        case Command::Undo: return {Text::Undo, Text::Undo};
        case Command::Redo: return {Text::Redo, Text::Redo};
        case Command::Cut: return {Text::Cut, Text::Cut};
        case Command::Copy: return {Text::Copy, Text::Copy};
        case Command::Paste: return {Text::PasteAfter, Text::PasteAfter};
        case Command::Duplicate: return {Text::Duplicate, Text::Duplicate};
        case Command::Delete: return {Text::Delete, Text::Delete};
        case Command::DeleteBefore: return {Text::DeleteBefore, Text::DeleteBefore};
        case Command::DeleteAfter: return {Text::DeleteAfter, Text::DeleteAfter};
        case Command::Reverse: return {Text::Reverse, Text::ReverseAll};
        case Command::AddReversed: return {Text::AddAllReversed, Text::AddAllReversed};
        case Command::DeleteEveryOther: return {Text::EveryOther, Text::DeleteEveryOther};
        case Command::DeleteUnchanged: return {Text::DeleteUnchanged, Text::DeleteUnchanged};
        case Command::SelectAll: return {Text::SelectAll, Text::SelectAll};
        case Command::PlayBackAndForth: return {Text::BackAndForth, Text::PlayBackAndForth};
        case Command::ShowPointer: return {Text::Pointer, Text::ShowPointer};
        case Command::ShowChanges: return {Text::Changes, Text::ShowChanges};
        case Command::KeepShape: return {Text::KeepShape, Text::KeepShape};
        case Command::Sharp: return {Text::SharpPixels, Text::SharpPixels};
        case Command::OnlyChosen: return {Text::OnlyThisFrame, Text::OnlyThisFrame};
        case Command::ResetPicture: return {Text::Reset, Text::ResetPicture};
        case Command::ApplyCrop: return {Text::Crop, Text::CropToThis};
        case Command::CancelCrop: return {Text::Cancel, Text::Cancel};
        case Command::CutMarks: return {Text::Cut, Text::Cut};
        case Command::CopyMarks: return {Text::Copy, Text::Copy};
        case Command::PasteMarks: return {Text::Paste, Text::Paste};
        case Command::DuplicateMarks: return {Text::Duplicate, Text::Duplicate};
        case Command::DeleteMarks: return {Text::Delete, Text::Delete};
        case Command::ToFront: return {Text::BringToFront, Text::BringToFront};
        case Command::ToBack: return {Text::SendToBack, Text::SendToBack};
        case Command::ShowInAll: return {Text::ShowInAllFrames, Text::ShowInAllFrames};
        case Command::ShowInChosen: return {Text::OnlyThisFrame, Text::OnlyThisFrame};
        case Command::FirstFrame: return {Text::FirstFrame, Text::FirstFrame};
        case Command::PreviousFrame: return {Text::PreviousFrame, Text::PreviousFrame};
        case Command::Play: return {Text::Play, Text::Play};
        case Command::NextFrame: return {Text::NextFrame, Text::NextFrame};
        case Command::LastFrame: return {Text::LastFrame, Text::LastFrame};
        case Command::CopyGif: return {Text::CopyGif, Text::CopyGif};
        case Command::SaveFrame: return {Text::SaveFrame, Text::SaveFrame};
        case Command::SaveAs: return {Text::SaveAs, Text::SaveAs};
        case Command::Save: break;
    }
    return {Text::Save, Text::Save};
}

Names namesOf(Tool tool) {
    switch (tool) {
        case Tool::Select: return {Text::SelectTool, Text::SelectTool};
        case Tool::Hand: return {Text::HandTool, Text::HandTool};
        case Tool::Zoom: return {Text::ZoomTool, Text::ZoomTool};
        case Tool::PickColor: return {Text::PickColorTool, Text::PickColorTool};
        case Tool::Crop: return {Text::Crop, Text::Crop};
        case Tool::Freeze: return {Text::Freeze, Text::FreezePart};
        case Tool::Blur: return {Text::BlurTool, Text::BlurPart};
        case Tool::Words: return {Text::TextTool, Text::AddText};
        case Tool::Pen: return {Text::PenTool, Text::PenTool};
        case Tool::Highlighter: return {Text::HighlighterTool, Text::HighlighterTool};
        case Tool::Line: return {Text::LineTool, Text::LineTool};
        case Tool::Arrow: return {Text::ArrowTool, Text::ArrowTool};
        case Tool::Box: return {Text::BoxTool, Text::BoxTool};
        case Tool::Ellipse: return {Text::CircleTool, Text::CircleTool};
        case Tool::Step: return {Text::NumbersTool, Text::NumbersTool};
        case Tool::Fill: break;
    }
    return {Text::FillTool, Text::FillPart};
}

std::wstring words(Text what) { return std::wstring(text(what)); }

// Where a frame is now among those that have stayed. If it hasn't, the one that took its time.
std::size_t placeAmong(const std::vector<std::size_t>& stayed, std::size_t frame) {
    return static_cast<std::size_t>(std::ranges::upper_bound(stayed, frame) - stayed.begin()) - 1;
}

std::size_t endOf(const FrameRange& range) noexcept { return range.first + range.count; }

constexpr Limits BrushLimits{.least = 4, .most = 200};
constexpr std::int32_t SmallestScale = 5;

std::int32_t number(std::uint32_t value) noexcept { return static_cast<std::int32_t>(value); }

}  // namespace

// ---- The choice ----

std::size_t EditorModel::Choice::count() const noexcept {
    return std::accumulate(selection.begin(), selection.end(), std::size_t{0},
                           [](std::size_t sum, const FrameRange& range) { return sum + range.count; });
}

void EditorModel::Choice::choose(FrameRange range) noexcept {
    current = anchor = range.first;
    selection.assign(1, range);
}

void EditorModel::Choice::follow(const std::vector<std::size_t>& stayed) noexcept {
    current = placeAmong(stayed, current);
    anchor = placeAmong(stayed, anchor);
    std::vector<FrameRange> next;
    for (const FrameRange& range : selection) {
        const std::size_t first = placeAmong(stayed, range.first);
        const std::size_t last = placeAmong(stayed, endOf(range) - 1);
        if (!next.empty() && first <= endOf(next.back())) {
            next.back().count = last - next.back().first + 1;
        } else {
            next.push_back({.first = first, .count = last - first + 1});
        }
    }
    selection = std::move(next);
}

void EditorModel::Choice::keepInside(std::size_t frames) noexcept {
    current = std::min(current, frames - 1);
    anchor = std::min(anchor, frames - 1);
    std::erase_if(selection, [frames](const FrameRange& range) { return range.first >= frames; });
    if (selection.empty()) {
        selection.assign(1, {.first = current});
    }
    FrameRange& last = selection.back();
    last.count = std::min(last.count, frames - last.first);
}

EditorModel::EditorModel(const Clip& recorded, const std::optional<Clip>& edited, MarkPaint paint)
    : history_(recorded),
      saved_(edited.value_or(recorded)),
      marks_(std::move(paint), markDoors(), std::max(recorded.lastMark(), saved_.lastMark())) {
    history_.change(saved_);
    choices_.resize(history_.count());
}

MarkDesk::Doors EditorModel::markDoors() {
    return {.clip = [this]() -> const Clip& { return clip(); },
            .frame = [this]() -> const ClipFrame& { return clip().frames[choice_.current]; },
            .meant = [this] { return isForAll() ? std::vector{all()} : selection(); },
            .chosen = [this] { return selection(); },
            .change =
                [this](std::optional<Setting> setting, const MarkDesk::Edit& edit) {
                    const auto change = [&edit](Clip& clip, Choice&) { edit(clip); };
                    setting ? adjust(*setting, change) : this->change(change);
                }};
}

// ---- Steps ----

// A drag that isn't finished ends with every edit, because the frames may be others after it.
void EditorModel::leaveOff() noexcept {
    adjusting_.reset();
    trim_.reset();
    stroke_.reset();
    hidesFrom_.reset();
    marks_.hand().release(false);
}

template <typename Edit>
void EditorModel::change(const Edit& edit, Playing playing) {
    leaveOff();
    applyCrop();
    Clip next = clip();
    Choice choice = choice_;
    edit(next, choice);
    take(std::move(next), std::move(choice), false, playing);
}

template <typename Edit>
void EditorModel::adjust(Setting setting, const Edit& edit) {
    const bool isAgain = adjusting_ == setting;
    leaveOff();
    applyCrop();
    // From how it was before, so that what one value takes away the next one can bring back.
    Clip next = isAgain ? history_.before() : clip();
    Choice choice = isAgain && next.frames.size() != clip().frames.size() ? choices_.back().first : choice_;
    edit(next, choice);
    const std::size_t steps = history_.count();
    take(std::move(next), std::move(choice), isAgain, Playing::GoesOn);
    if (isAgain ? history_.count() == steps : history_.count() > steps) {
        adjusting_ = setting;
    }
}

void EditorModel::take(Clip next, Choice choice, bool amends, Playing playing) {
    choice.keepInside(next.frames.size());
    const std::size_t steps = history_.count();
    if (amends) {
        (void)history_.amend(std::move(next));
        choices_.resize(history_.count());
        if (history_.count() == steps) {
            choices_.back().second = choice;
        }
    } else {
        history_.change(std::move(next));
        if (history_.count() > steps) {
            choices_.resize(steps);
            choices_.emplace_back(choice_, choice);
        }
    }
    choice_ = std::move(choice);
    if (playing == Playing::Ends) {
        player_.stop();
    } else if (isPlaying()) {
        player_.goOn(clip(), choice_.current);
    }
}

void EditorModel::undo() {
    leaveOff();
    player_.stop();
    if (hasCropToApply()) {
        cropFrame_ = clip().view.crop;
        return;
    }
    choice_ = choices_[history_.count() - 1].first;
    history_.undo();
    cropFrame_ = clip().view.crop;
}

void EditorModel::redo() {
    leaveOff();
    player_.stop();
    choice_ = choices_[history_.count()].second;
    history_.redo();
    cropFrame_ = clip().view.crop;
}

// ---- Commands ----

CommandLook EditorModel::look(Command command) const {
    const Names names = namesOf(command);
    CommandLook look{.words = words(names.words), .name = words(names.name), .isOn = isOn(command), .isChecked = isChecked(command)};
    const std::size_t chosen = selectedCount();
    switch (command) {
        case Command::Delete: look.name = countedText(chosen, Text::DeleteFrameOne, Text::DeleteFrameOther); break;
        case Command::ShowInChosen:
        case Command::OnlyChosen: look.words = look.name = countedText(chosen, Text::OnlyThisFrame, Text::OnlyChosenFrames); break;
        case Command::Reverse: look.name = chosen > 1 ? words(Text::ReverseChosen) : look.name; break;
        case Command::AddReversed: look.words = look.name = chosen > 1 ? words(Text::AddChosenReversed) : look.name; break;
        case Command::Play: look.words = look.name = isPlaying() ? words(Text::Pause) : look.name; break;
        default: break;
    }
    return look;
}

Command EditorModel::meant(Command command) const {
    const bool areChosen = marks_.hasChosen();
    switch (command) {
        case Command::Cut: return areChosen ? Command::CutMarks : command;
        case Command::Copy: return areChosen ? Command::CopyMarks : command;
        case Command::Paste: return marks_.pastes() ? Command::PasteMarks : command;
        case Command::Duplicate: return areChosen ? Command::DuplicateMarks : command;
        case Command::Delete: return areChosen ? Command::DeleteMarks : command;
        default: return command;
    }
}

bool EditorModel::isOn(Command command) const {
    if (MarkDesk::isMine(command)) {
        return marks_.isOn(command);
    }
    const std::size_t frames = clip().frames.size();
    switch (command) {
        case Command::Undo: return history_.canUndo() || hasCropToApply();
        case Command::Redo: return history_.canRedo() && !hasCropToApply();
        case Command::Cut:
        case Command::Delete: return selectedCount() < frames;
        case Command::Paste: return !copied_.empty();
        case Command::DeleteBefore: return choice_.selection.front().first > 0;
        case Command::DeleteAfter: return endOf(choice_.selection.back()) < frames;
        case Command::Reverse:
        case Command::AddReversed:
        case Command::DeleteEveryOther:
        case Command::DeleteUnchanged:
        case Command::SelectAll:
        case Command::ShowChanges:
        case Command::Play: return frames > 1;
        case Command::PlayBackAndForth: return frames > 2;  // two are the same both ways
        case Command::ShowPointer:
            return std::ranges::any_of(clip().frames, [](const ClipFrame& frame) { return frame.pointer.shape != nullptr; });
        case Command::OnlyChosen: return (isPainting() || marks_.hand().tool() != marks::Tool::Choose) && frames > 1;
        case Command::ResetPicture: {
            const ColorChoice& colors = clip().view.colors;
            return colors.brightness != 0 || colors.contrast != 0 || colors.saturation != 0;
        }
        case Command::ApplyCrop: return hasCropToApply();
        case Command::CancelCrop: return tool_ == Tool::Crop;
        case Command::FirstFrame:
        case Command::PreviousFrame: return choice_.current > 0;
        case Command::NextFrame:
        case Command::LastFrame: return choice_.current + 1 < frames;
        default: return true;
    }
}

bool EditorModel::isChecked(Command command) const {
    switch (command) {
        // One that can't be used now isn't on either, or it would look as if it did something.
        case Command::ShowPointer: return clip().view.showsPointer && isOn(command);
        case Command::ShowChanges: return showsChanges_ && isOn(command);
        case Command::PlayBackAndForth: return clip().playsBackAndForth && isOn(command);
        case Command::OnlyChosen: return !isForAll() && isOn(command);
        case Command::KeepShape: return keepsShape_;
        case Command::Sharp: return clip().view.isSharp;
        default: return marks_.isChecked(command);
    }
}

void EditorModel::run(Command command, Time now) {
    if (!isOn(command)) {
        return;
    }
    if (MarkDesk::isMine(command)) {
        marks_.run(command);
        return;
    }
    switch (command) {
        case Command::Undo: undo(); break;
        case Command::Redo: redo(); break;
        case Command::Cut:
        case Command::Copy:
        case Command::Paste:
        case Command::Duplicate:
        case Command::Delete:
        case Command::DeleteBefore:
        case Command::DeleteAfter:
        case Command::Reverse:
        case Command::AddReversed:
        case Command::DeleteEveryOther:
        case Command::DeleteUnchanged: editFrames(command); break;
        case Command::SelectAll: choose({all()}, choice_.current); break;
        case Command::PlayBackAndForth:
        case Command::ShowPointer:
        case Command::ShowChanges:
        case Command::KeepShape:
        case Command::Sharp:
        case Command::OnlyChosen: toggle(command); break;
        case Command::ResetPicture:
            change([](Clip& clip, Choice&) { clip.view.colors.brightness = clip.view.colors.contrast = clip.view.colors.saturation = 0; },
                   Playing::GoesOn);
            break;
        case Command::ApplyCrop: applyCrop(); break;
        case Command::CancelCrop:
            cropFrame_ = clip().view.crop;
            choose(Tool::Select);
            break;
        case Command::FirstFrame:
        case Command::PreviousFrame:
        case Command::Play:
        case Command::NextFrame:
        case Command::LastFrame: move(command, now); break;
        default: break;  // up to the window
    }
}

std::vector<FrameRange> EditorModel::severalOrAll() const { return selectedCount() > 1 ? selection() : std::vector{all()}; }

std::vector<ClipFrame> EditorModel::framesIn(const std::vector<FrameRange>& ranges) const {
    std::vector<ClipFrame> frames;
    for (const FrameRange& range : ranges) {
        const auto first = clip().frames.begin() + static_cast<std::ptrdiff_t>(range.first);
        std::copy_n(first, range.count, std::back_inserter(frames));
    }
    return frames;
}

void EditorModel::editFrames(Command command) {
    switch (command) {
        case Command::Cut:
            copied_ = framesIn(selection());
            marks_.forgetCopied();
            removeChosen();
            break;
        case Command::Copy:
            copied_ = framesIn(selection());
            marks_.forgetCopied();
            break;
        case Command::Paste: insert(endOf(selection().back()), copied_); break;
        case Command::Duplicate: insert(endOf(selection().back()), framesIn(selection())); break;
        case Command::Delete: removeChosen(); break;
        case Command::DeleteBefore:
            change([this](Clip& clip, Choice& choice) {
                const std::size_t gone = selection().front().first;
                clip.remove({.first = 0, .count = gone});
                choice.current -= std::min(choice.current, gone);
                choice.anchor -= std::min(choice.anchor, gone);
                for (FrameRange& range : choice.selection) {
                    range.first -= gone;
                }
            });
            break;
        case Command::DeleteAfter:
            change([this](Clip& clip, Choice&) { clip.trimTo({.first = 0, .count = endOf(selection().back())}); });
            break;
        case Command::Reverse:
            change([this](Clip& clip, Choice&) { clip.reverse(severalOrAll()); });
            break;
        case Command::AddReversed: {
            const std::vector<FrameRange> meant = severalOrAll();
            std::vector<ClipFrame> back = framesIn(meant);
            back.pop_back();  // it would show twice
            std::ranges::reverse(back);
            insert(endOf(meant.back()), back);
            break;
        }
        case Command::DeleteEveryOther:
            change([](Clip& clip, Choice& choice) {
                std::vector<std::size_t> stayed((clip.frames.size() + 1) / 2);
                std::ranges::generate(stayed, [next = std::size_t{0}]() mutable { return std::exchange(next, next + 2); });
                clip.removeEveryOther();
                choice.follow(stayed);
            });
            break;
        case Command::DeleteUnchanged:
            change([](Clip& clip, Choice& choice) { choice.follow(clip.removeUnchanged()); });
            break;
        default: break;
    }
}

void EditorModel::removeChosen() {
    change([this](Clip& clip, Choice& choice) {
        for (std::size_t i = selection().size(); i-- > 0;) {  // the last ones first, so the places stay right
            clip.remove(selection()[i]);
        }
        choice.choose({.first = std::min(selection().front().first, clip.frames.size() - 1)});
        isMeantFor(choice);
    });
}

// They are what is chosen then.
void EditorModel::insert(std::size_t place, const std::vector<ClipFrame>& frames) {
    change([&](Clip& clip, Choice& choice) {
        clip.insert(place, frames);
        choice.choose({.first = place, .count = frames.size()});
        isMeantFor(choice);
    });
}

void EditorModel::toggle(Command command) {
    const auto flip = [this](bool Clip::*part) { change([part](Clip& clip, Choice&) { clip.*part = !(clip.*part); }, Playing::GoesOn); };
    const auto flipView = [this](bool View::*part) { change([part](Clip& clip, Choice&) { clip.view.*part = !(clip.view.*part); }, Playing::GoesOn); };
    switch (command) {
        case Command::PlayBackAndForth: flip(&Clip::playsBackAndForth); break;
        case Command::ShowPointer: flipView(&View::showsPointer); break;
        case Command::Sharp: flipView(&View::isSharp); break;
        case Command::KeepShape: keepsShape_ = !keepsShape_; break;
        case Command::OnlyChosen:
            choice_.isForAll = !choice_.isForAll;
            (selectedCount() == 1 ? isOneForAll_ : areSeveralForAll_) = choice_.isForAll;
            break;
        case Command::ShowChanges:
            showsChanges_ = !showsChanges_;
            // Everything in the first frame is new, so whoever turns it on there would see nothing.
            if (showsChanges_ && !isPlaying() && choice_.selection == std::vector{FrameRange{}}) {
                select(1);
            }
            break;
        default: break;
    }
}

void EditorModel::move(Command command, Time now) {
    switch (command) {
        case Command::FirstFrame: select(0); break;
        case Command::PreviousFrame: select(choice_.current - 1); break;
        case Command::NextFrame: select(choice_.current + 1); break;
        case Command::LastFrame: select(clip().frames.size() - 1); break;
        case Command::Play: {
            const bool begins = !isPlaying();
            select(choice_.current);  // while it plays only the one that shows is chosen
            if (begins) {
                player_.start(clip(), choice_.current, now);
            }
            break;
        }
        default: break;
    }
}

// ---- Settings ----

std::optional<std::int32_t> EditorModel::value(Setting setting) const {
    if (isForMarks(setting)) {
        return marks_.value(setting);
    }
    const View& view = clip().view;
    const ColorChoice& colors = view.colors;
    const auto& frames = clip().frames;
    switch (setting) {
        case Setting::Delay: {
            const Hundredths first = frames[choice_.selection.front().first].delay;
            const auto chosen = framesIn(choice_.selection);
            const bool isSame = std::ranges::all_of(chosen, [first](const ClipFrame& frame) { return frame.delay == first; });
            return isSame ? std::optional(first.count()) : std::nullopt;
        }
        case Setting::Rate: return number(clip().rate());
        case Setting::Speed: return number(clip().speed);
        case Setting::Repeats: return number(clip().repeats);
        case Setting::Width: return number(view.width());
        case Setting::Height: return number(view.height());
        case Setting::Scale: return number(view.percent());
        case Setting::Colors: return static_cast<std::int32_t>(colors.mode);
        case Setting::MostColors: return number(colors.most);
        case Setting::Dithering: return static_cast<std::int32_t>(colors.dithering);
        case Setting::DitheringAmount: return number(colors.amount);
        case Setting::IgnoredChanges: return number(colors.ignored);
        case Setting::Brightness: return colors.brightness;
        case Setting::Contrast: return colors.contrast;
        case Setting::Saturation: return colors.saturation;
        case Setting::CropLeft: return number(cropFrame_.left);
        case Setting::CropTop: return number(cropFrame_.top);
        case Setting::CropWidth: return number(cropFrame_.width());
        case Setting::CropHeight: return number(cropFrame_.height());
        case Setting::Brush: return brush_;
        case Setting::Color: return number(color_);
        case Setting::KeptPicture: break;
        default: return std::nullopt;
    }
    return static_cast<std::int32_t>(isForAll() ? KeptPicture::Shown : keptPicture_);
}

Limits EditorModel::limits(Setting setting) const {
    const Area& crop = clip().view.crop;
    const Area whole = clip().store->area();
    const auto longest = [](std::uint32_t side) { return number(std::min(side * View::LargestPercent / 100, gif::LongestSide)); };
    switch (setting) {
        case Setting::Delay: return {ShortestDelay.count(), gif::LongestDelay.count()};
        case Setting::Rate: return {1, number(Clip::MostPerSecond)};
        case Setting::Speed: return {number(Clip::SlowestSpeed), number(Clip::FastestSpeed)};
        case Setting::Repeats: return {0, number(gif::MostRepeats)};
        case Setting::Width: return {1, longest(crop.width())};
        case Setting::Height: return {1, longest(crop.height())};
        case Setting::Scale: return {SmallestScale, number(View::LargestPercent)};
        case Setting::Colors: return {0, ColorModes - 1};
        case Setting::MostColors: return {number(ColorChoice::FewestColors), number(ColorChoice::MostColors)};
        case Setting::Dithering: return {0, Ditherings - 1};
        case Setting::DitheringAmount: return {0, 100};
        case Setting::IgnoredChanges: return {0, number(ColorChoice::MostIgnored)};
        case Setting::Brightness:
        case Setting::Contrast:
        case Setting::Saturation: return {-ColorChoice::MostTone, ColorChoice::MostTone};
        case Setting::CropLeft: return {0, number(whole.right - cropFrame_.width())};
        case Setting::CropTop: return {0, number(whole.bottom - cropFrame_.height())};
        case Setting::CropWidth: return {1, number(whole.right - cropFrame_.left)};
        case Setting::CropHeight: return {1, number(whole.bottom - cropFrame_.top)};
        case Setting::Brush: return BrushLimits;
        case Setting::KeptPicture: break;
        default: return MarkDesk::limits(setting);
    }
    return {static_cast<std::int32_t>(KeptPicture::Before), static_cast<std::int32_t>(KeptPicture::Shown)};
}

// Colors are for Fill too.
bool EditorModel::isForMarks(Setting setting) const { return MarkDesk::isMine(setting) && (setting != Setting::Color || marks_.isOn(setting)); }

bool EditorModel::isOn(Setting setting) const {
    if (isForMarks(setting)) {
        return marks_.isOn(setting);
    }
    const ColorChoice& colors = clip().view.colors;
    const bool isGray = colors.mode == ColorMode::Grayscale || colors.mode == ColorMode::Monochrome;
    switch (setting) {
        case Setting::Rate:
        case Setting::Speed:
        case Setting::Repeats: return clip().frames.size() > 1;
        case Setting::MostColors: return colors.mode != ColorMode::Fixed && colors.mode != ColorMode::Monochrome;
        case Setting::DitheringAmount: return colors.dithering != Dithering::None;
        case Setting::Saturation: return !isGray;
        case Setting::CropLeft:
        case Setting::CropTop:
        case Setting::CropWidth:
        case Setting::CropHeight: return tool_ == Tool::Crop;
        case Setting::KeptPicture: return !isForAll();
        case Setting::MarkPlace: return false;
        default: return true;
    }
}

void EditorModel::set(Setting setting, std::int32_t wanted) {
    if (!isOn(setting)) {
        return;
    }
    const auto [least, most] = limits(setting);
    const std::int32_t next = std::clamp(wanted, least, most);
    const auto positive = static_cast<std::uint32_t>(std::max(next, 0));
    if (isForMarks(setting)) {
        marks_.set(setting, next);
        return;
    }
    switch (setting) {
        case Setting::Delay:
            player_.stop();  // or it would be for whatever shows right now
            adjust(setting, [&](Clip& clip, Choice& choice) {
                for (const FrameRange& range : choice.selection) {
                    clip.setDelay(range, Hundredths{next});
                }
            });
            break;
        case Setting::Rate:
            adjust(setting, [&](Clip& clip, Choice& choice) { choice.follow(clip.limitRate(positive)); });
            break;
        case Setting::Speed:
            adjust(setting, [&](Clip& clip, Choice& choice) { choice.follow(clip.changeSpeed(positive)); });
            break;
        case Setting::Repeats:
            adjust(setting, [&](Clip& clip, Choice&) { clip.repeats = positive; });
            break;
        case Setting::Width:
        case Setting::Height:
        case Setting::Scale: setInView(setting, next); break;
        case Setting::CropLeft:
        case Setting::CropTop:
        case Setting::CropWidth:
        case Setting::CropHeight: setCrop(setting, next); break;
        case Setting::Brush: brush_ = next; break;
        case Setting::Color: color_ = positive; break;
        case Setting::KeptPicture: keptPicture_ = static_cast<KeptPicture>(next); break;
        default: setColors(setting, next); break;
    }
}

void EditorModel::nudge(Setting setting, std::int32_t by) {
    // Those that differ all become what the frame that shows is, or the first mark, and then a little more or less.
    const std::int32_t first = setting == Setting::Delay ? clip().frames[choice_.current].delay.count() : limits(setting).least;
    set(setting, value(setting).value_or(first) + by);
}

void EditorModel::setInView(Setting setting, std::int32_t next) {
    const auto size = static_cast<std::uint32_t>(next);
    adjust(setting, [&](Clip& clip, Choice&) {
        View& view = clip.view;
        if (setting == Setting::Scale) {
            view.scaleTo(size);
        } else if (keepsShape_) {
            view.fitTo(setting == Setting::Width ? Extent{.width = size, .height = 0} : Extent{.width = 0, .height = size});
        } else {
            view.resize({.width = setting == Setting::Width ? size : view.width(), .height = setting == Setting::Height ? size : view.height()});
        }
    });
}

void EditorModel::setColors(Setting setting, std::int32_t next) {
    const auto positive = static_cast<std::uint32_t>(std::max(next, 0));
    adjust(setting, [&](Clip& clip, Choice&) {
        ColorChoice& colors = clip.view.colors;
        switch (setting) {
            case Setting::Colors: colors.mode = static_cast<ColorMode>(next); break;
            case Setting::MostColors: colors.most = positive; break;
            case Setting::Dithering: colors.dithering = static_cast<Dithering>(next); break;
            case Setting::DitheringAmount: colors.amount = positive; break;
            case Setting::IgnoredChanges: colors.ignored = positive; break;
            case Setting::Brightness: colors.brightness = next; break;
            case Setting::Contrast: colors.contrast = next; break;
            case Setting::Saturation: colors.saturation = next; break;
            default: break;
        }
    });
}

void EditorModel::setCrop(Setting setting, std::int32_t next) {
    const auto place = static_cast<std::uint32_t>(next);
    Area& frame = cropFrame_;
    switch (setting) {
        case Setting::CropLeft: frame = {.left = place, .top = frame.top, .right = place + frame.width(), .bottom = frame.bottom}; break;
        case Setting::CropTop: frame = {.left = frame.left, .top = place, .right = frame.right, .bottom = place + frame.height()}; break;
        case Setting::CropWidth: frame.right = frame.left + place; break;
        case Setting::CropHeight: frame.bottom = frame.top + place; break;
        default: break;
    }
}

// ---- Tools ----

CommandLook EditorModel::look(Tool tool) const {
    const Names names = namesOf(tool);
    return {.words = words(names.words), .name = words(names.name), .isOn = isOn(tool), .isChecked = tool == tool_};
}

bool EditorModel::isOn(Tool tool) const noexcept {
    if (tool == Tool::Freeze) {
        return clip().frames.size() > 1;
    }
    return tool == Tool::Select || marks_.canPaint() || !MarkDesk::handTool(tool);
}

void EditorModel::choose(Tool tool) {
    if (!isOn(tool) || tool == tool_) {
        return;
    }
    leaveOff();
    applyCrop();
    before_ = tool_;
    tool_ = tool;
    marks_.use(tool);
    cropFrame_ = clip().view.crop;
    isOneForAll_ = true;
    areSeveralForAll_ = false;
    isMeantFor(choice_);
}

bool EditorModel::pickColor(Rgb color) {
    const bool isForMarks = marks_.hasChosen() || marks_.handTool(before_).value_or(marks::Tool::Choose) != marks::Tool::Choose;
    if (tool_ != Tool::PickColor || !(isForMarks || before_ == Tool::Fill)) {
        color_ = color;
        return false;
    }
    const std::vector<marks::MarkId> chosen = marks_.hand().chosen();
    choose(before_);
    marks_.hand().choose(chosen);
    set(Setting::Color, number(color));
    settle();
    return true;
}

// ---- Marks ----

void EditorModel::pressMarks(const snip::marks::InkSpot& at, double pixel, double reach, bool extends) {
    settle();
    // Whoever takes hold of something wants it to stand still. A click beside everything changes nothing.
    if (tool_ != Tool::Select || marks_.hand().gripAt(at.x, at.y, reach)) {
        player_.stop();
    }
    marks_.hand().press(at, pixel, reach, extends);
}

bool EditorModel::chooseNextMark(bool isForward) {
    settle();
    return marks_.hand().chooseNext(isForward);
}

void EditorModel::isMeantFor(Choice& choice) const noexcept { choice.isForAll = choice.count() == 1 ? isOneForAll_ : areSeveralForAll_; }

// ---- Frames ----

void EditorModel::select(std::size_t frame, bool extends) {
    settle();
    player_.stop();
    choice_.current = std::min(frame, clip().frames.size() - 1);
    if (!extends) {
        choice_.anchor = choice_.current;
    }
    const auto [first, last] = std::minmax(choice_.current, choice_.anchor);
    choice_.selection = {{.first = first, .count = last - first + 1}};
    isMeantFor(choice_);
}

void EditorModel::choose(std::vector<FrameRange> frames, std::size_t current) {
    select(current);
    std::ranges::sort(frames, {}, &FrameRange::first);
    std::vector<FrameRange> chosen;
    for (const FrameRange& range : frames) {
        const std::size_t end = std::min(endOf(range), clip().frames.size());
        if (range.first >= end) {
            continue;
        }
        if (chosen.empty() || range.first > endOf(chosen.back())) {
            chosen.push_back({.first = range.first, .count = end - range.first});
        } else {
            chosen.back().count = std::max(chosen.back().count, end - chosen.back().first);
        }
    }
    if (!chosen.empty()) {
        choice_.selection = std::move(chosen);
        isMeantFor(choice_);
    }
}

std::optional<EditorModel::Time> EditorModel::play(Time now) {
    if (!isPlaying()) {
        return std::nullopt;
    }
    choice_.choose({.first = player_.frameAt(now)});
    return player_.nextFrame();
}

void EditorModel::dragTrim(TrimEnd end, std::size_t frame) {
    const FrameRange now = kept();
    std::size_t first = now.first;
    std::size_t last = endOf(now) - 1;
    if (end == TrimEnd::Start) {
        first = std::min(frame, last);
    } else {
        last = std::clamp(frame, first, clip().frames.size() - 1);
    }
    select(end == TrimEnd::Start ? first : last);  // what the end will look like
    trim_ = {.first = first, .count = last - first + 1};
}

void EditorModel::endTrim(bool counts) {
    const std::optional<FrameRange> stays = std::exchange(trim_, std::nullopt);
    if (stays && counts) {
        change([&](Clip& clip, Choice& choice) {
            clip.trimTo(*stays);
            choice.choose({.first = choice.current - stays->first});
        });
    }
}

FrameRange EditorModel::kept() const noexcept { return trim_.value_or(all()); }

// ---- Crop ----

void EditorModel::dragCrop(const Area& from, CropGrip grip, int right, int down) {
    if (tool_ == Tool::Crop) {
        cropFrame_ = asArea(draggedCrop(asRect(from), grip, right, down, asRect(clip().store->area())));
    }
}

void EditorModel::applyCrop() {
    if (hasCropToApply()) {
        tool_ = Tool::Select;  // which also keeps change() from coming back here
        change([this](Clip& clip, Choice&) { clip.view.cropTo(cropFrame_); }, Playing::GoesOn);
    }
}

// ---- Freeze, Blur and Fill ----

void EditorModel::beginStroke(Mask::Point at) {
    if (!isPainting() || !isOn(tool_)) {
        return;
    }
    settle();
    player_.stop();
    strokeAt_ = at;
    if (tool_ == Tool::Freeze) {
        stroke_.emplace(clip().store->width(), clip().store->height());
        moveStroke(at);
    } else {
        hidesFrom_ = at;
    }
}

void EditorModel::moveStroke(Mask::Point to) {
    if (stroke_) {
        stroke_->paint(strokeAt_, to, brush_);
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
    if (counts && painted) {
        freeze(*painted);
    }
    if (counts && place) {
        hide(*place, {.chance = chance, .color = tool_ == Tool::Fill ? std::optional(color_) : std::nullopt});
    }
}

void EditorModel::freeze(const Mask& painted) {
    change([&](Clip& clip, Choice& choice) {
        if (choice.isForAll) {
            clip.freezeAll(choice.current, painted);
            return;
        }
        for (const FrameRange& range : choice.selection) {
            keptPicture_ == KeptPicture::Shown ? clip.freezeTo(choice.current, range, painted) : clip.freeze(range, painted);
        }
    });
}

void EditorModel::hide(const Area& area, const Cover& cover) {
    change([&](Clip& clip, Choice& choice) {
        choice.follow(clip.hide(choice.isForAll ? std::vector{all()} : choice.selection, choice.current, area, cover));
        copied_.clear();  // or it could come back with them
    });
}

// ---- What shows ----

View EditorModel::shownView() const {
    View view = clip().view;
    if (tool_ == Tool::Crop) {
        view.crop = clip().store->area();
        view.size.reset();
    }
    return view;
}

std::optional<std::size_t> EditorModel::comparedWith() const noexcept {
    const bool compares = showsChanges_ && tool_ != Tool::Crop && choice_.current > 0;
    return compares ? std::optional(choice_.current - 1) : std::nullopt;
}

}  // namespace snip::recorder::editor

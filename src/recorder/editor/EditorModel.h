#pragma once

#include "core/CropFrame.h"
#include "editing/Model.h"
#include "recorder/Clip.h"
#include "recorder/Color.h"
#include "recorder/EditHistory.h"
#include "recorder/Hundredths.h"
#include "recorder/Mask.h"
#include "recorder/editor/EditorTools.h"
#include "recorder/editor/MarkDesk.h"
#include "recorder/editor/Player.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace snip::recorder::editor {

enum class TrimEnd { Start, End };

// Everything the frame editor knows and does, apart from its window. For one thread at a time.
class EditorModel final : public editing::Model {
public:
    using Time = Player::Time;

    // The clip needs at least one frame. If it was edited and saved before, that is where this goes
    // on, and one step back is all that was recorded.
    explicit EditorModel(const Clip& recorded, const std::optional<Clip>& edited = std::nullopt, MarkPaint paint = {});

    [[nodiscard]] const Clip& clip() const noexcept { return history_.now(); }

    // ---- Commands ----

    [[nodiscard]] CommandLook look(Command command) const;
    // Does nothing if the command is off, or up to the window.
    void run(Command command, Time now);
    // Cut, Copy, Paste, Duplicate and Delete are about marks while some are chosen, or were copied last. Then
    // this is the command for those, and otherwise the same one. Copy is so only while Choose is the tool.
    [[nodiscard]] Command meant(Command command) const;

    // ---- Settings ----

    [[nodiscard]] std::optional<std::int32_t> value(Setting setting) const override;
    [[nodiscard]] Limits limits(Setting setting) const override;
    [[nodiscard]] bool isOn(Setting setting) const override;
    void set(Setting setting, std::int32_t value) override;
    void nudge(Setting setting, std::int32_t by) override;
    void settle() noexcept override { adjusting_.reset(); }

    // ---- Tools ----

    [[nodiscard]] Tool tool() const noexcept override { return tool_; }
    [[nodiscard]] CommandLook look(Tool tool) const override;
    void choose(Tool tool) override;
    [[nodiscard]] std::optional<Tool> shownTool() const override { return marks_.shownTool(); }
    // With PickColor. If the tool before it paints in a color, it was for that one, which is chosen again
    // then. False if it wasn't for any.
    bool pickColor(Rgb color);

    // ---- Frames ----

    [[nodiscard]] std::size_t current() const noexcept { return choice_.current; }  // the one that shows
    // In order, with a gap between any two. Never empty.
    [[nodiscard]] const std::vector<FrameRange>& selection() const noexcept { return choice_.selection; }
    [[nodiscard]] std::size_t selectedCount() const noexcept { return choice_.count(); }
    // With `extends` everything from where the selection began, as with Shift.
    void select(std::size_t frame, bool extends = false);
    // Any frames, as with Ctrl. `current` counts if there are none.
    void choose(std::vector<FrameRange> frames, std::size_t current);

    // ---- Playing ----

    [[nodiscard]] bool isPlaying() const noexcept { return player_.isPlaying(); }
    // Shows the frame that belongs to this moment. Returns when to call again, or nothing if it
    // isn't playing.
    std::optional<Time> play(Time now);

    // ---- Trim: a drag of one end of the strip, which counts when it is let go ----

    void dragTrim(TrimEnd end, std::size_t frame);
    void endTrim(bool counts);
    // What stays, while dragging and otherwise.
    [[nodiscard]] FrameRange kept() const noexcept;
    [[nodiscard]] bool isTrimming() const noexcept { return kept().count != clip().frames.size(); }

    // ---- Crop: in pixels of the recorded picture, which shows as a whole meanwhile. It counts with
    //      ApplyCrop, and with everything else that changes the clip or chooses another tool ----

    [[nodiscard]] const Area& cropFrame() const noexcept override { return cropFrame_; }
    [[nodiscard]] bool hasCropToApply() const noexcept { return tool_ == Tool::Crop && cropFrame_ != clip().view.crop; }
    void dragCrop(const Area& from, CropGrip grip, int right, int down) override;
    void applyCrop();

    // ---- Freeze, Blur and Fill: a stroke, or a place that was dragged, counts when it is let go ----

    // With one frame chosen, as when nobody has chosen any, it is for the whole GIF, unless they say
    // otherwise.
    [[nodiscard]] bool isForAll() const noexcept { return choice_.isForAll; }
    void beginStroke(Mask::Point at);
    void moveStroke(Mask::Point to);
    void endStroke(bool counts, std::uint64_t chance = 0);  // see Blur
    // What has been painted so far, or null if nobody paints.
    [[nodiscard]] const Mask* stroke() const noexcept { return stroke_ ? &*stroke_ : nullptr; }
    // What would be hidden if it were let go now. Nothing if nobody drags, or not far enough to mean it.
    [[nodiscard]] std::optional<Area> hiding() const noexcept;
    [[nodiscard]] bool isDragging() const noexcept { return stroke_ || hidesFrom_; }
    [[nodiscard]] bool isPainting() const noexcept { return tool_ == Tool::Freeze || tool_ == Tool::Blur || tool_ == Tool::Fill; }

    // ---- Marks: words, lines and shapes over the pictures. A window drives the hand by itself, apart from
    //      where other things have to end first ----

    [[nodiscard]] MarkDesk& marks() noexcept { return marks_; }
    [[nodiscard]] const MarkDesk& marks() const noexcept { return marks_; }
    [[nodiscard]] snip::marks::MarkHand& hand() noexcept override { return marks_.hand(); }
    [[nodiscard]] bool isMarking() const noexcept override { return marks_.canPaint() && MarkDesk::handTool(tool_).has_value(); }
    void pressMarks(const snip::marks::InkSpot& at, double pixel, double reach, bool extends) override;
    void chooseMarkAt(double x, double y, double reach) override;
    bool chooseNextMark(bool isForward) override;
    // A logo, say. It is the one that is chosen then, and can be dragged to where it belongs.
    void addPicture(Image picture);

    // ---- What shows ----

    [[nodiscard]] View shownView() const;
    [[nodiscard]] editing::Framing shownFraming() const override { return shownView(); }
    // The frame to compare with while changes are shown, if there is one.
    [[nodiscard]] std::optional<std::size_t> comparedWith() const noexcept;

    // ---- Saving ----

    // Whether the clip is another one than what was saved last, or recorded.
    [[nodiscard]] bool hasUnsavedChanges() const { return hasCropToApply() || clip() != saved_; }
    void markSaved(const Clip& saved) { saved_ = saved; }

private:
    struct Choice {
        std::size_t current = 0;
        std::size_t anchor = 0;  // where the selection began
        std::vector<FrameRange> selection{FrameRange{}};
        bool isForAll = true;  // stays as it was meant, also if several have become one

        [[nodiscard]] std::size_t count() const noexcept;
        void choose(FrameRange range) noexcept;
        // Only those that have stayed, as they are counted now. For one that hasn't, the one that took its time.
        void follow(const std::vector<std::size_t>& stayed) noexcept;
        void keepInside(std::size_t frames) noexcept;
    };
    enum class Playing { Ends, GoesOn };

    [[nodiscard]] bool isOn(Command command) const;
    [[nodiscard]] bool isOn(Tool tool) const noexcept;
    [[nodiscard]] bool isChecked(Command command) const;
    [[nodiscard]] bool isForMarks(Setting setting) const;
    [[nodiscard]] FrameRange all() const noexcept { return {.first = 0, .count = clip().frames.size()}; }
    // The chosen frames if there are several, and otherwise all.
    [[nodiscard]] std::vector<FrameRange> severalOrAll() const;
    [[nodiscard]] MarkDesk::Doors markDoors();
    [[nodiscard]] std::vector<ClipFrame> framesIn(const std::vector<FrameRange>& ranges) const;

    // `edit` changes a copy of the clip and of the choice, which become the next step.
    template <typename Edit>
    void change(const Edit& edit, Playing playing = Playing::Ends);
    // The same, but takes the place of the last step if that was one of this setting.
    template <typename Edit>
    void adjust(Setting setting, const Edit& edit);
    void take(Clip next, Choice choice, bool amends, Playing playing);
    void copyChosen();
    void removeChosen();
    void removeBefore();
    void addReversed();
    void insert(std::size_t place, const std::vector<ClipFrame>& frames);
    void toggleChanges();
    void togglePlaying(Time now);
    void setColors(Setting setting, std::int32_t value);
    void undo();
    void redo();
    void freeze(const Mask& painted);
    void hide(const Area& area, const Cover& cover);
    void leaveOff() noexcept;
    void isMeantFor(Choice& choice) const noexcept;

    EditHistory history_;
    // What was chosen before and after each step.
    std::vector<std::pair<Choice, Choice>> choices_;
    Clip saved_;
    Tool tool_ = Tool::Select;
    Player player_;
    Choice choice_;
    std::vector<ClipFrame> copied_;
    bool showsChanges_ = false;
    bool keepsShape_ = true;
    std::optional<FrameRange> trim_;
    std::optional<Setting> adjusting_;  // the last step was of this one

    Area cropFrame_;
    int brush_ = 40;
    KeptPicture keptPicture_ = KeptPicture::Before;
    bool isOneForAll_ = true;  // see isForAll()
    bool areSeveralForAll_ = false;
    Rgb color_ = 0;  // for Fill
    Tool before_ = Tool::Select;  // PickColor
    std::optional<Mask> stroke_;
    Mask::Point strokeAt_;
    std::optional<Mask::Point> hidesFrom_;  // to strokeAt_
    MarkDesk marks_;
};

}  // namespace snip::recorder::editor

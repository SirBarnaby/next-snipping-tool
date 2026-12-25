#pragma once

#include "core/CropFrame.h"
#include "recorder/Clip.h"
#include "recorder/EditHistory.h"
#include "recorder/Hundredths.h"
#include "recorder/Mask.h"
#include "recorder/editor/Player.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace snip::recorder::editor {

enum class Command {
    Undo,
    Redo,
    Delete,
    Crop,
    Resize,
    Freeze,
    Blur,
    ShowPointer,
    ShowChanges,
    DeleteEveryOther,
    Speed,
    PlayBackAndForth,
    Copy,
    Save,
    PreviousFrame,
    Play,
    NextFrame,
    Done,    // ends cropping, freezing or blurring
    Cancel,  // the same, but takes back what was done. Redo brings it again
};

// How a command looks at the moment.
struct CommandLook {
    std::wstring words;  // on the button, or its tooltip
    std::wstring name;   // what Narrator says
    bool isOn = false;   // if not, it can't be used now
    bool isChecked = false;
};

enum class Mode { Usual, Cropping, Freezing, Blurring };
enum class TrimEnd { Start, End };

// Everything the frame editor knows and does, apart from its window. For one thread at a time.
class EditorModel {
public:
    using Time = Player::Time;

    static constexpr std::array<std::uint32_t, 4> Percents = {100, 75, 50, 25};
    static constexpr std::array<std::uint32_t, 4> Speeds = {50, 75, 150, 200};  // in percent of now
    static constexpr int SmallestBrush = 4;
    static constexpr int LargestBrush = 200;

    // The clip needs at least one frame. If it was edited and saved before, that is where this goes
    // on, and one step back is all that was recorded.
    explicit EditorModel(const Clip& recorded, const std::optional<Clip>& edited = std::nullopt);

    [[nodiscard]] const Clip& clip() const noexcept { return history_.now(); }
    [[nodiscard]] Mode mode() const noexcept { return mode_; }

    // ---- Commands ----

    [[nodiscard]] CommandLook look(Command command) const;
    // Does nothing if the command is off. Copy and Save are up to the window.
    void run(Command command, Time now);
    void resize(std::uint32_t percent);
    void changeSpeed(std::uint32_t percent);

    // ---- Frames ----

    [[nodiscard]] std::size_t current() const noexcept { return choice_.current; }  // the one that shows
    // In order, with a gap between any two. Never empty.
    [[nodiscard]] const std::vector<FrameRange>& selection() const noexcept { return choice_.selection; }
    [[nodiscard]] std::size_t selectedCount() const noexcept;
    // With `extends` everything from where the selection began, as with Shift.
    void select(std::size_t frame, bool extends = false);
    // Any frames, as with Ctrl. `current` counts if there are none.
    void choose(std::vector<FrameRange> frames, std::size_t current);
    void selectAll();

    // How long each chosen frame shows, or nothing if they differ.
    [[nodiscard]] std::optional<Hundredths> delay() const;
    // Anything shorter or longer than a GIF can hold becomes the closest that it can.
    void setDelay(Hundredths delay);
    // A little longer or shorter than the current frame. Several of these in a row are one step.
    void nudgeDelay(Hundredths by);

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

    // ---- Crop: in pixels of the recorded picture, which shows as a whole meanwhile ----

    [[nodiscard]] const Area& cropFrame() const noexcept { return cropFrame_; }
    void setCropFrame(const Area& frame);
    void dragCrop(const Area& from, CropGrip grip, int right, int down);

    // ---- Freeze and Blur: a stroke, or a place that was dragged, counts when it is let go ----

    // With one frame chosen, as when nobody has chosen any, it is for the whole GIF. Freeze keeps the
    // picture that shows then, and with several what was there before them.
    [[nodiscard]] bool isForAll() const noexcept { return choice_.isForAll; }
    [[nodiscard]] int brushSize() const noexcept { return brushSize_; }
    void setBrushSize(int size) noexcept;
    void beginStroke(Mask::Point at);
    void moveStroke(Mask::Point to);
    void endStroke(bool counts, std::uint64_t chance = 0);  // see Blur
    // What has been painted so far, or null if nobody paints.
    [[nodiscard]] const Mask* stroke() const noexcept { return stroke_ ? &*stroke_ : nullptr; }
    // What would be hidden if it were let go now. Nothing if nobody drags, or not far enough to mean it.
    [[nodiscard]] std::optional<Area> hiding() const noexcept;
    [[nodiscard]] bool isDragging() const noexcept { return stroke_ || hidesFrom_; }
    [[nodiscard]] bool isPainting() const noexcept { return mode_ == Mode::Freezing || mode_ == Mode::Blurring; }

    // ---- What shows ----

    [[nodiscard]] View shownView() const;
    // The frame to compare with while changes are shown, if there is one.
    [[nodiscard]] std::optional<std::size_t> comparedWith() const noexcept;

    // ---- Saving ----

    // Whether the clip is another one than what was saved last, or recorded.
    [[nodiscard]] bool hasUnsavedChanges() const { return clip() != saved_; }
    void markSaved(const Clip& saved) { saved_ = saved; }

private:
    [[nodiscard]] bool isOn(Command command) const;
    [[nodiscard]] bool isChecked(Command command) const;

    // `edit` changes a copy of the clip, which becomes the next step.
    template <typename Edit>
    void change(const Edit& edit);
    void freeze(const Mask& painted);
    void hide(const Area& area, std::uint64_t chance);
    void setDelayIn(Clip& clip, Hundredths delay) const;
    void leaveOff() noexcept;
    void step(std::ptrdiff_t by);
    void keepSelectionInside() noexcept;
    void beginMode(Mode mode);
    void endMode(bool counts);

    EditHistory history_;
    Clip saved_;
    Mode mode_ = Mode::Usual;
    Player player_;
    struct Choice {
        std::size_t current = 0;
        std::size_t anchor = 0;  // where the selection began
        std::vector<FrameRange> selection{FrameRange{}};
        bool isForAll = true;  // as it was meant when the mode began, also if several have become one since
    };
    Choice choice_;
    bool showsChanges_ = false;
    std::optional<FrameRange> trim_;
    bool isNudging_ = false;  // the last step was one of nudgeDelay()

    Area cropFrame_;
    int brushSize_ = 40;
    std::optional<Mask> stroke_;
    Mask::Point strokeAt_;
    std::optional<Mask::Point> hidesFrom_;  // to strokeAt_
    // Steps since freezing or blurring began: those that count now, and those that can be done again.
    std::size_t strokes_ = 0;
    std::size_t strokesUndone_ = 0;
    // Blurring can make fewer frames, so for each of these steps what was chosen before and after it.
    std::vector<std::pair<Choice, Choice>> choices_;
};

}  // namespace snip::recorder::editor

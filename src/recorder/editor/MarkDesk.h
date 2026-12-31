#pragma once

#include "marks/MarkHand.h"
#include "marks/MarkPicture.h"
#include "recorder/Clip.h"
#include "recorder/editor/EditorTools.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace snip::recorder::editor {

// Who can paint a mark, see marks::MarkPainter. Without it there are no tools for them.
struct MarkPaint {
    std::function<marks::Mark(marks::Mark)> measured;
    std::function<std::shared_ptr<const marks::MarkPicture>(const marks::Mark&)> picture;
};

// Words, lines and shapes over the pictures of the GIF: makes, changes and copies them for the model. It
// works on those of the frame that shows.
class MarkDesk {
public:
    using Edit = std::function<void(Clip&)>;
    struct Doors {
        std::function<const Clip&()> clip;
        std::function<const ClipFrame&()> frame;           // that shows
        std::function<std::vector<FrameRange>()> meant;    // the frames that a new one is for
        std::function<std::vector<FrameRange>()> chosen;   // the frames that are chosen
        // Several times in a row for the same setting is one step.
        std::function<void(std::optional<Setting> setting, const Edit& edit)> change;
    };

    MarkDesk(MarkPaint paint, Doors doors, marks::MarkId last);

    [[nodiscard]] marks::MarkHand& hand() noexcept { return hand_; }
    [[nodiscard]] const marks::MarkHand& hand() const noexcept { return hand_; }
    [[nodiscard]] bool canPaint() const noexcept { return paint_.picture != nullptr; }

    // What a tool of the editor is for the hand. Nothing if it has nothing to do with marks.
    [[nodiscard]] static std::optional<marks::Tool> handTool(Tool tool) noexcept;
    [[nodiscard]] static Tool toolOf(marks::Tool tool) noexcept;
    void use(Tool tool);

    // The tool whose settings show: that of the chosen ones or of the words that are being written, and
    // otherwise the one in hand. Nothing if there is none, or if they come from several.
    [[nodiscard]] std::optional<Tool> shownTool() const;
    [[nodiscard]] bool hasChosen() const { return !hand_.chosen().empty(); }

    // ---- Settings: of the chosen ones, and of what the tool makes next ----

    [[nodiscard]] static bool isMine(Setting setting) noexcept;
    [[nodiscard]] bool isOn(Setting setting) const;
    [[nodiscard]] std::optional<std::int32_t> value(Setting setting) const;  // nothing if they differ
    [[nodiscard]] static Limits limits(Setting setting) noexcept;
    void set(Setting setting, std::int32_t value);

    // ---- Commands ----

    [[nodiscard]] static bool isMine(Command command) noexcept;
    [[nodiscard]] bool isOn(Command command) const;
    [[nodiscard]] bool isChecked(Command command) const;
    void run(Command command);
    // Whether Paste brings back marks, because they were copied last.
    [[nodiscard]] bool pastes() const noexcept { return !copied_.empty(); }
    void forgetCopied() noexcept { copied_.clear(); }

private:
    [[nodiscard]] marks::MarkHand::Doors handDoors();
    [[nodiscard]] marks::Marks shown() const;
    // Those that the settings are about, and the tools that made them.
    [[nodiscard]] marks::Marks meant() const;
    void put(const marks::Marks& marks, bool isNudge);
    [[nodiscard]] ClipMark painted(marks::Mark mark) const;
    void reorder(bool toFront);

    MarkPaint paint_;
    Doors doors_;
    marks::MarkId last_;  // no number is given twice, also not after Undo
    marks::MarkHand hand_;
    marks::Marks copied_;
};

}  // namespace snip::recorder::editor

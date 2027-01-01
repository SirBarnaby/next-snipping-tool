#pragma once

#include "draw/DrawCommands.h"
#include "draw/Drawing.h"
#include "editing/MarkLooks.h"
#include "editing/Model.h"
#include "editing/Places.h"
#include "marks/MarkHand.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <vector>

namespace snip::draw {

// Everything that the window for drawing on a snip knows and does, apart from what Windows has to do for it.
class DrawModel final : public editing::Model {
public:
    struct Doors {
        std::function<marks::Mark(marks::Mark)> measured;  // words, with the room that they take
        std::function<std::uint64_t()> chance;             // for the pattern of the next blur
    };

    DrawModel(Extent picture, bool isChanged, Doors doors);

    [[nodiscard]] Drawing& drawing() noexcept { return drawing_; }
    [[nodiscard]] const Drawing& drawing() const noexcept { return drawing_; }
    [[nodiscard]] const Sheet& sheet() const noexcept { return drawing_.now(); }

    // ---- Commands ----

    [[nodiscard]] CommandLook look(Command command) const;
    // Does nothing if the command is off, or up to the window.
    void run(Command command);

    // ---- Settings ----

    // Those of the chosen marks, of what a tool makes next, and of the finished snip. A place counts from the
    // corner of what stays of the snip, and its size is with the border.
    [[nodiscard]] std::optional<std::int32_t> value(Setting setting) const override;
    [[nodiscard]] Limits limits(Setting setting) const override;
    [[nodiscard]] bool isOn(Setting setting) const override;
    void set(Setting setting, std::int32_t value) override;
    void nudge(Setting setting, std::int32_t by) override;
    void settle() noexcept override { drawing_.settle(); }

    // ---- Tools ----

    [[nodiscard]] Tool tool() const noexcept override { return tool_; }
    [[nodiscard]] CommandLook look(Tool tool) const override;
    // The ruler lies there until it is chosen once more. It is for the pens, so without one of them in hand it
    // brings the pen.
    void choose(Tool tool) override;
    [[nodiscard]] std::optional<Tool> shownTool() const override { return looks_.shownTool(); }
    [[nodiscard]] bool hasRuler() const noexcept { return hasRuler_ && isPen(tool_); }
    // With PickColor, for the marks that are chosen or the tool before it. If that has no color, for the one that
    // drew last. Whatever it was for is chosen again then.
    void pickColor(std::uint32_t color);
    [[nodiscard]] static bool isPen(Tool tool) noexcept { return tool == Tool::Pen || tool == Tool::Highlighter; }
    // Of those that draw in a color. The pen before the first one.
    [[nodiscard]] marks::Tool drewLast() const noexcept { return drewLast_; }
    // How the next ones look, as it was stored.
    void setStyle(marks::Tool tool, const marks::Style& style) noexcept { hand_.setStyle(tool, style); }

    // ---- Marks ----

    [[nodiscard]] marks::MarkHand& hand() noexcept override { return hand_; }
    [[nodiscard]] const marks::MarkHand& hand() const noexcept { return hand_; }
    [[nodiscard]] bool isMarking() const noexcept override { return editing::handTool(tool_).has_value(); }
    void pressMarks(const marks::InkSpot& at, double pixel, double reach, bool extends) override;
    void chooseMarkAt(double x, double y, double reach) override;
    bool chooseNextMark(bool isForward) override;
    // A logo, say. It is the one that is chosen then, and can be dragged to where it belongs.
    void addPicture(Image picture);
    // Lines that Windows' own pens have drawn. One that lies wholly beside the picture is left out.
    void addLines(marks::Marks lines);
    // What the picture shows now: not what is written or in the hand, but a blur that is being
    // dragged, since only the picture can show how that looks.
    [[nodiscard]] marks::Marks painted() const;
    [[nodiscard]] static bool isPainted(const marks::Mark& mark) noexcept { return marks::isBlur(mark) || marks::isDim(mark); }

    // ---- The eraser: from a press to the next one is one step ----

    enum class Rubs : std::uint8_t { Everything, AllButBlurs };
    // Whatever shows there in front, and everywhere on the way since the last place, or a quick hand would jump
    // over thin lines. What hides or dims something goes only with the press, since rubbing over it isn't enough
    // to mean it. What is seen there then stays until the next one.
    void rub(double x, double y, double reach, bool isPress, Rubs what = Rubs::Everything);

    // ---- The picture. Its crop counts with ApplyCrop, and with everything else that changes the snip or chooses
    //      another tool ----

    [[nodiscard]] editing::Framing shownFraming() const override;
    [[nodiscard]] const Area& cropFrame() const noexcept override { return cropFrame_; }
    void dragCrop(const Area& from, CropGrip grip, int right, int down) override;
    [[nodiscard]] bool hasCropToApply() const noexcept { return tool_ == Tool::Crop && cropFrame_ != sheet().framing.crop; }

private:
    [[nodiscard]] marks::MarkHand::Doors handDoors();
    [[nodiscard]] bool isOn(Command command) const;
    // Whether something was there that has the rest of the press to itself.
    bool erase(double x, double y, double reach, bool isPress, Rubs what);
    [[nodiscard]] Rect crop() const noexcept { return recorder::asRect(sheet().framing.crop); }
    // The only one that is chosen. Null if there are none or several.
    [[nodiscard]] const marks::Mark* chosenOne() const;
    void change(const std::function<void(Sheet&)>& edit, std::optional<Setting> again = std::nullopt);
    void setPlace(Setting setting, std::int32_t value);
    void applyCrop();
    void goBack(bool isForward);

    Doors doors_;
    Drawing drawing_;
    marks::MarkHand hand_;
    editing::MarkLooks looks_;
    Tool tool_ = Tool::Select;
    Tool before_ = Tool::Select;                  // PickColor
    marks::Tool drewLast_ = marks::Tool::Pen;
    std::uint64_t chance_ = 0;                    // of the next blur, also while it is dragged
    std::vector<MarkId> erased_;                  // since the press
    bool isDoneErasing_ = false;                  // until the next one
    editing::Spot rubbedAt_;
    Area cropFrame_;
    bool hasRuler_ = false;
};

}  // namespace snip::draw

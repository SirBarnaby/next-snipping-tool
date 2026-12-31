#pragma once

#include "core/CropFrame.h"
#include "editing/Framing.h"
#include "editing/Settings.h"
#include "editing/Tools.h"
#include "marks/MarkHand.h"

#include <optional>

namespace snip::editing {

// What an editor knows and does, as far as the parts of a window are the same for a GIF and for a snip.
class Model : public Settings {
public:
    // ---- Tools ----

    [[nodiscard]] virtual Tool tool() const = 0;
    [[nodiscard]] virtual CommandLook look(Tool tool) const = 0;
    virtual void choose(Tool tool) = 0;
    // The one whose settings show, see MarkLooks.
    [[nodiscard]] virtual std::optional<Tool> shownTool() const = 0;

    // ---- Marks ----

    [[nodiscard]] virtual marks::MarkHand& hand() = 0;
    // Whether a press on the picture is for the hand.
    [[nodiscard]] virtual bool isMarking() const = 0;
    // Before these, other things may have to end.
    virtual void pressMarks(const marks::InkSpot& at, double pixel, double reach, bool extends) = 0;
    virtual void chooseMarkAt(double x, double y, double reach) = 0;  // see MarkHand::chooseAt()
    virtual bool chooseNextMark(bool isForward) = 0;

    // ---- The picture ----

    [[nodiscard]] virtual Framing shownFraming() const = 0;
    [[nodiscard]] virtual const Area& cropFrame() const = 0;
    virtual void dragCrop(const Area& from, CropGrip grip, int right, int down) = 0;
};

}  // namespace snip::editing

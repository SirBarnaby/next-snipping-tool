#pragma once

#include "editing/Keys.h"
#include "marks/MarkHand.h"
#include "text/Text.h"

#include <cstdint>
#include <optional>
#include <string>

namespace snip::editing {

// What a click or a drag on the picture does. Each window has those that make sense there.
enum class Tool : std::uint8_t {
    Select,
    Hand,       // moves the picture around
    Zoom,
    PickColor,
    Crop,       // shows all of the picture meanwhile
    Freeze,
    Blur,
    Fill,
    Dim,        // everything but the place that is dragged
    Eraser,
    Ruler,  // lies beside the pens, and is no tool of its own
    // These put something over the picture
    Words,
    Pen,
    Highlighter,
    Line,
    Arrow,
    Box,
    Ellipse,
    Step,   // numbers
    Photo,  // one that was added. It has no button, since nothing is drawn with it
};

// What it is for the hand, and the other way around. Nothing if it has nothing to do with marks.
[[nodiscard]] std::optional<marks::Tool> handTool(Tool tool) noexcept;
[[nodiscard]] Tool toolOf(marks::Tool tool) noexcept;

struct ToolNames {
    Text words;  // in the row above the picture
    Text name;   // for Narrator and its tooltip
};
[[nodiscard]] ToolNames namesOf(Tool tool) noexcept;
// How it is used, in one line. Some of them do something else on a snip.
[[nodiscard]] Text helpOf(Tool tool) noexcept;

// The one with that letter, in any of the windows.
[[nodiscard]] std::optional<Tool> toolFor(const KeyPress& press) noexcept;
[[nodiscard]] std::wstring keyWords(Tool tool);

// How a command or a tool looks at the moment.
struct CommandLook {
    std::wstring words;  // on a button that has any
    std::wstring name;   // all of it: in a menu, in its tooltip and for Narrator
    bool isOn = false;   // if not, it can't be used now
    bool isChecked = false;
};

}  // namespace snip::editing

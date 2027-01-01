#pragma once

#include "editing/Settings.h"
#include "editing/Tools.h"
#include "marks/MarkHand.h"

#include <cstdint>
#include <optional>

namespace snip::editing {

// Whether it makes something in a color of its own. An effect changes what lies under it.
[[nodiscard]] bool isColored(marks::Tool tool) noexcept;

// How marks look, as settings: those that are chosen or being written, and otherwise what the tool makes next.
class MarkLooks {
public:
    // The hand has to stay for as long as this.
    explicit MarkLooks(marks::MarkHand& hand) noexcept : hand_(hand) {}

    // The tool whose settings show: that of the chosen ones or of the words that are being written, and
    // otherwise the one in hand. Nothing if there is none, or if they come from several.
    [[nodiscard]] std::optional<Tool> shownTool() const;

    [[nodiscard]] static bool isMine(Setting setting) noexcept;
    [[nodiscard]] bool isOn(Setting setting) const;
    [[nodiscard]] std::optional<std::int32_t> value(Setting setting) const;  // nothing if they differ
    [[nodiscard]] static Limits limits(Setting setting) noexcept;
    // For the next ones too. Returns those on the picture that look different now, which is up to its owner.
    // Words have to be measured again.
    [[nodiscard]] marks::Marks set(Setting setting, std::int32_t value);

private:
    [[nodiscard]] marks::Marks meant() const;

    marks::MarkHand& hand_;
};

}  // namespace snip::editing

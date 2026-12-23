#pragma once

#include "core/Rect.h"

#include <algorithm>
#include <cstddef>
#include <functional>
#include <optional>
#include <string_view>

namespace snip::ui {

struct Size {
    int width = 0;
    int height = 0;

    friend bool operator==(const Size&, const Size&) = default;
};

// How much room words take at a font size, broken into lines that are no wider than `width`.
using MeasureWords = std::function<Size(std::wstring_view words, int fontSize, int width)>;

// Which of a layout's buttons is there.
template <typename Buttons>
[[nodiscard]] std::optional<std::size_t> buttonAt(const Buttons& buttons, Point at) {
    const auto found = std::ranges::find_if(buttons, [&](const auto& button) { return button.place.contains(at); });
    return found == buttons.end() ? std::nullopt : std::optional(static_cast<std::size_t>(found - buttons.begin()));
}

}  // namespace snip::ui

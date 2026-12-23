#pragma once

#include <functional>
#include <string_view>

namespace snip::ui {

struct Size {
    int width = 0;
    int height = 0;
};

// How much room words take at a font size, broken into lines that are no wider than `width`.
using MeasureWords = std::function<Size(std::wstring_view words, int fontSize, int width)>;

}  // namespace snip::ui

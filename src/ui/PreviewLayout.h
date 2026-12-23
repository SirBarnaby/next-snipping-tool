#pragma once

#include "core/Card.h"
#include "core/Rect.h"

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace snip::ui {

struct Size {
    int width = 0;
    int height = 0;
};

// Where everything in the preview goes, in pixels from its upper left corner.
struct PreviewLayout {
    struct Words {
        Rect place;
        std::wstring words;
        bool quiet = false;
    };
    struct ButtonPlace {
        Rect place;
        Card::Button button{};
        std::wstring words;
    };

    Size size;
    int fontSize = 0;
    int closeIconSize = 0;
    Rect mark;     // empty if the card has none
    Rect picture;  // shows the whole snip, never larger than it is
    Rect close;
    std::vector<Words> lines;
    std::vector<ButtonPlace> buttons;
};

struct PreviewSettings {
    unsigned dpi = 96;
    int textPercent = 100;          // Windows' own text size, 100 to 225
    bool sizeOfWindowsOwn = false;  // as large as Windows' own notification
};

// How much room words take at a font size, broken into lines that are no wider than `width`.
using MeasureWords = std::function<Size(std::wstring_view words, int fontSize, int width)>;

[[nodiscard]] PreviewLayout layOutPreview(const Card& card, Size snip, const PreviewSettings& settings,
                                          const MeasureWords& measure);

}  // namespace snip::ui

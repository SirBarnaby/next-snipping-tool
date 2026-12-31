#pragma once

#include "core/Card.h"
#include "core/Rect.h"
#include "ui/Measure.h"

#include <string>
#include <vector>

namespace snip::ui {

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
        wchar_t glyph = 0;  // shown instead of the words, which the tooltip says then
        Rect icon;
    };

    Size size;
    int fontSize = 0;
    int closeIconSize = 0;
    int buttonIconSize = 0;
    int line = 0;  // how wide the one around it is
    Rect mark;     // empty if the card has none
    Rect picture;  // shows the whole snip, never larger than it is
    Rect close;
    std::vector<Words> lines;
    std::vector<ButtonPlace> buttons;
    // The picture is the whole card, and everything else lies on it: a label with the words while nothing points
    // at it, and otherwise a strip above and one below. Where they have to be, the card grows.
    bool isOnPicture = false;
    Rect label;
    Rect above;
    Rect below;
};

struct PreviewSettings {
    unsigned dpi = 96;
    int textPercent = 100;          // Windows' own text size, 100 to 225
    bool likeWindows = false;       // laid out as Windows' own notification
    bool isOpen = false;            // with everything that can be pressed. Windows' own always is
};

// The whole snip in the middle of the room, made smaller if need be.
[[nodiscard]] Rect fit(Size snip, const Rect& room) noexcept;

// The button in the middle of a GIF that stands still. Empty where the picture has no room for it.
[[nodiscard]] Rect placeOfPlay(const Rect& picture, unsigned dpi) noexcept;
// The same on this card, clear of its strips.
[[nodiscard]] Rect placeOfPlay(const PreviewLayout& layout, unsigned dpi) noexcept;

[[nodiscard]] PreviewLayout layOutPreview(const Card& card, Size snip, const PreviewSettings& settings,
                                          const MeasureWords& measure);

}  // namespace snip::ui

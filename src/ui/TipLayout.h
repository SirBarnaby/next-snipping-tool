#pragma once

#include "core/Rect.h"
#include "text/Text.h"
#include "ui/Measure.h"

#include <optional>
#include <string>

namespace snip::ui {

struct TipFacts {
    Point at;     // what it points at from below, on the desktop
    Rect screen;  // on which it has to fit
    Text title{};
    Text words{};
    Text button{};
    unsigned dpi = 96;
    int textPercent = 100;
};

// A hint in a box of its own, whose beak points at what it is about.
struct TipLayout {
    enum class Part { Button, Close };

    Rect place;  // on the desktop. Everything else is in pixels from its upper left corner
    int fontSize = 0;
    int closeIconSize = 0;
    int line = 0;  // how wide the one around it is
    Rect box;
    Point beak;  // its tip
    int beakSide = 0;  // how far it goes to each side of that
    Rect title;
    std::wstring titleWords;
    Rect words;
    std::wstring saidWords;
    Rect button;
    std::wstring buttonWords;
    Rect close;

    friend bool operator==(const TipLayout&, const TipLayout&) = default;

    [[nodiscard]] bool isOnBox(Point at) const noexcept { return box.moved(place.left, place.top).contains(at); }  // on the desktop too
    [[nodiscard]] std::optional<Part> partAt(Point at) const noexcept;
};

[[nodiscard]] TipLayout layOutTip(const TipFacts& facts, const MeasureWords& measure);

}  // namespace snip::ui

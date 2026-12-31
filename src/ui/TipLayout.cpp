#include "ui/TipLayout.h"

#include "theme/Look.h"

#include <algorithm>

namespace snip::ui {

namespace sizes = look::tip;

TipLayout layOutTip(const TipFacts& facts, const MeasureWords& measure) {
    const auto px = [&](int size) { return look::scaled(size, facts.dpi); };
    TipLayout layout;
    layout.fontSize = look::scaledText(look::font::Body, facts.dpi, facts.textPercent);
    layout.closeIconSize = px(look::preview::CloseIcon);
    layout.line = px(look::LineWidth);
    layout.beakSide = px(sizes::BeakSide);
    layout.titleWords = text(facts.title);
    layout.saidWords = text(facts.words);
    layout.buttonWords = text(facts.button);

    const int width = std::min(look::scaledText(sizes::Width, facts.dpi, facts.textPercent), facts.screen.width());
    const int beak = px(sizes::Beak);
    const int padding = layout.line + px(sizes::Padding);
    const int right = width - padding;
    const int close = px(sizes::Close);
    // Bold words are a little wider than they are measured, so they get all of the row.
    const int titleHigh = measure(layout.titleWords, layout.fontSize, right - close).height;
    int y = beak + padding;
    layout.title = {padding, y, width - close, y + titleHigh};
    layout.close = {width - close, beak, width, 2 * y - beak + titleHigh};  // around the middle of that row
    y += titleHigh + px(sizes::BelowTitle);
    layout.words = {padding, y, right, y + measure(layout.saidWords, layout.fontSize, right - padding).height};
    y = layout.words.bottom + px(sizes::Padding);
    const int beside = px(sizes::BesideWords);
    const Size words = measure(layout.buttonWords, layout.fontSize, right - padding - 2 * beside);
    layout.button = {padding, y, std::min(right, padding + words.width + 2 * beside), y + std::max(px(look::preview::Button), words.height + px(look::preview::Gap))};
    layout.box = {0, beak, width, layout.button.bottom + padding};

    const int left = std::clamp(facts.at.x - width / 2, facts.screen.left, facts.screen.right - width);
    layout.place = {left, facts.at.y, left + width, facts.at.y + layout.box.bottom};
    layout.beak = {std::clamp(facts.at.x - left, layout.beakSide + layout.line, width - layout.beakSide - layout.line), 0};
    return layout;
}

PinHintLayout layOutPinHint(const PinHintFacts& facts, const MeasureWords& measure) {
    const auto px = [&](int size) { return look::scaled(size, facts.dpi); };
    PinHintLayout layout;
    layout.fontSize = look::scaledText(look::font::Small, facts.dpi, facts.textPercent);
    layout.line = px(look::LineWidth);
    layout.said = text(facts.words);
    const int beside = layout.line + px(look::pin::HintBeside);
    const int above = layout.line + px(look::pin::HintAbove);
    const Size words = measure(layout.said, layout.fontSize, facts.screen.width() - 2 * beside);
    layout.words = {beside, above, beside + words.width, above + words.height};
    const Size size{words.width + 2 * beside, words.height + 2 * above};

    const int gap = px(look::pin::HintFromPin);
    const Rect& screen = facts.screen;
    int top = facts.pin.bottom + gap;
    if (top + size.height > screen.bottom) {
        const int over = facts.pin.top - gap - size.height;
        top = over >= screen.top ? over : std::min(facts.pin.bottom, screen.bottom) - gap - size.height;
    }
    top = std::clamp(top, screen.top, std::max(screen.top, screen.bottom - size.height));  // the pin may lie on the taskbar
    const int left = std::clamp(facts.pin.left, screen.left, std::max(screen.left, screen.right - size.width));
    layout.place = {left, top, left + size.width, top + size.height};
    return layout;
}

std::optional<TipLayout::Part> TipLayout::partAt(Point at) const noexcept {
    const Point here{at.x - place.left, at.y - place.top};
    return button.contains(here) ? std::optional(Part::Button) : close.contains(here) ? std::optional(Part::Close) : std::nullopt;
}

}  // namespace snip::ui

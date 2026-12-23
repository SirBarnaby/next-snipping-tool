#include "ui/PreviewLayout.h"

#include "theme/Look.h"

#include <algorithm>
#include <span>

namespace snip::ui {

namespace {

namespace look = snip::look;

bool isAboutSaving(Card::Button button) {
    return button != Card::Button::Pin && button != Card::Button::Draw && button != Card::Button::Move;
}

// Puts buttons side by side with the same width, or one below the other when one doesn't fit.
int placeButtons(PreviewLayout& layout, std::span<const Card::Offer> offers, int left, int top, int width,
                 const PreviewSettings& settings, const MeasureWords& measure) {
    const int gap = look::scaled(look::preview::Gap, settings.dpi);
    const int beside = look::scaled(look::preview::BesideWords, settings.dpi);
    const int count = static_cast<int>(offers.size());
    const int shared = (width - gap * (count - 1)) / std::max(count, 1);
    const bool sideBySide = std::ranges::all_of(offers, [&](const Card::Offer& offer) {
        return measure(offer.label.words(), layout.fontSize, width).width + 2 * beside <= shared;
    });

    int x = left;
    for (int i = 0; i < count; ++i) {
        std::wstring words = offers[static_cast<std::size_t>(i)].label.words();
        // The last one takes what dividing left over, so the right edges line up.
        const bool toTheEdge = !sideBySide || i == count - 1;
        const int buttonWidth = toTheEdge ? left + width - x : shared;
        const int wordsHeight = measure(words, layout.fontSize, buttonWidth - 2 * beside).height;
        const int height = std::max(look::scaled(look::preview::Button, settings.dpi), wordsHeight + 2 * gap);
        layout.buttons.push_back({.place = {x, top, x + buttonWidth, top + height},
                                  .button = offers[static_cast<std::size_t>(i)].button,
                                  .words = std::move(words)});
        if (!sideBySide || i == count - 1) {
            top += height + gap;
        } else {
            x += buttonWidth + gap;
        }
    }
    return top;
}

// The whole snip, made smaller if need be, in the middle.
Rect fit(Size snip, int left, int top, int width, int mostHeight) {
    if (snip.width <= 0 || snip.height <= 0) {
        return {};
    }
    const double factor = std::min({1.0, static_cast<double>(width) / snip.width,
                                    static_cast<double>(mostHeight) / snip.height});
    const int shownWidth = std::max(1, static_cast<int>(snip.width * factor + 0.5));
    const int shownHeight = std::max(1, static_cast<int>(snip.height * factor + 0.5));
    const int x = left + (width - shownWidth) / 2;
    return {x, top, x + shownWidth, top + shownHeight};
}

}  // namespace

PreviewLayout layOutPreview(const Card& card, Size snip, const PreviewSettings& settings, const MeasureWords& measure) {
    const auto px = [&](int size) { return look::scaled(size, settings.dpi); };
    PreviewLayout layout;
    layout.size.width = px(settings.likeWindows ? look::preview::WidthLikeWindows : look::preview::Width);
    layout.fontSize = look::scaled(look::font::Body, settings.dpi * static_cast<unsigned>(settings.textPercent) / 100);
    const int padding = px(look::preview::Padding);
    const int right = layout.size.width - padding;
    const int width = right - padding;
    const int closeSize = px(look::preview::Close);
    layout.close = {layout.size.width - closeSize, 0, layout.size.width, closeSize};

    // The first line shares its row with the mark and the close button.
    int x = padding;
    if (settings.savingIsOn) {
        const int mark = px(look::preview::Mark);
        layout.mark = {x, (closeSize - mark) / 2, x + mark, (closeSize - mark) / 2 + mark};
        x += mark + px(8);
    }
    int y = closeSize;
    for (std::size_t i = 0; i < card.lines.size(); ++i) {
        const bool first = i == 0;
        const int left = first ? x : padding;
        const int most = first ? layout.close.left - left : width;
        std::wstring words = card.lines[i].words();
        const int height = measure(words, layout.fontSize, most).height;
        const int top = first ? std::max(padding / 2, (closeSize - height) / 2) : y;
        layout.lines.push_back(
            {.place = {left, top, left + most, top + height}, .words = std::move(words), .quiet = !first});
        y = std::max(y, top + height + px(look::preview::Gap));
    }
    if (card.lines.size() > 1) {
        y += px(look::preview::Gap);
    }

    // The card stays the same height from the first snip of a series to the last, so its buttons
    // don't move under the pointer. A smaller snip sits in the middle of the room.
    const int room = px(settings.likeWindows ? look::preview::PictureHeightLikeWindows : look::preview::PictureHeight);
    layout.picture = fit(snip, padding, y, width, room);
    if (!layout.picture.empty()) {
        const int down = (room - layout.picture.height()) / 2;
        layout.picture.top += down;
        layout.picture.bottom += down;
        y += room + padding;
    }

    const auto offers = std::span(card.offers);
    const auto split = std::ranges::find_if_not(offers, [](const Card::Offer& offer) { return isAboutSaving(offer.button); });
    const auto savingCount = static_cast<std::size_t>(split - offers.begin());
    const int gap = px(look::preview::Gap);
    for (const auto part : {offers.first(savingCount), offers.subspan(savingCount)}) {
        if (!part.empty()) {
            y = placeButtons(layout, part, padding, y, width, settings, measure);
        }
    }
    // Buttons leave a gap below them and the picture its padding, which are part of the margin.
    const int already = !offers.empty() ? gap : !layout.picture.empty() ? padding : 0;
    layout.size.height = y + padding - already;
    return layout;
}

}  // namespace snip::ui

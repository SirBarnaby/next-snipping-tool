#include "ui/PreviewLayout.h"

#include "theme/Look.h"

#include <algorithm>
#include <iterator>

namespace snip::ui {

namespace {

// What a small button shows. The others have words.
wchar_t glyphOf(Card::Button button) {
    return button == Card::Button::SaveElsewhere ? look::icon::OpenFolder : L'\0';
}

Rect middleOf(const Rect& place, int size) {
    const int left = place.left + (place.width() - size) / 2;
    const int top = place.top + (place.height() - size) / 2;
    return {left, top, left + size, top + size};
}

// Puts buttons side by side with the same width, or one below the other when one doesn't fit. Small ones
// come after the last of them. Returns where the next row starts.
int placeButtons(PreviewLayout& layout, const std::vector<Card::Offer>& offers, int left, int top, int width,
                 unsigned dpi, const MeasureWords& measure) {
    const int gap = look::scaled(look::preview::Gap, dpi);
    const int beside = look::scaled(look::preview::BesideWords, dpi);
    const int least = look::scaled(look::preview::Button, dpi);
    std::vector<Card::Offer> large;
    std::vector<Card::Offer> small;
    std::ranges::partition_copy(offers, std::back_inserter(large), std::back_inserter(small),
                                [](const Card::Offer& offer) { return glyphOf(offer.button) == 0; });
    const int count = static_cast<int>(large.size());
    const int room = width - static_cast<int>(small.size()) * (least + gap);
    const int shared = (room - gap * (count - 1)) / std::max(1, count);

    std::vector<Size> words;
    std::ranges::transform(large, std::back_inserter(words), [&](const Card::Offer& offer) {
        return measure(offer.words, layout.fontSize, room - 2 * beside);
    });
    const bool sideBySide =
        std::ranges::all_of(words, [&](const Size& size) { return size.width + 2 * beside <= shared; });

    int x = left;
    for (std::size_t i = 0; i < large.size(); ++i) {
        // The last one takes what dividing left over, so the right edges line up.
        const bool isLast = i + 1 == large.size();
        const bool endsRow = !sideBySide || isLast;
        const int right = isLast ? left + room : endsRow ? left + width : x + shared;
        const int height = std::max(least, words[i].height + 2 * gap);
        layout.buttons.push_back(
            {.place = {x, top, right, top + height}, .button = large[i].button, .words = large[i].words});
        for (int at = right + gap; const Card::Offer& offer : isLast ? small : std::vector<Card::Offer>{}) {
            const Rect place{at, top, at + least, top + height};
            layout.buttons.push_back({.place = place, .button = offer.button, .words = offer.words, .glyph = glyphOf(offer.button),
                                      .icon = middleOf(place, layout.buttonIconSize)});
            at += least + gap;
        }
        if (endsRow) {
            top += height + gap;
        } else {
            x = right + gap;
        }
    }
    return top;
}

}  // namespace

Rect fit(Size snip, const Rect& room) noexcept {
    if (snip.width <= 0 || snip.height <= 0) {
        return {};
    }
    const double factor = std::min({1.0, static_cast<double>(room.width()) / snip.width,
                                    static_cast<double>(room.height()) / snip.height});
    const int width = std::max(1, static_cast<int>(snip.width * factor + 0.5));
    const int height = std::max(1, static_cast<int>(snip.height * factor + 0.5));
    const int x = room.left + (room.width() - width) / 2;
    const int y = room.top + (room.height() - height) / 2;
    return {x, y, x + width, y + height};
}

Rect placeOfPlay(const Rect& picture, unsigned dpi) noexcept {
    const int side = look::scaled(look::preview::Play, dpi);
    if (picture.width() < side || picture.height() < side) {
        return {};
    }
    const Point corner{(picture.left + picture.right - side) / 2, (picture.top + picture.bottom - side) / 2};
    return {corner.x, corner.y, corner.x + side, corner.y + side};
}

PreviewLayout layOutPreview(const Card& card, Size snip, const PreviewSettings& settings, const MeasureWords& measure) {
    const auto px = [&](int size) { return look::scaled(size, settings.dpi); };
    const bool large = settings.sizeOfWindowsOwn;
    const int padding = px(look::preview::Padding);
    const int gap = px(look::preview::Gap);
    const int closeSize = px(look::preview::Close);

    PreviewLayout layout;
    layout.size.width = px(large ? look::preview::WidthLikeWindows : look::preview::Width);
    layout.fontSize = look::scaledText(look::font::Body, settings.dpi, settings.textPercent);
    layout.closeIconSize = px(look::preview::CloseIcon);
    layout.buttonIconSize = px(look::preview::ButtonIcon);
    layout.line = px(look::LineWidth);
    layout.close = {layout.size.width - closeSize, 0, layout.size.width, closeSize};
    const int width = layout.size.width - 2 * padding;

    // The first line shares its row with the mark and the close button.
    int x = padding;
    if (card.hasMark) {
        const int mark = px(look::preview::Mark);
        layout.mark = {x, (closeSize - mark) / 2, x + mark, (closeSize - mark) / 2 + mark};
        x += mark + 2 * gap;
    }
    int y = closeSize;
    for (const std::wstring& words : card.lines) {
        const bool first = layout.lines.empty();
        const int left = first ? x : padding;
        // Close together, as in Windows' notifications, or they would read as two messages.
        const int before = first ? 0 : layout.lines.back().place.bottom + px(look::preview::BetweenLines);
        const int most = before < closeSize ? layout.close.left - left : width;
        const int height = measure(words, layout.fontSize, most).height;
        const int top = first ? std::max(padding / 2, (closeSize - height) / 2) : before;
        layout.lines.push_back({.place = {left, top, left + most, top + height}, .words = words, .quiet = !first});
        y = std::max(y, top + height + gap);
    }
    if (card.lines.size() > 1) {
        y += gap;
    }

    // The room is the same for every snip, so the buttons don't move under the pointer during a
    // series. It goes from edge to edge.
    int below = padding;
    const int roomHeight = px(large ? look::preview::PictureHeightLikeWindows : look::preview::PictureHeight);
    layout.picture = fit(snip, {0, y, layout.size.width, y + roomHeight});
    if (!layout.picture.empty()) {
        y += roomHeight + padding;
        below = 0;
    }
    for (const bool aboutSaving : {true, false}) {
        std::vector<Card::Offer> row;
        std::ranges::copy_if(card.offers, std::back_inserter(row),
                             [&](const Card::Offer& offer) { return offer.aboutSaving == aboutSaving; });
        if (!row.empty()) {
            y = placeButtons(layout, row, padding, y, width, settings.dpi, measure);
            below = padding - gap;  // the row has left a gap already
        }
    }
    layout.size.height = y + below;
    return layout;
}

}  // namespace snip::ui

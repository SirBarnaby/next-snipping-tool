#include "ui/PreviewLayout.h"

#include "theme/Look.h"

#include <algorithm>
#include <iterator>

namespace snip::ui {

namespace {

// What a small button shows. The others have words. In the layout of Windows' own notification only one is small.
wchar_t glyphOf(Card::Button button, bool likeWindows) {
    using Button = Card::Button;
    if (likeWindows) {
        return button == Button::SaveElsewhere ? look::icon::Folder : L'\0';
    }
    switch (button) {
        case Button::SaveTo: return look::icon::Save;
        case Button::SaveElsewhere: return look::icon::Folder;
        case Button::Copy: return look::icon::Copy;
        case Button::Pin: return look::icon::Pin;
        case Button::Draw: return look::icon::Draw;
        case Button::Move: return look::icon::Move;
        case Button::More: return look::icon::More;
        default: return L'\0';
    }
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
                                [](const Card::Offer& offer) { return glyphOf(offer.button, true) == 0; });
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
            layout.buttons.push_back({.place = place, .button = offer.button, .words = offer.words, .glyph = glyphOf(offer.button, true),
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

// The words, one line below the other, with the mark before the first. Returns where they end.
int placeLines(PreviewLayout& layout, const Card& card, const Rect& room, int fontSize, int firstHeight, int mark, unsigned dpi, const MeasureWords& measure) {
    layout.fontSize = fontSize;
    int x = room.left;
    if (card.hasMark) {
        const int top = room.top + (firstHeight - mark) / 2;
        layout.mark = {x, top, x + mark, top + mark};
        x += mark + look::scaled(2 * look::preview::Gap, dpi);
    }
    int y = room.top;
    for (const std::wstring& words : card.lines) {
        const bool isFirst = layout.lines.empty();
        const Size size = measure(words, fontSize, (isFirst ? room.right : layout.size.width - room.left) - x);
        // Close together, as in Windows' notifications, or they would read as two messages.
        const int top = isFirst ? y + std::max(0, (firstHeight - size.height) / 2)
                                : layout.lines.back().place.bottom + look::scaled(look::preview::BetweenLines, dpi);
        layout.lines.push_back({.place = {x, top, x + size.width, top + size.height}, .words = words, .quiet = !isFirst});
        y = std::max(y + (isFirst ? firstHeight : 0), top + size.height);
        x = room.left;
    }
    return std::max(y, room.top + (card.lines.empty() ? 0 : firstHeight));
}

// Those with words are twice as wide as those with icons, or as wide as their words. If they have no room beside
// each other, each of them gets a row of its own above the icons. Returns the height of the strip.
int placeOnStrip(PreviewLayout& layout, const Card& card, unsigned dpi, const MeasureWords& measure) {
    const auto px = [&](int size) { return look::scaled(size, dpi); };
    const int padding = px(look::preview::StripPadding);
    const int gap = px(look::preview::Gap);
    const int width = layout.size.width - 2 * padding;
    std::vector<Card::Offer> large;
    std::vector<Card::Offer> small;
    std::ranges::partition_copy(card.offers, std::back_inserter(large), std::back_inserter(small),
                                [](const Card::Offer& offer) { return glyphOf(offer.button, false) == 0; });
    if (card.offers.empty()) {
        return 0;
    }
    const auto widthOf = [&](const Card::Offer& offer) { return measure(offer.words, layout.fontSize, 1 << 14).width + 2 * px(look::preview::BesideWords); };
    const int count = static_cast<int>(card.offers.size());
    const int unit = (width - gap * (count - 1)) / (2 * static_cast<int>(large.size()) + static_cast<int>(small.size()));
    int words = 0;
    for (const Card::Offer& offer : large) {
        words += std::max(2 * unit, widthOf(offer));
    }
    const int icons = static_cast<int>(small.size());
    const int forIcons = width - words - gap * (count - 1);
    const bool isOneRow = forIcons >= icons * px(look::preview::LeastIconButton);
    int height = px(look::preview::StripButton);
    for (const Card::Offer& offer : large) {
        height = std::max(height, measure(offer.words, layout.fontSize, 1 << 14).height + gap);  // larger text needs more
    }
    int x = padding;
    int y = padding;
    const auto put = [&](const Card::Offer& offer, int right, int high) {
        PreviewLayout::ButtonPlace place{.place = {x, y, right, y + high}, .button = offer.button, .words = offer.words,
                                         .glyph = glyphOf(offer.button, false), .icon = {}};
        place.icon = place.glyph != 0 ? middleOf(place.place, layout.buttonIconSize) : Rect{};
        layout.buttons.push_back(std::move(place));
        x = right + gap;
    };
    for (std::size_t i = 0; i < large.size(); ++i) {
        if (isOneRow) {
            const bool endsRow = i + 1 == large.size() && small.empty();
            put(large[i], endsRow ? padding + width : x + std::max(2 * unit, widthOf(large[i])), height);
        } else {
            const int high = std::max(height, measure(large[i].words, layout.fontSize, width - 2 * px(look::preview::BesideWords)).height + 2 * gap);
            put(large[i], padding + width, high);
            x = padding;
            y += high + gap;
        }
    }
    const int start = x;
    for (int i = 0; i < icons; ++i) {
        // What dividing leaves over is spread, so the right edges line up.
        const int room = padding + width - start - gap * (icons - 1);
        put(small[static_cast<std::size_t>(i)], start + room * (i + 1) / icons + gap * i, height);
    }
    return layout.buttons.back().place.bottom + padding;
}

void moveDown(std::vector<PreviewLayout::ButtonPlace>& buttons, int by) {
    for (PreviewLayout::ButtonPlace& button : buttons) {
        button.place = button.place.moved(0, by);
        button.icon = button.icon.empty() ? button.icon : button.icon.moved(0, by);
    }
}

PreviewLayout layOutOnPicture(const Card& card, Size snip, const PreviewSettings& settings, const MeasureWords& measure) {
    const auto px = [&](int size) { return look::scaled(size, settings.dpi); };
    const int width = px(look::preview::Width);
    const int high = fit(snip, {0, 0, width, px(look::preview::MostPicture)}).height();

    // At rest, with the words in a small label
    PreviewLayout rest;
    rest.isOnPicture = true;
    rest.size.width = width;
    rest.line = px(look::LineWidth);
    const int beside = px(look::preview::LabelBeside);
    const int above = px(look::preview::LabelAbove);
    const int small = look::scaledText(look::font::Small, settings.dpi, settings.textPercent);
    const int line = measure(L"0", small, width).height;
    const bool hasLabel = !card.lines.empty();
    if (hasLabel) {
        const Card shown{.lines = card.atRest.empty() ? card.lines : std::vector{card.atRest}, .hasMark = card.hasMark};
        const int bottom = placeLines(rest, shown, {beside, above, width - beside, above}, small, line, small * 5 / 6, settings.dpi, measure);
        int right = 0;
        for (const PreviewLayout::Words& each : rest.lines) {
            right = std::max(right, each.place.right);
        }
        rest.label = {0, 0, std::min(width, right + beside), bottom + above};
    }
    const int labelHeight = rest.label.height();
    const bool isLow = high < 2 * labelHeight;  // then it stands below the picture
    rest.size.height = high + (isLow ? labelHeight : 0);
    rest.picture = fit(snip, {0, 0, width, high});
    const int labelTop = rest.size.height - labelHeight;
    if (hasLabel) {
        rest.label = {0, labelTop, isLow ? width : rest.label.right, rest.size.height};
        rest.mark = rest.mark.empty() ? rest.mark : rest.mark.moved(0, labelTop);
        for (PreviewLayout::Words& each : rest.lines) {
            each.place = each.place.moved(0, labelTop);
        }
    }
    if (!settings.isOpen && high > 0) {
        return rest;
    }

    PreviewLayout open;
    open.isOnPicture = true;
    open.size.width = width;
    open.line = rest.line;
    open.closeIconSize = px(look::preview::CloseIcon);
    open.buttonIconSize = px(look::preview::ButtonIcon);
    const int close = px(look::preview::Close);
    const int padding = px(look::preview::Padding);
    open.close = {width - close, 0, width, close};
    const int stripAbove = std::max(close, placeLines(open, card, {padding, 0, width - close, 0}, look::scaledText(look::font::Body, settings.dpi, settings.textPercent),
                                                      close, px(look::preview::Mark), settings.dpi, measure) +
                                               (card.lines.size() > 1 ? px(look::preview::LabelAbove) : 0));
    const int stripBelow = placeOnStrip(open, card, settings.dpi, measure);
    // It grows upward, and a picture that is high enough stays where it was.
    open.size.height = std::max(rest.size.height, stripAbove + stripBelow + std::min(high, px(look::preview::LeastSeen)));
    const int between = open.size.height - stripAbove - stripBelow;
    const int top = isLow && between >= high ? stripAbove + (between - high) / 2 : open.size.height - high;
    open.picture = fit(snip, {0, top, width, top + high});
    open.above = {0, 0, width, stripAbove};
    open.below = {0, open.size.height - stripBelow, width, open.size.height};
    moveDown(open.buttons, open.below.top);
    return open;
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

Rect placeOfPlay(const PreviewLayout& layout, unsigned dpi) noexcept {
    const Rect usual = placeOfPlay(layout.picture, dpi);
    if (usual.intersected(layout.above).empty() && usual.intersected(layout.below).empty()) {
        return usual;
    }
    const Rect seen{layout.picture.left, std::max(layout.picture.top, layout.above.bottom), layout.picture.right,
                    std::min(layout.picture.bottom, layout.below.top)};
    return placeOfPlay(seen, dpi);
}

namespace {

PreviewLayout layOutLikeWindows(const Card& card, Size snip, const PreviewSettings& settings, const MeasureWords& measure) {
    const auto px = [&](int size) { return look::scaled(size, settings.dpi); };
    const int padding = px(look::preview::Padding);
    const int gap = px(look::preview::Gap);
    const int closeSize = px(look::preview::Close);

    PreviewLayout layout;
    layout.size.width = px(look::preview::Width);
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
    const int roomHeight = px(look::preview::PictureHeightLikeWindows);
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

// A card that is about the app and no snip: its icon, the words beside that, and all buttons in one row.
PreviewLayout layOutFromApp(const Card& card, const PreviewSettings& settings, const MeasureWords& measure) {
    const auto px = [&](int size) { return look::scaled(size, settings.dpi); };
    const int padding = px(look::preview::Padding);
    const int close = px(look::preview::Close);
    const int icon = px(look::preview::AppIcon);
    PreviewLayout layout;
    layout.size.width = px(look::preview::Width);
    layout.fontSize = look::scaledText(look::font::Body, settings.dpi, settings.textPercent);
    layout.closeIconSize = px(look::preview::CloseIcon);
    layout.buttonIconSize = px(look::preview::ButtonIcon);
    layout.line = px(look::LineWidth);
    layout.close = {layout.size.width - close, 0, layout.size.width, close};
    layout.appIcon = {padding, padding, padding + icon, padding + icon};
    const int left = layout.appIcon.right + padding;
    int y = padding;
    for (const std::wstring& words : card.lines) {
        const int width = layout.close.left - left;
        const int height = measure(words, layout.fontSize, width).height;
        layout.lines.push_back({.place = {left, y, left + width, y + height}, .words = words, .quiet = !layout.lines.empty()});
        y += height + px(look::preview::BetweenLines);
    }
    y = std::max(y, layout.appIcon.bottom) + padding;
    layout.size.height = placeButtons(layout, card.offers, padding, y, layout.size.width - 2 * padding, settings.dpi, measure) + padding - px(look::preview::Gap);
    return layout;
}

}  // namespace

PreviewLayout layOutPreview(const Card& card, Size snip, const PreviewSettings& settings, const MeasureWords& measure) {
    if (card.isFromApp) {
        return layOutFromApp(card, settings, measure);
    }
    PreviewLayout layout = settings.likeWindows ? layOutLikeWindows(card, snip, settings, measure) : layOutOnPicture(card, snip, settings, measure);
    if (settings.standsStill) {
        layout.play = placeOfPlay(layout, settings.dpi);
        layout.playIconSize = look::scaled(look::preview::PlayIcon, settings.dpi);
    }
    return layout;
}

std::optional<std::size_t> PreviewLayout::pressableAt(Point at) const {
    if (const auto button = buttonAt(buttons, at)) {
        return button;
    }
    if (close.contains(at)) {
        return numberOfClose();
    }
    return play.contains(at) ? std::optional(numberOfPlay()) : std::nullopt;
}

}  // namespace snip::ui

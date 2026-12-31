#include "ui/ToolbarLayout.h"

#include "core/Settings.h"
#include "text/Text.h"
#include "theme/Look.h"

#include <algorithm>

namespace snip::ui {

namespace {

namespace sizes = look::toolbar;

wchar_t glyphOf(ToolbarButton button, bool folderChosen) {
    switch (button) {
        case ToolbarButton::Rectangle: return look::icon::Rectangle;
        case ToolbarButton::Freeform: return look::icon::Freeform;
        case ToolbarButton::Window: return look::icon::Window;
        case ToolbarButton::FullScreen: return look::icon::FullScreen;
        case ToolbarButton::Gif: return look::icon::Gif;
        case ToolbarButton::Folder: return folderChosen ? look::icon::Folder : look::icon::Clipboard;
        case ToolbarButton::Panel: return look::icon::Panel;
        case ToolbarButton::Delay: return look::icon::Delay;
        case ToolbarButton::Settings: return look::icon::Settings;
        default: return look::icon::Leave;
    }
}

// Buttons of one kind stand together, with a line between the kinds.
int kindOf(ToolbarButton button) {
    return button <= ToolbarButton::Gif ? 0 : button == ToolbarButton::Folder ? 1 : button == ToolbarButton::Close ? 3 : 2;
}

Rect middleOf(const Rect& place, int size) {
    const int left = place.left + (place.width() - size) / 2;
    const int top = place.top + (place.height() - size) / 2;
    return {left, top, left + size, top + size};
}

}  // namespace

std::vector<ToolbarButton> toolbarButtons(const Settings& settings, bool folderChosen) {
    std::vector<ToolbarButton> buttons{ToolbarButton::Rectangle, ToolbarButton::Freeform, ToolbarButton::Window,
                                       ToolbarButton::FullScreen};
    const auto add = [&](bool wanted, ToolbarButton button) {
        if (wanted) {
            buttons.push_back(button);
        }
    };
    add(settings.gifButton, ToolbarButton::Gif);
    add(settings.folderButton || folderChosen, ToolbarButton::Folder);
    add(settings.panelButton, ToolbarButton::Panel);
    add(settings.delayButton, ToolbarButton::Delay);
    add(settings.settingsButton, ToolbarButton::Settings);
    add(true, ToolbarButton::Close);
    return buttons;
}

ToolbarStyle pickedStyle() noexcept {
    return {.isLikeWindows = false};
}

ToolbarStyle windowsStyle(bool isHighContrast) noexcept {
    return {.isLikeWindows = true, .hasEdgeOutside = isHighContrast};
}

std::wstring nameOf(const ToolbarLayout::ButtonPlace& button) {
    switch (button.button) {
        case ToolbarButton::Rectangle: return std::wstring(text(Text::RectangleSnip));
        case ToolbarButton::Freeform: return std::wstring(text(Text::FreeformSnip));
        case ToolbarButton::Window: return std::wstring(text(Text::WindowSnip));
        case ToolbarButton::FullScreen: return std::wstring(text(Text::FullScreenSnip));
        case ToolbarButton::Gif: return std::wstring(text(Text::RecordGif));
        case ToolbarButton::Folder: return button.words.empty() ? std::wstring(text(Text::ClipboardOnly)) : text(Text::WhereSnipsGo, {button.words});
        case ToolbarButton::Panel: return std::wstring(text(Text::PanelButton));
        case ToolbarButton::Delay: return std::wstring(text(Text::DelayButton));
        case ToolbarButton::Settings: return std::wstring(text(Text::Settings));
        default: return std::wstring(text(Text::Close));
    }
}

std::wstring keyOf(ToolbarButton button) {
    return button == ToolbarButton::Panel   ? std::wstring(text(Text::TabKey))
           : button == ToolbarButton::Close ? std::wstring(text(Text::EscKey))
                                            : std::wstring{};
}

ToolbarLayout layOutToolbar(const std::vector<ToolbarButton>& buttons, const ToolbarState& state,
                            const ToolbarStyle& style, unsigned dpi, int textPercent, const MeasureWords& measure) {
    const auto px = [&](int size) { return look::scaled(size, dpi); };
    const int button = px(sizes::Button);
    const int line = px(look::LineWidth);
    const int underline = px(sizes::ChosenUnderline);

    ToolbarLayout layout;
    layout.iconSize = px(sizes::Icon);
    layout.arrowSize = px(sizes::Arrow);
    layout.fontSize = look::scaledText(look::font::Body, dpi, textPercent);
    const int edge = style.hasEdgeOutside ? look::contrastEdge(layout.fontSize) : 0;
    layout.fromTop = std::max(0, look::scaled(sizes::FromTop, dpi) - edge);
    layout.isLikeWindows = style.isLikeWindows;

    int x = 0;
    for (const ToolbarButton each : buttons) {
        if (!layout.buttons.empty() && kindOf(layout.buttons.back().button) != kindOf(each)) {
            const int half = px(sizes::SeparatorHeight) / 2;
            layout.separators.push_back({x, button / 2 - half, x + line, button / 2 + half});
            x += line;
        }
        ToolbarLayout::ButtonPlace place{.button = each,
                                         .place = {x, 0, x + button, button},
                                         .glyph = glyphOf(each, state.folder.has_value()),
                                         .isChosen = each == state.chosen || (state.records && each == ToolbarButton::Gif)};
        place.icon = middleOf(place.place, layout.iconSize);
        if (each == ToolbarButton::Folder) {
            // While snips are only copied, the icon says it all.
            place.words = state.folder.value_or(std::wstring{});
            const int gap = px(place.words.empty() ? sizes::BesideWords / 2 : sizes::BesideWords);
            const int most = look::scaledText(sizes::MostWords, dpi, textPercent);
            constexpr int OneLine = 1 << 14;  // never so long that it is broken into two
            const int width = place.words.empty() ? 0 : std::min(most, measure(place.words, layout.fontSize, OneLine).width + gap / 2);
            if (width > 0) {
                place.wordsPlace = {place.icon.right + gap, 0, place.icon.right + gap + width, button};
            }
            const int arrow = std::max(place.icon.right, place.wordsPlace.right) + gap;
            place.arrow = {arrow, (button - layout.arrowSize) / 2, arrow + layout.arrowSize,
                           (button + layout.arrowSize) / 2};
            // As much room after the arrow as before the icon.
            place.place.right = place.arrow.right + place.icon.left - x;
        }
        const bool savesHere = each == ToolbarButton::Folder && state.folder;
        if (savesHere || (place.isChosen && !style.isLikeWindows)) {
            place.underline = {x, button - underline, place.place.right, button};
        }
        x = place.place.right;
        layout.buttons.push_back(std::move(place));
    }
    layout.size = {x + 2 * edge, button + 2 * edge};
    for (ToolbarLayout::ButtonPlace& each : layout.buttons) {
        for (Rect* const part : {&each.place, &each.icon, &each.underline, &each.wordsPlace, &each.arrow}) {
            *part = part->empty() ? *part : part->moved(edge, edge);
        }
    }
    for (Rect& separator : layout.separators) {
        separator = separator.moved(edge, edge);
    }
    return layout;
}

NoteLayout layOutNote(std::wstring words, int widest, unsigned dpi, int textPercent, const MeasureWords& measure) {
    const int beside = look::scaled(look::note::Beside, dpi);
    const int above = look::scaled(look::note::Above, dpi);
    const int fontSize = look::scaledText(look::font::Body, dpi, textPercent);
    const Size room = measure(words, fontSize, widest - 2 * beside);
    return {.size = {room.width + 2 * beside, room.height + 2 * above},
            .fontSize = fontSize,
            .place = {beside, above, beside + room.width, above + room.height},
            .words = std::move(words)};
}

}  // namespace snip::ui

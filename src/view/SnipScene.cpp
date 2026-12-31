#include "view/SnipScene.h"

#include "core/Panel.h"
#include "theme/Look.h"

#include <algorithm>
#include <utility>

namespace snip::view {

using ui::ToolbarButton;
using Do = SnipScene::Wish::Do;

namespace {

std::vector<Rect> areasOf(const std::vector<SnipScene::Screen>& screens) {
    std::vector<Rect> areas;
    for (const auto& screen : screens) {
        areas.push_back(screen.area);
    }
    return areas;
}

ToolbarButton buttonFor(SnipKind kind) noexcept {
    switch (kind) {
        case SnipKind::Freeform: return ToolbarButton::Freeform;
        case SnipKind::Window: return ToolbarButton::Window;
        case SnipKind::FullScreen: return ToolbarButton::FullScreen;
        default: return ToolbarButton::Rectangle;
    }
}

// The same few words are asked for with every move of the mouse, and only their numbers change.
ui::MeasureWords remembering(ui::MeasureWords measure) {
    struct Known {
        std::wstring words;
        int fontSize;
        int width;
        ui::Size size;
    };
    return [measure = std::move(measure), known = std::vector<Known>{}](std::wstring_view words, int fontSize,
                                                                        int width) mutable {
        const auto found = std::ranges::find_if(known, [&](const Known& each) {
            return each.fontSize == fontSize && each.width == width && each.words == words;
        });
        if (found != known.end()) {
            return found->size;
        }
        const ui::Size size = measure(words, fontSize, width);
        known.push_back({.words = std::wstring(words), .fontSize = fontSize, .width = width, .size = size});
        return size;
    };
}

// What can't be in the exact middle is one pixel further to the right, as Windows' own toolbar.
int leftInMiddle(const Rect& screen, int width) {
    return screen.left + (screen.width() - width + 1) / 2;
}

}  // namespace

SnipScene::SnipScene(Facts facts)
    : facts_(std::move(facts)),
      choosing_(SnipKind::Rectangle, areasOf(facts_.screens), facts_.windows, facts_.pointer),
      home_(screenAt(choosing_.pointer())) {
    facts_.measure = remembering(std::move(facts_.measure));
    layOutToolbar();
}

// ---- the mouse

void SnipScene::moveTo(Point at) {
    choosing_.moveTo(at);
    const int away = look::scaled(look::tip::Drag, home_.dpi);
    const bool isDrag = pressedOnTip_ && !pressedPart_ && !Rect{at.x, at.y, at.x + 1, at.y + 1}.grown(away).contains(*pressedOnTip_);
    if (isDrag && (kind() == SnipKind::Rectangle || kind() == SnipKind::Freeform)) {
        // Whoever drags there wants what lies below it, from where the button went down.
        choosing_.moveTo(*pressedOnTip_);
        tip_.reset();
        pressedOnTip_.reset();
        press();
        choosing_.moveTo(at);
    }
}

void SnipScene::press() {
    focused_.reset();  // whoever takes the mouse is done with the keys
    showsHelp_ = false;
    if (isOnTip()) {
        pressedOnTip_ = pointer();
        pressedPart_ = hoveredPart();
        return;
    }
    tip_.reset();
    if (isOnToolbar()) {
        pressed_ = hoveredButton();
    } else {
        pressedAt_ = pointer();
        choosing_.press();
    }
}

std::optional<SnipScene::Wish> SnipScene::release() {
    if (std::exchange(pressedOnTip_, std::nullopt)) {
        const auto part = std::exchange(pressedPart_, std::nullopt);
        return part && part == hoveredPart() ? pressTip(*part) : std::nullopt;
    }
    if (choosing_.isDrawing()) {
        const bool isClick = pressedAt_ == pointer();
        if (facts_.isRecording && isClick && kind() == SnipKind::Rectangle) {
            choosing_.setKind(SnipKind::Window);
            choosing_.press();
        }
        choosing_.release();
        return std::nullopt;
    }
    // Moving away from a button before letting go takes the click back.
    const auto button = std::exchange(pressed_, std::nullopt);
    return button && button == hoveredButton() ? choose(*button) : std::nullopt;
}

std::optional<SnipScene::Wish> SnipScene::pressTip(ui::TipLayout::Part part) {
    tip_.reset();
    return part == ui::TipLayout::Part::Button ? std::optional(Wish{.what = Do::ChooseFolder}) : std::nullopt;
}

std::optional<SnipScene::Wish> SnipScene::pressRight() {
    if (isOnTip()) {
        return std::nullopt;
    }
    showsHelp_ = false;
    tip_.reset();
    if (isOnToolbar()) {
        return Wish{.what = Do::ToolbarMenu, .below = {pointer().x, pointer().y, pointer().x, pointer().y}};
    }
    choosing_.leave();
    return std::nullopt;
}

// ---- the keys

std::optional<SnipScene::Wish> SnipScene::act(const KeyAction& action) {
    using Kind = KeyAction::Kind;
    const bool hadHelp = std::exchange(showsHelp_, false);
    tip_.reset();
    switch (action.kind) {
        case Kind::Help:
            // Windows' own tool has none of the keys that it speaks of.
            showsHelp_ = !hadHelp && showsToolbar() && lookOf(facts_.settings) != Look::LikeWindows;
            return std::nullopt;
        // These work everywhere, also in the middle of a drag.
        case Kind::Folder: return Wish{.what = Do::ChooseNumber, .number = action.folder};
        case Kind::ExplorerFolder: return Wish{.what = Do::ExplorerFolder};
        case Kind::Again:
            if (choosing_.isDrawing()) {
                return std::nullopt;  // that area is wanted now
            }
            if (!facts_.last) {
                return Wish{.what = Do::SayNoLastArea};
            }
            choosing_.takeAgain(*facts_.last);
            return std::nullopt;
        default: break;
    }
    if (focused_) {
        return actInToolbar(action.kind);
    }
    // Without a panel of its own, Tab does what it does everywhere in Windows.
    const bool hasPanel = lookOf(facts_.settings) != Look::LikeWindows;
    if (action.kind == Kind::Panel && hasPanel) {
        facts_.settings.showPanel = !facts_.settings.showPanel;
        return Wish{.what = Do::KeepPanel, .number = facts_.settings.showPanel ? 1 : 0};
    }
    if ((action.kind == Kind::Toolbar || action.kind == Kind::Panel) && showsToolbar()) {
        const auto chosen = std::ranges::find(toolbar_.buttons, true, &ui::ToolbarLayout::ButtonPlace::isChosen);
        focused_ = static_cast<std::size_t>(chosen == toolbar_.buttons.end() ? 0 : chosen - toolbar_.buttons.begin());
        return std::nullopt;
    }
    (void)choosing_.act(action.kind, action.isRepeat);
    return std::nullopt;
}

std::optional<SnipScene::Wish> SnipScene::actInToolbar(KeyAction::Kind action) {
    using Kind = KeyAction::Kind;
    switch (action) {
        case Kind::Panel:  // Tab
        case Kind::Right: moveFocus(1); return std::nullopt;
        case Kind::Left: moveFocus(-1); return std::nullopt;
        case Kind::Choose: return choose(*focused_);
        case Kind::Close:
        case Kind::Toolbar: focused_.reset(); return std::nullopt;
        default: return std::nullopt;
    }
}

void SnipScene::moveFocus(int by) noexcept {
    const int count = static_cast<int>(toolbar_.buttons.size());
    focused_ = static_cast<std::size_t>((static_cast<int>(*focused_) + by + count) % count);
}

// ---- the toolbar

std::optional<SnipScene::Wish> SnipScene::choose(std::size_t button) {
    const auto kindIs = [&](SnipKind kind) {
        choosing_.setKind(kind);
        facts_.isRecording = facts_.isRecording && kind != SnipKind::Freeform;  // a GIF has straight sides
        focused_.reset();  // the arrow keys are for the area now
        layOutToolbar();
        return std::nullopt;
    };
    const Rect corner = toolbarPlace();
    const Rect below = toolbar_.buttons[button].place.moved(corner.left, corner.top);
    switch (toolbar_.buttons[button].button) {
        case ToolbarButton::Rectangle: return kindIs(SnipKind::Rectangle);
        case ToolbarButton::Freeform: return kindIs(SnipKind::Freeform);
        case ToolbarButton::Window: return kindIs(SnipKind::Window);
        case ToolbarButton::FullScreen:
            // There is nothing left to choose, so it is taken at once, as in Windows' own tool.
            choosing_.setKind(SnipKind::FullScreen);
            (void)choosing_.act(KeyAction::Kind::Choose, false);
            return std::nullopt;
        case ToolbarButton::Gif:
            if (!facts_.isRecording && kind() == SnipKind::Freeform) {
                choosing_.setKind(SnipKind::Rectangle);
            }
            facts_.isRecording = !facts_.isRecording;
            focused_.reset();
            layOutToolbar();
            return std::nullopt;
        case ToolbarButton::Folder: return Wish{.what = Do::FolderMenu, .below = below};
        case ToolbarButton::Panel:
            facts_.settings.showPanel = !facts_.settings.showPanel;
            return Wish{.what = Do::KeepPanel, .number = facts_.settings.showPanel ? 1 : 0};
        case ToolbarButton::Delay: return Wish{.what = Do::DelayMenu, .number = facts_.isRecording ? 1 : 0, .below = below};
        case ToolbarButton::Settings: return Wish{.what = Do::OpenSettings};
        default: choosing_.leave(); return std::nullopt;
    }
}

void SnipScene::layOutToolbar() {
    toolbar_ = ui::layOutToolbar(ui::toolbarButtons(facts_.settings, facts_.folder.has_value()),
                                 {.chosen = buttonFor(kind()), .records = facts_.isRecording, .folder = facts_.folder}, facts_.style, home_.dpi,
                                 facts_.textPercent, facts_.measure);
}

void SnipScene::setFolder(std::optional<std::wstring> name) {
    // The button may come or go, and its words change the width of the bar.
    const auto focused = focused_ ? std::optional(toolbar_.buttons[*focused_].button) : std::nullopt;
    facts_.folder = std::move(name);
    layOutToolbar();
    if (focused) {
        const auto found = std::ranges::find(toolbar_.buttons, *focused, &ui::ToolbarLayout::ButtonPlace::button);
        focused_ = found == toolbar_.buttons.end() ? 0 : static_cast<std::size_t>(found - toolbar_.buttons.begin());
    }
    pressed_.reset();
    tip_.reset();  // the button that it points at may be elsewhere, and a folder is chosen
}

void SnipScene::offerFolder() {
    const auto button = std::ranges::find(toolbar_.buttons, ToolbarButton::Folder, &ui::ToolbarLayout::ButtonPlace::button);
    const bool isBusy = !showsToolbar() || showsHelp_ || focused_ || pressed_ || facts_.isRecording || state() != Choosing::State::Open;
    if (isBusy || button == toolbar_.buttons.end()) {
        return;
    }
    const Rect bar = toolbarPlace();
    tip_ = ui::layOutTip({.at = {bar.left + (button->place.left + button->place.right) / 2, bar.bottom},
                          .screen = home_.area,
                          .title = Text::SeveralTitle,
                          .words = Text::SeveralHint,
                          .button = Text::ChooseFolder,
                          .dpi = home_.dpi,
                          .textPercent = facts_.textPercent},
                         facts_.measure);
}

Rect SnipScene::toolbarPlace() const noexcept {
    const Rect& screen = home_.area;
    // Too long for a small screen, it starts at the left, so that the kinds can still be reached.
    const int left = std::max(screen.left, leftInMiddle(screen, toolbar_.size.width));
    const int top = screen.top + toolbar_.fromTop;
    return {left, top, left + toolbar_.size.width, top + toolbar_.size.height};
}

// A mouse that is thrown to the edge of the screen above a button means that button.
Point SnipScene::belowEdge(Point at) const noexcept {
    return {at.x, home_.area.contains(at) ? std::max(at.y, home_.area.top + toolbar_.fromTop) : at.y};
}

bool SnipScene::isOnToolbar() const noexcept {
    return showsToolbar() && toolbarPlace().contains(belowEdge(pointer()));
}

std::optional<std::size_t> SnipScene::hoveredButton() const noexcept {
    const Rect corner = toolbarPlace();
    const Point at = belowEdge(pointer());
    return isOnToolbar() ? ui::buttonAt(toolbar_.buttons, {at.x - corner.left, at.y - corner.top})
                         : std::nullopt;
}

// ---- what there is to see

const SnipScene::Screen& SnipScene::screenAt(Point at) const noexcept {
    static constexpr Screen None{};
    const auto found = std::ranges::find_if(facts_.screens, [&](const Screen& screen) { return screen.area.contains(at); });
    return found != facts_.screens.end() ? *found : facts_.screens.empty() ? None : facts_.screens.front();
}

std::optional<Rect> SnipScene::area() const noexcept {
    // A window lights up under the pointer, but not through the toolbar, also not as the view goes. What was taken
    // stays, wherever the pointer is.
    return (isOnToolbar() || isOnTip()) && state() != Choosing::State::Done ? std::nullopt : choosing_.area();
}

std::optional<Point> SnipScene::guides() const noexcept {
    // Only an area has edges to line up with something.
    const bool wanted = facts_.settings.guideLines && kind() == SnipKind::Rectangle && !isOnToolbar() && !isOnTip();
    return wanted ? std::optional(pointer()) : std::nullopt;
}

SnipScene::Note SnipScene::note(std::wstring words) const {
    const Rect& screen = home_.area;
    Note note{.place = {}, .layout = ui::layOutNote(std::move(words), screen.width(), home_.dpi, facts_.textPercent, facts_.measure)};
    const auto [width, height] = note.layout.size;
    const int left = leftInMiddle(screen, width);
    const int top = toolbarPlace().bottom + look::scaled(look::note::FromToolbar, home_.dpi);
    note.place = {left, top, left + width, top + height};
    return note;
}

std::vector<ui::KeyMeaning> SnipScene::helpKeys() const {
    std::vector<ui::KeyMeaning> keys{{.key = L"R", .meaning = Text::AgainHelp}};
    if (facts_.settings.showPanel && hasColor()) {
        keys.push_back({.key = L"C", .meaning = Text::ColorHelp});
    }
    keys.push_back({.key = std::wstring(text(Text::NumberKeys)), .meaning = Text::NumberHelp});
    keys.push_back({.key = L"0", .meaning = Text::ClipboardOnly});
    keys.push_back({.key = L"E", .meaning = Text::ExplorerHelp});
    return keys;
}

std::optional<ui::HelpLayout> SnipScene::help() const {
    if (!showsHelp_) {
        return std::nullopt;
    }
    const Shortcut& gif = facts_.settings.gifKeys;
    return ui::layOutHelp({.toolbar = toolbar_,
                           .toolbarPlace = toolbarPlace(),
                           .screen = home_.area,
                           .gifKeys = gif.isOn ? keysOf(gif) : std::wstring{},
                           .keys = helpKeys(),
                           .dpi = home_.dpi,
                           .textPercent = facts_.textPercent},
                          facts_.measure);
}

std::optional<SnipScene::Panel> SnipScene::panel(const ColorsAround& colorsAround) const {
    if (!facts_.settings.showPanel || isOnToolbar() || isOnTip() || !colorsAround) {
        return std::nullopt;
    }
    ui::PanelFacts facts;
    facts.position = pointer();
    facts.folder = facts_.folder;
    if (const auto chosen = area()) {
        facts.area = ui::Size{chosen->width(), chosen->height()};
    }
    Colors colors{};
    colorsAround(pointer(), colors);
    std::ranges::transform(colors, facts.pixels.begin(), [](std::uint32_t color) { return look::rgb(color); });

    const Screen& screen = screenAt(pointer());
    Panel panel{.layout = ui::layOutPanel(facts_.settings, facts, screen.dpi, facts_.textPercent, facts_.measure)};
    const int width = panel.layout.size.width;
    if (width == 0) {
        return std::nullopt;  // there is nothing to say, or not yet
    }
    // It stands where it has room for everything, so that it only grows downward and nothing in it moves.
    const int height = panel.layout.size.height + panel.layout.comes;
    const auto px = [&](int size) { return look::scaled(size, screen.dpi); };
    if (panel.layout.isMinimal) {
        panel.place = placePanel(screen.area, pointer(), width, height,
                                 {px(look::panel::MinimalBeside) - look::EdgeWidth, px(look::panel::MinimalBelow) - look::EdgeWidth});
        panel.layout.isOnBright = isBright(panel.place, colorsAround);
        return panel;
    }
    const int away = px(look::panel::FromPointer);
    panel.place = facts_.settings.panelInCorner
                      ? placePanelInCorner(screen.area, pointer(), width, height,
                                           px(look::panel::FromScreenEdge))
                      : placePanel(screen.area, pointer(), width, height, {away, away});
    panel.place.bottom -= panel.layout.comes;
    return panel;
}

// Outside the area the screen is dimmed so much that nothing there is bright.
bool SnipScene::isBright(const Rect& place, const ColorsAround& colorsAround) const {
    const Point middle{(place.left + place.right) / 2, (place.top + place.bottom) / 2};
    const auto shown = kind() == SnipKind::Freeform ? std::nullopt : area();
    if (!shown || !shown->contains(middle)) {
        return false;
    }
    int bright = 0;
    int all = 0;
    for (const int x : {(place.left + middle.x) / 2, middle.x, (middle.x + place.right) / 2}) {
        for (const int y : {(place.top + middle.y) / 2, (middle.y + place.bottom) / 2}) {
            Colors colors{};
            colorsAround({x, y}, colors);
            for (const std::uint32_t color : colors) {
                const look::Color there = look::rgb(color);
                bright += look::contrast(there, look::rgb(0x000000)) > look::contrast(there, look::rgb(0xFFFFFF)) ? 1 : 0;
                ++all;
            }
        }
    }
    return 2 * bright > all;
}

std::optional<SnipScene::Wish> SnipScene::copyColor(const ColorsAround& colorsAround) {
    showsHelp_ = false;
    tip_.reset();
    if (!hasColor() || !panel(colorsAround)) {
        return std::nullopt;
    }
    Colors colors{};
    colorsAround(pointer(), colors);
    choosing_.leave();
    return Wish{.what = Do::CopyColor, .number = static_cast<int>(colors[colors.size() / 2] & 0xFFFFFF)};
}

}  // namespace snip::view

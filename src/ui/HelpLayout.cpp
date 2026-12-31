#include "ui/HelpLayout.h"

#include "theme/Look.h"

#include <algorithm>

namespace snip::ui {

namespace {

namespace sizes = look::help;

constexpr int OneLine = 1 << 14;  // never so long that it is broken into two

// Puts words and keys side by side, all of them around the same height.
class Row {
public:
    Row(HelpLayout& layout, const HelpFacts& facts, const MeasureWords& measure, int middle)
        : layout_(layout), facts_(facts), measure_(measure), middle_(middle) {}

    // Those that end at `x` begin further to the left. Returns where the next one goes.
    int words(std::wstring words, int x, bool endsThere) const {
        const Size size = measure_(words, layout_.fontSize, OneLine);
        const int left = endsThere ? x - size.width : x;
        const int top = middle_ - size.height / 2;
        layout_.words.push_back({.place = {left, top, left + size.width, top + size.height}, .words = std::move(words)});
        return endsThere ? left : left + size.width;
    }
    void key(std::wstring words, int x, bool endsThere) const {
        const Size size = sizeOfKey(words, layout_.keySize, facts_.dpi, measure_);
        const int left = endsThere ? x - size.width : x;
        const int top = middle_ - size.height / 2;
        layout_.keys.push_back({.place = {left, top, left + size.width, top + size.height}, .words = std::move(words)});
    }

    [[nodiscard]] static Size sizeOfKey(const std::wstring& words, int fontSize, unsigned dpi, const MeasureWords& measure) {
        const Size size = measure(words, fontSize, OneLine);
        return {size.width + 2 * look::scaled(sizes::InKey, dpi), std::max(size.height + 2 * look::scaled(look::LineWidth, dpi), look::scaled(sizes::Key, dpi))};
    }

private:
    HelpLayout& layout_;
    const HelpFacts& facts_;
    const MeasureWords& measure_;
    int middle_;
};

// Returns how far down they reach.
int placeNames(HelpLayout& layout, const HelpFacts& facts, const MeasureWords& measure) {
    const auto px = [&](int size) { return look::scaled(size, facts.dpi); };
    const int high = measure(L"0", layout.fontSize, OneLine).height;
    const int step = high + px(sizes::BetweenNames);
    const int top = facts.toolbarPlace.bottom + px(sizes::FromToolbar);
    const int first = facts.toolbarPlace.bottom + px(sizes::FirstName);
    const auto middleOf = [&](const ToolbarLayout::ButtonPlace& button) { return facts.toolbarPlace.left + (button.place.left + button.place.right) / 2; };

    // From the outside in, on both sides
    const auto& buttons = facts.toolbar.buttons;
    const auto folder = std::ranges::find(buttons, ToolbarButton::Folder, &ToolbarLayout::ButtonPlace::button);
    const auto isBefore = [](const ToolbarLayout::ButtonPlace& button) { return button.button < ToolbarButton::Folder; };
    int left = first;
    for (const auto& button : buttons) {
        if (!isBefore(button)) {
            break;
        }
        const int x = middleOf(button);
        layout.lines.push_back({x, top, x + layout.line, left + layout.line});
        layout.lines.push_back({x - px(sizes::Arm), left, x, left + layout.line});
        const Row row(layout, facts, measure, left);
        const int next = row.words(nameOf(button), x - px(sizes::Arm + sizes::BesideArm), true);
        if (button.button == ToolbarButton::Gif && !facts.gifKeys.empty()) {
            row.key(facts.gifKeys, next - px(sizes::BesideKey), true);
        }
        left += step;
    }
    int right = first;
    for (auto button = buttons.rbegin(); button != buttons.rend() && button->button > ToolbarButton::Folder; ++button) {
        const int x = middleOf(*button);
        layout.lines.push_back({x, top, x + layout.line, right + layout.line});
        layout.lines.push_back({x + layout.line, right, x + layout.line + px(sizes::Arm), right + layout.line});
        const Row row(layout, facts, measure, right);
        const int next = row.words(nameOf(*button), x + layout.line + px(sizes::Arm + sizes::BesideArm), false);
        if (std::wstring key = keyOf(button->button); !key.empty()) {
            row.key(std::move(key), next + px(sizes::BesideKey), false);
        }
        right += step;
    }
    int y = std::max(left, right);
    if (folder != buttons.end()) {
        const int x = middleOf(*folder);
        y += px(sizes::AboveFolder);
        layout.lines.push_back({x, top, x + layout.line, y - px(sizes::BelowLine)});
        for (const Text each : {Text::FolderHelp, Text::FolderHelpMore}) {
            const std::wstring words(text(each));
            const Size size = measure(words, layout.fontSize, OneLine);
            layout.words.push_back({.place = {x - size.width / 2, y, x - size.width / 2 + size.width, y + size.height},
                                    .words = words,
                                    .isQuiet = each == Text::FolderHelpMore});
            y += size.height;
        }
    }
    return y;
}

void placeKeys(HelpLayout& layout, const HelpFacts& facts, int below, const MeasureWords& measure) {
    const auto px = [&](int size) { return look::scaled(size, facts.dpi); };
    int keys = 0;
    int words = 0;
    int high = 0;
    for (const KeyMeaning& each : facts.keys) {
        const Size key = Row::sizeOfKey(each.key, layout.keySize, facts.dpi, measure);
        const Size meaning = measure(text(each.meaning), layout.fontSize, OneLine);
        keys = std::max(keys, key.width);
        words = std::max(words, meaning.width);
        high = std::max({high, key.height, meaning.height});
    }
    const int step = high + px(sizes::BetweenKeys);
    const int width = 2 * px(sizes::ListBeside) + keys + px(sizes::AfterKey) + words;
    const int height = 2 * px(sizes::ListAbove) + static_cast<int>(facts.keys.size()) * step - px(sizes::BetweenKeys);
    const int left = facts.screen.left + (facts.screen.width() - width) / 2;
    // On a small screen with large text it stands lower, clear of the names, as far as there is room.
    const int top = std::min(std::max(facts.screen.bottom - px(sizes::ListFromBottom) - height, below + px(sizes::BetweenKeys)), facts.screen.bottom - height);
    layout.ground = {left, top, left + width, top + height};
    int middle = top + px(sizes::ListAbove) + high / 2;
    for (const KeyMeaning& each : facts.keys) {
        const Row row(layout, facts, measure, middle);
        const int x = left + px(sizes::ListBeside) + keys;
        row.key(each.key, x, true);
        (void)row.words(std::wstring(text(each.meaning)), x + px(sizes::AfterKey), false);
        middle += step;
    }
}

}  // namespace

HelpLayout layOutHelp(const HelpFacts& facts, const MeasureWords& measure) {
    HelpLayout layout;
    layout.fontSize = look::scaledText(look::font::Body, facts.dpi, facts.textPercent);
    layout.keySize = look::scaledText(look::font::Small, facts.dpi, facts.textPercent);
    layout.line = look::scaled(look::LineWidth, facts.dpi);
    const int below = placeNames(layout, facts, measure);
    placeKeys(layout, facts, below, measure);

    // So far everything was on the desktop.
    layout.place = layout.ground;
    const auto everywhere = [&layout](const auto& what) {
        std::ranges::for_each(layout.lines, what);
        std::ranges::for_each(layout.words, [&](HelpLayout::Words& each) { what(each.place); });
        std::ranges::for_each(layout.keys, [&](HelpLayout::Key& each) { what(each.place); });
        what(layout.ground);
    };
    everywhere([&](const Rect& each) { layout.place = layout.place.united(each); });
    layout.place = layout.place.grown(look::EdgeWidth);  // around the words
    everywhere([&](Rect& each) { each = each.moved(-layout.place.left, -layout.place.top); });
    return layout;
}

std::wstring spoken(const std::vector<KeyMeaning>& keys) {
    std::wstring all;
    for (const KeyMeaning& each : keys) {
        all += (all.empty() ? L"" : L", ") + text(Text::KeyAndMeaning, {each.key, text(each.meaning)});
    }
    return all;
}

}  // namespace snip::ui

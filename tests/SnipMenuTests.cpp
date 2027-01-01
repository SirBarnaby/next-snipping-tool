// The menu of a snip or a GIF: what is in it, in which order, and which keys do the same.

#include "Check.h"
#include "core/SnipMenu.h"

#include <algorithm>
#include <string>
#include <vector>

using namespace snip;

namespace {

using Do = SnipItem::Do;

// As a person sees it: a line for each group, what opens from a line in round brackets, the keys in square ones, and a
// star for what is chosen.
std::wstring shown(const std::vector<SnipItem>& menu) {
    std::wstring result;
    for (std::size_t i = 0; i < menu.size(); ++i) {
        const SnipItem& item = menu[i];
        const bool opens = item.isInside && !menu[i - 1].isInside;
        const bool ends = item.isInside && (i + 1 == menu.size() || !menu[i + 1].isInside);
        std::wstring words = item.words;
        if (const std::size_t tab = words.find(L'\t'); tab != std::wstring::npos) {
            words = words.substr(0, tab) + L" [" + words.substr(tab + 1) + L"]";
        }
        result += opens ? L" (" : i == 0 ? L"" : item.startsGroup ? L" | " : L", ";
        result += words + (item.isChosen ? L"*" : L"") + (ends ? L")" : L"");
    }
    return result;
}
#define CHECK_MENU(facts, expected)                                                   \
    do {                                                                              \
        const std::wstring itIs = shown(snipMenu(facts));                             \
        if (itIs != (expected)) {                                                     \
            std::fprintf(stderr, "line %d, the menu is: %ls\n", __LINE__, itIs.c_str()); \
        }                                                                             \
        CHECK(itIs == (expected));                                                    \
    } while (false)

SnipFacts unsaved() { return {.canRead = true, .savesTo = L"Receipts", .pinKeys = L"Win+Shift+D", .saveKeys = L"Win+Shift+F"}; }
SnipFacts saved() { return {.canRead = true, .isSaved = true, .folders = {L"Client work", L"Receipts"}}; }
SnipFacts onPin(SnipFacts facts, const SnipFacts::Pin& pin = {}) {
    facts.pin = pin;
    facts.pinKeys.clear();
    return facts;
}

void isTheSameOnBoth() {
    CHECK_MENU(unsaved(), L"Copy, Copy text, Pin [Win+Shift+D], Draw | Save to Receipts [Win+Shift+F], Save as | Share, Print, Open with | Settings");
    CHECK_MENU(onPin(unsaved()),
               L"Copy [Ctrl+C], Copy text, Draw | Save to Receipts [Win+Shift+F], Save as [Ctrl+S] | Share, Print [Ctrl+P], Open with | "
               L"Border (None, Thin*, Thick), Shadow* | Settings | Close [Esc]");
    CHECK_MENU(saved(), L"Copy, Copy text, Pin, Draw | Save as, Move to another folder (Client work, Receipts | Choose a folder...), Open folder | "
                        L"Share, Print, Open with | Delete | Settings");
    CHECK_MENU(onPin(saved(), {.isActualSize = false, .canHaveBorder = false, .frame = {.hasShadow = false}, .pins = 3}),
               L"Copy [Ctrl+C], Copy text, Draw | Save as [Ctrl+Shift+S], Move to another folder (Client work, Receipts | Choose a folder...), Open folder | "
               L"Share, Print [Ctrl+P], Open with | Delete | Actual size [Ctrl+0], Shadow | Settings | Close [Esc], Close all pins");
}

void leavesOutWhatCantBeDone() {
    CHECK_MENU(SnipFacts{.isThere = false}, L"Settings");
    // A pin of a GIF that couldn't be made can still be closed.
    CHECK_MENU(onPin({.isThere = false}), L"Border (None, Thin*, Thick), Shadow* | Settings | Close [Esc]");
    // Without a list there is nothing to choose from, so the line itself opens Windows' window.
    const auto alone = snipMenu({.isSaved = true});
    const auto move = std::ranges::find(alone, Do::Move, &SnipItem::what);
    CHECK(move != alone.end() && move->number == 0 && !(move + 1)->isInside);
    // A GIF, and one that is still being finished
    SnipFacts gif{.isGif = true, .isPlaying = true, .canRead = true, .canEdit = true, .isSaved = true};
    CHECK_MENU(onPin(gif), L"Pause [Spacebar] | Copy [Ctrl+C], Edit | Save as [Ctrl+Shift+S], Move to another folder, Open folder | Share, Open with | Delete | "
                           L"Border (None, Thin*, Thick), Shadow* | Settings | Close [Esc]");
    gif.isPlaying = false;
    gif.canEdit = false;
    CHECK(shown(snipMenu(onPin(gif))).starts_with(L"Play [Spacebar] | Copy [Ctrl+C] | Save as"));
    CHECK_MENU((SnipFacts{.isGif = true, .isFinishing = true, .savesTo = L"Receipts"}), L"Copy, Pin | Save to Receipts | Settings");
    CHECK_MENU((SnipFacts{.isGif = true, .isFinishing = true}), L"Copy, Pin | Settings");  // it has a folder already
    const auto border = snipMenu(onPin({}, {.frame = {.border = 3}}));
    const auto chosen = std::ranges::find_if(border, [](const SnipItem& item) { return item.what == Do::Border && item.isChosen; });
    CHECK(chosen != border.end() && chosen->words == L"Thick" && chosen->number == 3);
}

// Keys and words come from the same place, so neither can promise what the other doesn't do.
void knowsItsKeys() {
    const auto what = [](const SnipFacts& facts, char key, bool isShift = false) {
        const auto item = itemFor(snipMenu(facts), static_cast<std::uint8_t>(key), isShift);
        return item ? std::optional(item->what) : std::nullopt;
    };
    CHECK(what(onPin(unsaved()), 'C') == Do::Copy && what(onPin(unsaved()), 'P') == Do::Print && !what(onPin(unsaved()), 'C', true));
    // Ctrl+S is Save where a folder is chosen for all snips, and asks for a place otherwise. With a file there is nothing to save.
    CHECK(what(onPin(unsaved()), 'S') == Do::SaveAs && what(onPin(unsaved()), 'S', true) == Do::SaveAs);
    SnipFacts chosen = onPin(unsaved());
    chosen.isFolderChosen = true;
    CHECK(what(chosen, 'S') == Do::Save && what(chosen, 'S', true) == Do::SaveAs);
    CHECK(shown(snipMenu(chosen)).find(L"Save to Receipts [Ctrl+S], Save as [Ctrl+Shift+S]") != std::wstring::npos);
    CHECK(!what(onPin(saved()), 'S') && what(onPin(saved()), 'S', true) == Do::SaveAs);
    CHECK(!what(onPin(saved()), '0') && what(onPin(saved(), {.isActualSize = false}), '0') == Do::ActualSize);
    CHECK(!what(onPin({.isGif = true}), 'P') && !what(onPin(saved()), 'X') && !itemFor(snipMenu(saved()), 0, false));
    CHECK(!what(saved(), 'C'));  // a card never has the keys
}

}  // namespace

int main() {
    isTheSameOnBoth();
    leavesOutWhatCantBeDone();
    knowsItsKeys();
    return snip::test::checkResult();
}

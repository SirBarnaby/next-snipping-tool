#include "Check.h"
#include "core/Settings.h"
#include "core/Shortcut.h"

#include <set>
#include <string>

using namespace snip;

namespace {

constexpr std::uint8_t LeftWin = key::LeftWin;
constexpr std::uint8_t LeftShift = 0xA0;
constexpr std::uint8_t LeftCtrl = 0xA2;
constexpr std::uint8_t LeftAlt = 0xA4;

constexpr Shortcut PinKeys{.key = 'D', .win = true, .shift = true};

void knowsWhichKeysNobodyMisses() {
    CHECK(canBeShortcut(PinKeys));
    CHECK(canBeShortcut({.key = '4', .win = true}));
    CHECK(canBeShortcut({.key = 'P', .ctrl = true, .shift = true}));
    CHECK(canBeShortcut({.key = key::F1, .ctrl = true, .alt = true}));
    CHECK(canBeShortcut({.key = key::PrintScreen}));
    CHECK(!canBeShortcut({}));
    CHECK(!canBeShortcut({.key = 'D'}));                                  // typing
    CHECK(!canBeShortcut({.key = 'D', .shift = true}));                   // typing too
    CHECK(!canBeShortcut({.key = 'C', .ctrl = true}));                    // copying, in every program
    CHECK(!canBeShortcut({.key = key::F12, .win = true, .shift = true}));  // Windows keeps it
    CHECK(!canBeShortcut({.key = 0xBC, .win = true}));                    // a comma, but not on every keyboard
    CHECK(!canBeShortcut({.key = LeftShift, .win = true, .ctrl = true}));
}

void writesThemAsPeopleDo() {
    CHECK(keysOf(PinKeys) == L"Win+Shift+D");
    CHECK(keysOf({.key = '7', .win = true, .ctrl = true, .alt = true, .shift = true}) == L"Win+Ctrl+Alt+Shift+7");
    CHECK(keysOf({.key = key::PrintScreen}) == L"PrtScn");
    CHECK(keysOf({.key = key::F24, .ctrl = true, .shift = true}) == L"Ctrl+Shift+F24");
}

void fitsIntoANumber() {
    std::set<std::uint32_t> seen;
    for (const Shortcut& each : {PinKeys, Shortcut{.key = 'D', .ctrl = true, .alt = true}, Shortcut{.key = key::PrintScreen},
                                 Shortcut{.key = 'D', .win = true, .shift = true, .isOn = false}}) {
        const std::uint32_t number = toNumber(each);
        CHECK(seen.insert(number).second);
        CHECK(shortcutFrom(number) == each);
    }
    CHECK(!shortcutFrom(0));
    CHECK(!shortcutFrom('D'));                        // would take a letter away
    CHECK(!shortcutFrom(toNumber(PinKeys) | 0x10000));  // from a version that knows more
    CHECK(!shortcutFrom(0xFFFFFFFF));
}

// Presses keys like a person, and keeps what came of it.
struct Pressing {
    NewKeys::Decision press(std::uint8_t which) {
        const auto decision = keys.hear(event(which, true));
        held.insert(which);
        return keep(decision);
    }
    NewKeys::Decision release(std::uint8_t which) {
        held.erase(which);
        return keep(keys.hear(event(which, false)));
    }
    [[nodiscard]] KeyEvent event(std::uint8_t which, bool down) const {
        const auto isHeld = [&](std::uint8_t other) { return other != which && held.contains(other); };
        return {.key = which, .down = down, .win = isHeld(LeftWin), .shift = isHeld(LeftShift), .ctrl = isHeld(LeftCtrl),
                .alt = isHeld(LeftAlt)};
    }
    NewKeys::Decision keep(const NewKeys::Decision& decision) {
        if (decision.chosen) {
            chosen = decision.chosen;
        }
        return decision;
    }
    NewKeys keys;
    std::set<std::uint8_t> held;
    std::optional<Shortcut> chosen;
};

void hearsNewKeys() {
    Pressing hands;
    CHECK(!hands.press(LeftWin).take && !hands.press(LeftShift).take);  // Windows keeps count of these
    const auto pressed = hands.press('D');
    CHECK(pressed.take && pressed.hideFromStart && !hands.chosen);
    CHECK(hands.press('D').take && !hands.chosen);  // held down, so it repeats
    CHECK(hands.release('D').take);
    CHECK(hands.chosen == PinKeys);
    CHECK(!hands.release(LeftShift).take && !hands.release(LeftWin).take);

    // The last one counts if more than one is pressed.
    hands.press(LeftCtrl);
    hands.press(LeftShift);
    hands.press('A');
    hands.press('B');
    hands.release('A');
    CHECK(hands.chosen == PinKeys);
    hands.release('B');
    CHECK((hands.chosen == Shortcut{.key = 'B', .ctrl = true, .shift = true}));
}

void lettingShiftGoFirstChangesNothing() {
    Pressing hands;
    hands.press(LeftWin);
    hands.press(LeftShift);
    hands.press('D');
    hands.release(LeftShift);
    hands.release(LeftWin);
    hands.release('D');
    CHECK(hands.chosen == PinKeys);
}

void leavesTheWayOutOpen() {
    Pressing hands;
    CHECK(!hands.press(key::Tab).take);
    hands.release(key::Tab);
    CHECK(!hands.press(0x14).take && !hands.press(0xAF).take);  // Caps Lock and louder
    hands.press(LeftAlt);
    CHECK(!hands.press(key::Tab).take && !hands.press(key::F4).take);
    hands.release(LeftAlt);
    hands.press(LeftCtrl);
    hands.press(LeftShift);
    CHECK(!hands.press(key::Escape).take);  // the Task Manager
    hands.release(LeftShift);
    hands.release(LeftCtrl);
    CHECK(!hands.chosen);
    const auto escape = hands.press(key::Escape);
    CHECK(escape.take && escape.isCancelled);
}

void theKeyThatAskedDoesntAnswer() {
    Pressing hands;
    CHECK(hands.press(key::Enter).take);  // still held from pressing the button
    hands.release(key::Enter);
    CHECK(hands.press(key::Space).take);
    hands.release(key::Space);
    CHECK(!hands.chosen);
}

void noTwoStartWithTheSame() {
    const Settings fresh;
    std::set<std::uint32_t> seen;
    for (const ShortcutSetting& each : shortcutSettings()) {
        CHECK(canBeShortcut(fresh.*each.value) && seen.insert(toNumber(fresh.*each.value)).second);
        CHECK(!otherWithSameKeys(fresh, each.value, fresh.*each.value));
    }
    CHECK(seen.size() == 4);
    CHECK(otherWithSameKeys(fresh, &Settings::saveKeys, PinKeys) == &Settings::pinKeys);
    Settings off;
    off.pinKeys.isOn = false;
    CHECK(!otherWithSameKeys(off, &Settings::saveKeys, PinKeys));  // one that is off keeps nobody from it
}

}  // namespace

int main() {
    knowsWhichKeysNobodyMisses();
    writesThemAsPeopleDo();
    fitsIntoANumber();
    hearsNewKeys();
    lettingShiftGoFirstChangesNothing();
    leavesTheWayOutOpen();
    theKeyThatAskedDoesntAnswer();
    noTwoStartWithTheSame();
    return snip::test::checkResult();
}

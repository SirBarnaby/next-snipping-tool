#include "Check.h"
#include "core/SnipKeys.h"

#include <algorithm>
#include <iterator>
#include <set>
#include <utility>
#include <vector>

using namespace std::chrono_literals;
using snip::KeyAction;
using snip::KeyEvent;
using snip::SnipKeys;
using Kind = snip::KeyAction::Kind;

namespace {

constexpr std::uint8_t LeftWin = 0x5B;
constexpr std::uint8_t RightWin = 0x5C;
constexpr std::uint8_t LeftShift = 0xA0;
constexpr std::uint8_t RightShift = 0xA1;
constexpr std::uint8_t LeftCtrl = 0xA2;
constexpr std::uint8_t LeftAlt = 0xA4;
constexpr std::uint8_t VolumeUp = 0xAF;
constexpr std::uint8_t CapsLock = 0x14;
constexpr std::uint8_t Tab = 0x09;
constexpr std::uint8_t Escape = 0x1B;
constexpr std::uint8_t LeftArrow = 0x25;

// A keyboard with the keys that are held, so each test reads like a list of presses.
class Keyboard {
public:
    explicit Keyboard(bool ready = true) : view{.ready = ready, .open = false} {}

    SnipKeys::Decision press(std::uint8_t key, bool extended = false) { return send(key, true, extended); }
    SnipKeys::Decision release(std::uint8_t key, bool extended = false) { return send(key, false, extended); }
    void wait(std::chrono::milliseconds time) { time_ += time; }
    void loseTrack(std::uint8_t key) { held_.erase(key); }  // let go without anyone seeing it

    SnipKeys keys;
    SnipKeys::View view;
    bool numLock = true;
    std::vector<KeyAction> actions;

private:
    SnipKeys::Decision send(std::uint8_t key, bool down, bool extended) {
        const auto held = [&](std::uint8_t other) { return other != key && held_.contains(other); };
        time_ += 10ms;
        const auto decision = keys.hear({.key = key,
                                         .down = down,
                                         .extended = extended,
                                         .numLock = numLock,
                                         .win = held(LeftWin) || held(RightWin),
                                         .shift = held(LeftShift) || held(RightShift),
                                         .ctrl = held(LeftCtrl),
                                         .alt = held(LeftAlt),
                                         .time = time_},
                                        view);
        if (down) {
            held_.insert(key);
        } else {
            held_.erase(key);
        }
        if (decision.action) {
            actions.push_back(*decision.action);
        }
        return decision;
    }

    std::set<std::uint8_t> held_;
    std::chrono::milliseconds time_{};
};

std::vector<Kind> kinds(const Keyboard& keyboard) {
    std::vector<Kind> result;
    std::ranges::transform(keyboard.actions, std::back_inserter(result), &KeyAction::kind);
    return result;
}

void takesTheShortcutInAnyOrder() {
    for (const auto& [first, second] : {std::pair{LeftWin, LeftShift}, {LeftShift, LeftWin}, {RightWin, RightShift}}) {
        Keyboard keyboard;
        CHECK(!keyboard.press(first).take);
        CHECK(!keyboard.press(second).take);
        const auto snip = keyboard.press('S');
        CHECK(snip.take && snip.hideFromStart);
        CHECK(keyboard.release('S').take);
        CHECK(!keyboard.release(second).take);
        CHECK(!keyboard.release(first).take);
        CHECK((kinds(keyboard) == std::vector{Kind::Prepare, Kind::Snip, Kind::Release}));
    }
}

void leavesOtherShortcutsAlone() {
    Keyboard keyboard;
    keyboard.press(LeftWin);
    CHECK(!keyboard.press('S').take);  // Windows' search
    CHECK(!keyboard.release('S').take);
    keyboard.press(LeftShift);
    keyboard.press(LeftCtrl);
    CHECK(!keyboard.press('S').take);
    keyboard.release('S');
    keyboard.release(LeftCtrl);
    CHECK(!keyboard.press('2').take);  // the taskbar, as long as no area is being chosen
    keyboard.release('2');
    keyboard.release(LeftShift);
    keyboard.release(LeftWin);
    CHECK(!keyboard.press('S').take);  // typing
    CHECK(std::ranges::count(kinds(keyboard), Kind::Snip) == 0);
}

void takesOtherKeysInstead() {
    Keyboard keyboard;
    keyboard.view.shortcut = {.key = 'P', .ctrl = true, .alt = true};
    keyboard.press(LeftWin);
    keyboard.press(LeftShift);
    CHECK(!keyboard.press('S').take);  // Windows' own tool
    keyboard.release('S');
    keyboard.release(LeftShift);
    keyboard.release(LeftWin);
    CHECK(keyboard.actions.empty());
    keyboard.press(LeftCtrl);
    CHECK(!keyboard.press(LeftAlt).take);
    const auto snip = keyboard.press('P');
    CHECK(snip.take && snip.hideFromStart);  // or letting Alt go would open a menu
    CHECK((kinds(keyboard) == std::vector{Kind::Prepare, Kind::Snip}));  // both are still held

    Keyboard oneKey;
    oneKey.view.shortcut = {.key = snip::key::PrintScreen};
    const auto print = oneKey.press(snip::key::PrintScreen);
    CHECK(print.take && !print.hideFromStart);
    CHECK((kinds(oneKey) == std::vector{Kind::Snip}));

    Keyboard off;
    off.view.shortcut.isOn = false;
    off.press(LeftWin);
    off.press(LeftShift);
    CHECK(!off.press('S').take);
    CHECK(off.actions.empty());
}

void givesTheShortcutToWindowsWhenNotReady() {
    Keyboard keyboard(false);
    keyboard.press(LeftWin);
    keyboard.press(LeftShift);
    CHECK(!keyboard.press('S').take);
    CHECK(!keyboard.release('S').take);
    CHECK((kinds(keyboard) == std::vector{Kind::Prepare, Kind::Release}));
}

void makesOneSnipForEachPress() {
    Keyboard keyboard;
    keyboard.press(LeftWin);
    keyboard.press(LeftShift);
    for (int i = 0; i < 20; ++i) {
        CHECK(keyboard.press('S').take);  // held down, so it repeats
    }
    keyboard.release('S');
    CHECK(std::ranges::count(kinds(keyboard), Kind::Snip) == 1);
    for (int i = 0; i < 4; ++i) {
        keyboard.press('S');
        keyboard.release('S');
    }
    CHECK(std::ranges::count(kinds(keyboard), Kind::Snip) == 5);
}

void takesItsKeysWhileChoosing() {
    Keyboard keyboard;
    keyboard.press(LeftWin);
    keyboard.press(LeftShift);
    keyboard.press('S');
    keyboard.release('S');
    keyboard.view.open = true;
    keyboard.actions.clear();
    for (const char key : {'0', '2', '9', 'E', 'R', 'C'}) {
        const auto decision = keyboard.press(static_cast<std::uint8_t>(key));
        CHECK(decision.take && decision.hideFromStart);
        CHECK(keyboard.release(static_cast<std::uint8_t>(key)).take);
    }
    CHECK(keyboard.press(Tab).take);
    keyboard.release(Tab);
    CHECK(keyboard.press(snip::key::F1).take);  // and not Windows' own help, while Win is still held
    keyboard.release(snip::key::F1);
    keyboard.release(LeftShift);
    keyboard.release(LeftWin);
    const auto alone = keyboard.press('3');  // also without Win
    CHECK(alone.take && !alone.hideFromStart);
    keyboard.release('3');

    CHECK((keyboard.actions == std::vector<KeyAction>{{Kind::Folder, 0},
                                                      {Kind::Folder, 2},
                                                      {Kind::Folder, 9},
                                                      {Kind::ExplorerFolder},
                                                      {Kind::Again},
                                                      {Kind::Color},
                                                      {Kind::Panel},
                                                      {Kind::Help},
                                                      {Kind::Release},  // Win and Shift, not the view
                                                      {Kind::Folder, 3}}));
}

void keepsAKeyUntilItIsLetGo() {
    Keyboard keyboard;
    keyboard.view.open = true;
    CHECK(keyboard.press(Escape).take);
    keyboard.view.open = false;            // it closed the view
    CHECK(keyboard.press(Escape).take);    // a repeat must not reach the program behind it
    CHECK(keyboard.release(Escape).take);
    CHECK(!keyboard.press(Escape).take);   // the next one is not ours
    CHECK((kinds(keyboard) == std::vector{Kind::Close}));
}

void readsTheNumberPad() {
    Keyboard keyboard;
    keyboard.view.open = true;
    keyboard.press(0x62);  // 2 with Num Lock on
    keyboard.release(0x62);
    // Win+Shift is still held: Windows lets go of Shift for a moment and sends End for 1.
    keyboard.press(0x23);
    keyboard.release(0x23);
    CHECK((keyboard.actions == std::vector<KeyAction>{{Kind::Folder, 2}, {Kind::Folder, 1}}));

    keyboard.actions.clear();
    keyboard.press(LeftArrow, true);  // the arrow keys are no digits
    keyboard.release(LeftArrow, true);
    keyboard.numLock = false;
    keyboard.press(LeftArrow);  // nor is the pad with Num Lock off
    keyboard.press(LeftArrow);  // and arrows repeat
    CHECK((kinds(keyboard) == std::vector{Kind::Left, Kind::Left, Kind::Left}));
}

void recoversWhenLettingGoWasMissed() {
    Keyboard keyboard;
    keyboard.press(LeftWin);
    keyboard.press(LeftShift);
    keyboard.press('S');
    keyboard.loseTrack('S');
    keyboard.wait(2s);
    keyboard.press('S');
    CHECK(std::ranges::count(kinds(keyboard), Kind::Snip) == 2);

    keyboard.keys.forget();  // as after unlocking
    keyboard.press('S');
    CHECK(std::ranges::count(kinds(keyboard), Kind::Snip) == 3);
}

void preparesOnceAndCancels() {
    Keyboard keyboard;
    keyboard.press(LeftWin);
    keyboard.press(LeftShift);
    keyboard.press(LeftShift);  // repeats
    keyboard.press(LeftShift);
    keyboard.release(LeftShift);
    keyboard.release(LeftWin);
    CHECK((kinds(keyboard) == std::vector{Kind::Prepare, Kind::Release}));

    keyboard.actions.clear();
    keyboard.press(LeftWin);
    keyboard.press(LeftShift);
    keyboard.press('M');  // another shortcut
    keyboard.release('M');
    keyboard.press(LeftShift);  // still held, so not a new start
    CHECK((kinds(keyboard) == std::vector{Kind::Prepare, Kind::Release}));
}

void keepsTypingAwayFromTheProgramUnderneath() {
    Keyboard keyboard;
    keyboard.press('A');  // held since before the view opened
    keyboard.view.open = true;
    CHECK(!keyboard.press('A').take);
    CHECK(!keyboard.release('A').take);

    CHECK(keyboard.press('Q').take);
    CHECK(keyboard.release('Q').take);
    keyboard.press(LeftCtrl);
    CHECK(keyboard.press('V').take);  // would paste underneath
    keyboard.release('V');
    keyboard.release(LeftCtrl);
    CHECK((kinds(keyboard) == std::vector{Kind::Unused, Kind::Unused}));
}

void leavesWindowsItsOwnKeys() {
    Keyboard keyboard;
    keyboard.view.open = true;
    CHECK(!keyboard.press(VolumeUp).take);
    keyboard.release(VolumeUp);
    CHECK(!keyboard.press(CapsLock).take);
    keyboard.release(CapsLock);
    keyboard.press(LeftAlt);
    CHECK(!keyboard.press(Tab).take);  // switches programs
    keyboard.release(Tab);
    keyboard.release(LeftAlt);
    keyboard.press(LeftCtrl);
    keyboard.press(LeftShift);
    CHECK(!keyboard.press(Escape).take);  // Task Manager
    keyboard.release(Escape);
    keyboard.release(LeftShift);
    keyboard.release(LeftCtrl);
    keyboard.press(LeftWin);
    CHECK(!keyboard.press('L').take);  // locks the PC
}

void noticesWhenTheViewHangs() {
    snip::ViewWatch watch;
    const auto isOpen = [&](std::uint32_t answered, std::chrono::milliseconds now) {
        const SnipKeys::View view = watch.view(true, true, answered, now);
        CHECK(view.ready == view.open);  // both or none
        return view.open;
    };
    CHECK(isOpen(0, 0ms));
    CHECK(watch.asked(Kind::Unused, 1000ms) == 1);
    CHECK(isOpen(0, 1400ms));
    CHECK(!isOpen(0, 1500ms));
    CHECK(isOpen(1, 1600ms));  // it answered after all

    // Slow but alive: each answer starts the wait again.
    (void)watch.asked(Kind::Unused, 2000ms);
    (void)watch.asked(Kind::Unused, 2100ms);
    (void)watch.asked(Kind::Unused, 2200ms);
    CHECK(isOpen(2, 2400ms));
    CHECK(isOpen(3, 2800ms));
    CHECK(!isOpen(3, 3300ms));
    CHECK(isOpen(4, 3400ms));
    CHECK(isOpen(4, 99000ms));
    CHECK(!watch.isWaiting(4) && !watch.isStuck(4, 99000ms));

    (void)watch.asked(Kind::Unused, 100000ms);
    CHECK(watch.isWaiting(4));
    CHECK(!watch.isStuck(4, 102900ms));
    CHECK(watch.isStuck(4, 103000ms));
    CHECK(!watch.isStuck(5, 103100ms));
}

void aForgottenAnswerDoesNoHarm() {
    snip::ViewWatch watch;
    (void)watch.asked(Kind::Prepare, 0ms);  // never answered by itself
    const std::uint32_t second = watch.asked(Kind::Release, 100ms);
    CHECK(!watch.isWaiting(second));
    CHECK(watch.view(true, false, second, 5000ms).ready && !watch.isStuck(second, 5000ms));
}

void keysRightAfterTheShortcutAreOurs() {
    snip::ViewWatch watch;
    CHECK(!watch.view(true, false, 0, 0ms).open);
    const std::uint32_t snip = watch.asked(Kind::Snip, 0ms);
    CHECK(watch.view(true, false, 0, 5ms).open);  // the view hasn't got to it yet
    const std::uint32_t number = watch.asked(Kind::Folder, 5ms);
    CHECK(watch.view(true, true, snip, 9ms).open);
    CHECK(watch.view(true, true, number, 12ms).open);
    CHECK(!watch.view(true, false, number, 900ms).open);  // closed again

    (void)watch.asked(Kind::Snip, 1000ms);
    CHECK(!watch.view(true, false, 3, 1010ms).open);  // it refused, and says so
    (void)watch.asked(Kind::Snip, 2000ms);
    CHECK(!watch.view(true, false, 3, 2600ms).open);  // it hangs
}

}  // namespace

int main() {
    keepsTypingAwayFromTheProgramUnderneath();
    leavesWindowsItsOwnKeys();
    noticesWhenTheViewHangs();
    aForgottenAnswerDoesNoHarm();
    keysRightAfterTheShortcutAreOurs();
    takesTheShortcutInAnyOrder();
    leavesOtherShortcutsAlone();
    takesOtherKeysInstead();
    givesTheShortcutToWindowsWhenNotReady();
    makesOneSnipForEachPress();
    takesItsKeysWhileChoosing();
    keepsAKeyUntilItIsLetGo();
    readsTheNumberPad();
    recoversWhenLettingGoWasMissed();
    preparesOnceAndCancels();
    return snip::test::checkResult();
}

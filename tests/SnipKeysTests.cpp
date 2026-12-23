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
        CHECK((kinds(keyboard) == std::vector{Kind::Prepare, Kind::Snip}));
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
    for (const char key : {'0', '2', '9', 'E'}) {
        const auto decision = keyboard.press(static_cast<std::uint8_t>(key));
        CHECK(decision.take && decision.hideFromStart);
        CHECK(keyboard.release(static_cast<std::uint8_t>(key)).take);
    }
    CHECK(keyboard.press(Tab).take);
    keyboard.release(Tab);
    keyboard.release(LeftShift);
    keyboard.release(LeftWin);
    const auto alone = keyboard.press('3');  // also without Win
    CHECK(alone.take && !alone.hideFromStart);
    keyboard.release('3');

    CHECK((keyboard.actions == std::vector<KeyAction>{{Kind::Folder, 0},
                                                      {Kind::Folder, 2},
                                                      {Kind::Folder, 9},
                                                      {Kind::ExplorerFolder},
                                                      {Kind::Panel},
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
    snip::AnswerWatch watch;
    CHECK(watch.isAnswering(0, 0ms));
    watch.asked(1000ms);
    CHECK(watch.isAnswering(0, 1400ms));
    CHECK(!watch.isAnswering(0, 1500ms));
    CHECK(watch.isAnswering(1, 1600ms));  // it answered after all

    // Slow but alive: each answer starts the wait again.
    watch.asked(2000ms);
    watch.asked(2100ms);
    watch.asked(2200ms);
    CHECK(watch.isAnswering(2, 2400ms));
    CHECK(watch.isAnswering(3, 2800ms));
    CHECK(!watch.isAnswering(3, 3300ms));
    CHECK(watch.isAnswering(4, 3400ms));
    CHECK(watch.isAnswering(4, 99000ms));
    CHECK(!watch.isWaiting(4) && !watch.isStuck(4, 99000ms));

    watch.asked(100000ms);
    CHECK(watch.isWaiting(4));
    CHECK(!watch.isStuck(4, 102900ms));
    CHECK(watch.isStuck(4, 103000ms));
    CHECK(!watch.isStuck(5, 103100ms));}

}  // namespace

int main() {
    keepsTypingAwayFromTheProgramUnderneath();
    leavesWindowsItsOwnKeys();
    noticesWhenTheViewHangs();    takesTheShortcutInAnyOrder();
    leavesOtherShortcutsAlone();
    givesTheShortcutToWindowsWhenNotReady();
    makesOneSnipForEachPress();
    takesItsKeysWhileChoosing();
    keepsAKeyUntilItIsLetGo();
    readsTheNumberPad();
    recoversWhenLettingGoWasMissed();
    preparesOnceAndCancels();
    return snip::test::checkResult();
}

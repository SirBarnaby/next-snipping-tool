// When the process that hands a picture to other programs is over, and what it does until then. Windows' own windows say
// little about that, so most of it follows from what somebody sees on the screen a few times a second.

#include "Check.h"
#include "app/GivingLife.h"

#include <chrono>

using namespace snip;
using namespace snip::app;
using namespace std::chrono_literals;

namespace {

using Life = GivingLife;
using To = Life::To;

// Looks ten times a second for so long, with the same on the screen, and adds up what was to be done.
struct Watched {
    Life life;
    Time now = 100s;
    int keysBack = 0;
    int forward = 0;

    explicit Watched(To to) : life(to, 100s) {}
    void see(const Life::Seen& seen, Time lasts) {
        for (const Time end = now + lasts; now < end && !life.isOver();) {
            now += Life::LookEvery;
            const auto todo = life.look(seen, now);
            keysBack += todo.givesKeysBack;
            forward += todo.comesForward;
        }
    }
};

constexpr Life::Seen Nothing{};
constexpr Life::Seen Clear{.isClearInFront = true};
constexpr Life::Seen Sharing{.isSharingInFront = true};

void endsAfterSharing() {
    {
        Watched one(To::Share);
        one.see(Clear, 700ms);
        one.life.askedForPicture();
        one.see(Sharing, 5min);  // somebody thinks about it
        CHECK(!one.life.isOver() && one.keysBack == 0);
        one.life.shared(true, one.now);
        one.see(Nothing, 50s);
        CHECK(!one.life.isOver());  // the other app may still be reading
        one.see(Nothing, 11s);
        CHECK(one.life.isOver() && !one.life.hasFailed());
    }
    {
        Watched canceled(To::Share);
        canceled.life.askedForPicture();
        canceled.see(Sharing, 2s);
        canceled.life.shared(false, canceled.now);
        canceled.see(Nothing, 200ms);
        CHECK(canceled.life.isOver() && !canceled.life.hasFailed());
    }
}

// Windows doesn't tell if that was before it had asked for the picture.
void noticesThatItWasClosedEarly() {
    Watched early(To::Share);
    early.see(Clear, 300ms);
    early.see(Sharing, 300ms);
    early.see(Clear, 900ms);
    CHECK(early.keysBack == 0);  // the keys can be there for a moment in between
    early.see(Clear, 200ms);
    CHECK(early.keysBack == 1 && !early.life.isOver());
    early.see(Nothing, 61s);
    CHECK(early.life.isOver() && !early.life.hasFailed());

    // An app was chosen, and its own window comes and goes. The picture has to stay until that is done.
    Watched chosen(To::Share);
    chosen.see(Sharing, 1s);
    chosen.life.askedForPicture();
    chosen.life.targetChosen();
    chosen.see(Clear, 2s);
    CHECK(chosen.keysBack >= 1);
    chosen.see(Nothing, 20min);
    CHECK(!chosen.life.isOver());
    chosen.see(Nothing, 11min);  // it never said anything
    CHECK(chosen.life.isOver() && !chosen.life.hasFailed());
}

void tellsIfNothingComes() {
    Watched never(To::Share);
    never.see(Clear, 5s);
    never.see(Nothing, 9s);  // the person uses another program meanwhile, which is no window for sharing
    CHECK(!never.life.isOver());
    never.see(Nothing, 2s);
    CHECK(never.life.isOver() && never.life.hasFailed() && never.life.hasToTell() && never.keysBack == 0);
    // On a busy PC it is there but hasn't asked yet.
    Watched slow(To::Share);
    slow.see(Sharing, 20s);
    CHECK(!slow.life.isOver());

    Watched broken(To::Print);
    broken.life.couldNotStart();
    CHECK(broken.life.isOver() && broken.life.hasToTell());
    // Setup waits, and a question that nobody answers would hold it up.
    broken.life.endWanted();
    CHECK(broken.life.hasFailed() && !broken.life.hasToTell());
    const auto todo = broken.life.look({.others = 1}, 200s);
    CHECK(!todo.comesForward && !todo.givesKeysBack);
}

void staysWhileItPrints() {
    const auto windows = [](std::size_t count) { return Life::Seen{.others = count}; };
    Watched one(To::Print);
    one.see(Nothing, 3s);
    one.see(windows(1), 10min);
    one.see(windows(2), 10min);  // where to save it, or a message of the printer
    CHECK(one.forward == 1 && !one.life.isOver());
    one.see(Nothing, 55s);
    CHECK(!one.life.isOver());
    one.see(windows(1), 1s);
    one.see(Nothing, 59s);
    CHECK(!one.life.isOver() && one.forward == 1);
    one.see(Nothing, 2s);
    CHECK(one.life.isOver() && !one.life.hasFailed());

    Watched silent(To::Print);  // nothing came, which a printer without questions may do
    silent.see(Nothing, 61s);
    CHECK(silent.life.isOver() && !silent.life.hasFailed());
}

void waitsForTheChosenApp() {
    using Answer = Life::Answer;
    const auto after = [](Answer answer) {
        Watched one(To::OpenWith);
        one.see(Clear, 2h);  // that window says itself when it is closed
        CHECK(!one.life.isOver());
        one.life.openedWith(answer, one.now);
        one.see(Nothing, 200ms);
        return one.life;
    };
    CHECK(!after(Answer::Chosen).isOver());  // it is just being started
    CHECK(after(Answer::Canceled).isOver() && !after(Answer::Canceled).hasFailed());
    CHECK(after(Answer::Failed).isOver() && after(Answer::Failed).hasToTell());
}

void liesInTheMiddle() {
    constexpr Rect Work{0, 0, 1920, 1040};
    CHECK((roomForSharing(std::nullopt, Work, 96) == Rect{660, 200, 1260, 840}));
    CHECK((roomForSharing(Rect{200, 100, 1100, 800}, Work, 96) == Rect{350, 130, 950, 770}));
    CHECK((roomForSharing(Rect{-7, 0, 400, 300}, Work, 96) == Rect{0, 0, 600, 640}));  // whole on the screen
    CHECK((roomForSharing(Rect{1700, 900, 2300, 1300}, Work, 96) == Rect{1320, 400, 1920, 1040}));
    CHECK((roomForSharing(std::nullopt, {-1280, 0, 0, 600}, 144) == Rect{-1090, 0, -190, 600}));  // never larger than the screen
}

}  // namespace

int main() {
    endsAfterSharing();
    noticesThatItWasClosedEarly();
    tellsIfNothingComes();
    staysWhileItPrints();
    waitsForTheChosenApp();
    liesInTheMiddle();
    return snip::test::checkResult();
}

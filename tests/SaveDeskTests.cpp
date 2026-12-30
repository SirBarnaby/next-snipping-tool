#include "Check.h"
#include "EditorSamples.h"
#include "recorder/editor/SaveDesk.h"

#include <chrono>
#include <cstddef>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <vector>

using namespace std::chrono_literals;
using namespace snip::test;
using namespace snip::recorder;
using namespace snip::recorder::editor;
using snip::SaveFailure;
using snip::link::Message;
using snip::recorder::gif::EncodingThreads;
using What = Message::What;
using Task = SaveDesk::Task;
using Failure = SaveDesk::Failure;
using Time = SaveDesk::Time;

namespace {

struct Desk {
    explicit Desk(const std::wstring& place = L"first.gif", bool isPart = false)
        : gif(clip, 777,
              [this] { return std::make_shared<Files::File>(files, ++files->made); }, threads, [] {}, 1ms),
          desk({.recording = 42,
                .recorded = clip,
                .saved = {.place = place, .stamp = 1},
                .isPart = isPart,
                .later = clock.later(),
                .offer =
                    [this](const Clip& offered, std::uint64_t bytes, const std::vector<std::uint64_t>&) {
                        CHECK(bytes > 0);
                        offers.push_back(offered);
                        return SaveDesk::Offer{.edited = {.pictures = 1, .list = offers.size()}, .open = isOffered};
                    }},
               gif, app, [this](const SaveDesk::Outcome& outcome) { told.push_back(outcome); }) {}

    template <typename Holds>
    bool until(Holds holds) {
        return clock.until([this](Time time) { return desk.goOn(time); }, holds);
    }
    bool untilSent(std::size_t count) {
        return until([&] { return app.sent.size() >= count; });
    }
    bool untilTold(std::size_t count) {
        return until([&] { return told.size() >= count; });
    }
    void answer(What what, const std::wstring& place = {}, SaveFailure why = {}) {
        desk.hear({.what = what, .recording = 42, .why = why, .saved = {.place = place, .stamp = 7}});
    }
    // The app couldn't even keep the file.
    void lose(Task task, SaveFailure why) {
        desk.hear({.what = What::GifNotSaved, .recording = 42, .why = why, .isCopy = task == Task::Copy, .isLost = true});
    }
    void sayClipboardIsBusy() { desk.hear({.what = What::GifNotSaved, .recording = 42, .isCopy = true}); }

    Clip clip = recorded();
    std::shared_ptr<Files::Kept> files = std::make_shared<Files::Kept>();
    EncodingThreads threads{2};
    TestClock clock;
    Time& now = clock.now;
    FakeApp app;
    std::vector<SaveDesk::Outcome> told;
    std::vector<Clip> offers;  // for the next editor
    std::shared_ptr<int> isOffered = std::make_shared<int>();
    FinishedGif gif;
    SaveDesk desk;
};

void savesThroughTheApp() {
    Desk desk;
    const Clip edited = withDelay(desk.clip, 9);
    desk.desk.ask(Task::Save, edited);
    desk.desk.ask(Task::Save, edited);  // pressed twice
    CHECK(desk.untilSent(1) && desk.told.empty() && desk.desk.isSaving(edited));
    CHECK((desk.app.sent[0] == Message{.what = What::SaveGif, .recording = 42, .file = L"gif 1",
                                       .saved = {.place = L"first.gif", .stamp = 1}, .edited = {.pictures = 1, .list = 1}}));
    CHECK(desk.offers == std::vector{edited} && desk.isOffered.use_count() == 1);  // the app has taken it
    CHECK(desk.files->given == 1 || desk.files->deleted == 0);
    desk.desk.hear({.what = What::GifSaved, .recording = 7});  // another recording
    CHECK(desk.told.empty());
    desk.answer(What::GifSaved, L"moved.gif");
    CHECK(desk.told.size() == 1 && !desk.told[0].failure && desk.told[0].clip == edited && desk.desk.isAllHandedOver());

    // The next time it says where the app has put it, and an unchanged one isn't saved again.
    desk.desk.ask(Task::Save, edited);
    CHECK(desk.told.size() == 2 && !desk.told[1].failure && desk.app.sent.size() == 1);
    desk.desk.ask(Task::Save, desk.clip);  // everything undone, but the edited one is in its place
    CHECK(desk.untilSent(2) && desk.app.sent[1].saved.place == L"moved.gif" && desk.app.sent[1].saved.stamp == 7);
    CHECK(desk.app.sent[1].file == L"gif 2" && desk.offers.size() == 2 && desk.offers[1] == desk.clip);
    CHECK(!desk.app.sent[0].hides && !desk.app.sent[1].hides);
}

// The app has to know it with the GIF. Until that is saved it needs the changes like any others.
void saysThatSomethingIsHidden() {
    Desk desk;
    Clip hidden = withDelay(desk.clip, 9);
    hidden.hides = true;
    desk.desk.ask(Task::Copy, hidden);
    CHECK(desk.untilSent(1) && !desk.app.sent[0].hides);  // what is saved is still the one before
    desk.answer(What::GifCopied);
    desk.desk.ask(Task::Save, hidden);
    CHECK(desk.untilSent(2) && desk.app.sent[1].hides && desk.offers == std::vector{hidden});
}

void copiesWhatTheAppHas() {
    Desk desk;
    desk.desk.ask(Task::Copy, desk.clip);
    CHECK(desk.untilSent(1));
    CHECK(desk.app.sent[0].what == What::CopyGif && desk.app.sent[0].file.empty() && desk.files->made == 0);
    desk.answer(What::GifCopied);
    CHECK(desk.told.size() == 1 && !desk.told[0].failure && desk.told[0].task == Task::Copy);

    const Clip edited = withDelay(desk.clip, 9);
    desk.desk.ask(Task::Save, edited);
    desk.desk.ask(Task::Copy, edited);  // right after it
    CHECK(desk.untilSent(2) && desk.app.sent[1].what == What::SaveGif);
    desk.answer(What::GifSaved, L"first.gif");
    CHECK(desk.untilSent(3) && desk.app.sent[2].what == What::CopyGif && desk.app.sent[2].file.empty());
    desk.answer(What::GifCopied);
    CHECK(desk.told.size() == 3 && desk.files->made == 1);
    desk.desk.ask(Task::Copy, withDelay(desk.clip, 10));  // which leaves what is saved as it is
    CHECK(desk.untilSent(4) && desk.app.sent[3].file == L"gif 2" && desk.app.sent[3].edited == Message::Edited{});
    CHECK(desk.offers.size() == 1);
}

void saysWhyItWasNotSaved() {
    Desk desk;
    const Clip edited = withDelay(desk.clip, 9);
    desk.desk.ask(Task::Save, edited);
    CHECK(desk.untilSent(1));
    desk.answer(What::GifNotSaved, {}, SaveFailure::FileInUse);
    CHECK(desk.told.size() == 1 && desk.told[0].failure && desk.told[0].why == SaveFailure::FileInUse);
    CHECK(desk.desk.isAllHandedOver());
    // The app tries again by itself. When it works, the clip is saved after all.
    desk.answer(What::GifSaved, L"later.gif");
    CHECK(desk.told.size() == 2 && !desk.told[1].failure && desk.told[1].clip == edited);
    desk.answer(What::GifSaved, L"later.gif");
    CHECK(desk.told.size() == 2);

    desk.files->full = true;
    desk.desk.ask(Task::Save, withDelay(desk.clip, 10));
    CHECK(desk.untilTold(3) && desk.told[2].failure && desk.told[2].why == SaveFailure::DiskFull);
    CHECK(desk.app.sent.size() == 1);
}

void startsTheAppIfItIsGone() {
    Desk desk;
    desk.app.there = false;
    desk.desk.ask(Task::Save, withDelay(desk.clip, 9));
    CHECK(desk.untilSent(1) && desk.app.started == 1);
    desk.answer(What::GifSaved, L"first.gif");
    CHECK(desk.told.size() == 1 && !desk.told[0].failure);

    Desk without;
    without.app.there = without.app.startsWell = false;
    const Time start = without.now;
    without.desk.ask(Task::Save, withDelay(without.clip, 9));
    CHECK(without.untilTold(1) && without.told[0].failure && !without.told[0].why);
    CHECK(without.now - start >= 10s && without.now - start < 12s && without.app.started == 1);
    CHECK(without.files->given == 0);  // it is still ours
}

// The window is hidden, so the app has to say it.
void complainsToTheApp() {
    Desk desk;
    desk.app.there = false;
    desk.desk.ask(Task::Complain, desk.clip, SaveFailure::DiskFull);
    CHECK(desk.untilTold(1) && !desk.told[0].failure && desk.app.started == 1 && desk.files->made == 0);
    CHECK((desk.app.sent.at(0) == Message{.what = What::GifNotSaved, .recording = 42, .why = SaveFailure::DiskFull,
                                          .saved = {.place = L"first.gif", .stamp = 1}}));

    desk.app.there = desk.app.startsWell = false;
    desk.desk.ask(Task::Complain, desk.clip, SaveFailure::DiskFull);
    CHECK(desk.untilTold(2) && desk.told[1].failure == Failure::Reaching && desk.desk.isAllHandedOver());
}

// The app is to copy the GIF it has, but somebody has moved that file.
void writesWhatTheAppHasNoMore() {
    Desk desk;
    desk.desk.ask(Task::Copy, desk.clip);
    CHECK(desk.untilSent(1) && desk.app.sent[0].file.empty());
    desk.lose(Task::Copy, SaveFailure::FolderGone);
    CHECK(desk.told.empty() && desk.untilSent(2));
    CHECK(desk.app.sent[1].what == What::CopyGif && desk.app.sent[1].file == L"gif 1");
    desk.answer(What::GifCopied);
    CHECK(desk.told.size() == 1 && !desk.told[0].failure);
    desk.desk.ask(Task::Save, desk.clip);  // nothing was changed, but it isn't there either
    CHECK(desk.untilSent(3) && desk.app.sent[2].what == What::SaveGif && !desk.app.sent[2].file.empty());

    desk.answer(What::GifSaved, L"new.gif");
    desk.desk.ask(Task::Copy, withDelay(desk.clip, 9));
    CHECK(desk.untilSent(4));
    desk.lose(Task::Copy, SaveFailure::DiskFull);  // with a file of its own there is nothing left to try
    CHECK(desk.told.size() == 3 && desk.told[2].failure == Failure::Writing && desk.told[2].why == SaveFailure::DiskFull);
}

void takesBackWhatTheAppHasNoRoomFor() {
    Desk desk;
    const Clip edited = withDelay(desk.clip, 9);
    desk.desk.ask(Task::Save, edited);
    CHECK(desk.untilSent(1));
    desk.lose(Task::Copy, SaveFailure::NoPermission);  // about one from before
    CHECK(desk.told.empty());
    desk.lose(Task::Save, SaveFailure::DiskFull);
    CHECK(desk.told.size() == 1 && desk.told[0].failure == Failure::Writing && desk.told[0].why == SaveFailure::DiskFull);
    // The thread that wrote the file lets go of it a moment after it has said so.
    CHECK(desk.until([&] { return desk.files->deleted == 1; }) && desk.files->given == 0 && desk.desk.isAllHandedOver());
    desk.answer(What::GifSaved, L"another.gif");  // the app doesn't try this one again
    CHECK(desk.told.size() == 1 && desk.desk.saved().place == L"first.gif");
    desk.desk.ask(Task::Save, edited);
    CHECK(desk.untilSent(2));
    desk.answer(What::GifSaved, L"first.gif");
    CHECK(desk.told.size() == 2 && !desk.told[1].failure && desk.until([&] { return desk.files->given == 1; }));
}

// The file is all right, so it isn't written once more.
void saysThatTheClipboardIsBusy() {
    Desk desk;
    desk.desk.ask(Task::Copy, desk.clip);
    CHECK(desk.untilSent(1) && desk.app.sent[0].file.empty());
    desk.sayClipboardIsBusy();
    CHECK(desk.told.size() == 1 && desk.told[0].failure == Failure::Saving && !desk.told[0].why && desk.files->made == 0);
    // While one waits to be saved, news about a copy isn't about that.
    desk.desk.ask(Task::Save, withDelay(desk.clip, 9));
    CHECK(desk.untilSent(2));
    desk.sayClipboardIsBusy();
    CHECK(desk.told.size() == 1 && desk.desk.isSaving());
}

void savesAnUnchangedGifThatHasNoFile() {
    Desk desk{L""};
    desk.desk.ask(Task::Save, desk.clip);
    CHECK(desk.untilSent(1) && desk.app.sent[0].file == L"gif 1");
    desk.answer(What::GifSaved, L"first.gif");
    desk.desk.ask(Task::Save, desk.clip);
    CHECK(desk.told.size() == 2 && desk.app.sent.size() == 1);
}

void savesWhereThePersonWants() {
    Desk desk{L""};
    CHECK(!desk.desk.hasPlace());
    desk.desk.saveAs(desk.clip, L"D:\\one.gif");
    CHECK(desk.desk.hasPlace() && desk.untilSent(1) && desk.app.sent[0].target == L"D:\\one.gif" && desk.app.sent[0].file == L"gif 1");
    // Saved once more before the app has answered, so it still has to go there.
    const Clip edited = withDelay(desk.clip, 9);
    desk.desk.ask(Task::Save, edited);
    desk.answer(What::GifSaved, L"D:\\one.gif");
    CHECK(desk.untilSent(2) && desk.app.sent[1].target == L"D:\\one.gif");
    desk.answer(What::GifSaved, L"D:\\one.gif");
    desk.desk.ask(Task::Save, withDelay(desk.clip, 10));
    CHECK(desk.untilSent(3) && desk.app.sent[2].target.empty() && desk.app.sent[2].saved.place == L"D:\\one.gif");
    desk.answer(What::GifSaved, L"D:\\one.gif");
    // Another file of the same GIF, although nothing has changed.
    desk.desk.saveAs(withDelay(desk.clip, 10), L"D:\\two.gif");
    CHECK(desk.untilSent(4) && desk.app.sent[3].target == L"D:\\two.gif" && !desk.app.sent[3].file.empty());
    desk.answer(What::GifNotSaved, {}, SaveFailure::DriveGone);
    CHECK(desk.told.back().failure == Failure::Saving);
    desk.desk.ask(Task::Save, edited);  // and not to a drive that isn't there
    CHECK(desk.untilSent(5) && desk.app.sent[4].target.empty());
    desk.answer(What::GifSaved, L"D:\\one.gif");
    // While the app is gone the place is still right.
    desk.app.takes = false;
    desk.desk.saveAs(edited, L"D:\\three.gif");
    CHECK(desk.until([&] { return desk.told.back().failure == Failure::Reaching; }));
    desk.app.takes = true;
    desk.desk.ask(Task::Copy, withDelay(desk.clip, 12));
    desk.desk.ask(Task::Save, edited);
    CHECK(desk.untilSent(6) && desk.app.sent[5].target.empty());
    desk.answer(What::GifCopied);
    CHECK(desk.untilSent(7) && desk.app.sent[6].target == L"D:\\three.gif");
}

// The app has to know it until it has a new GIF, whatever anybody knows about where the old one is.
void saysThatItHadOnlyAPart() {
    for (const wchar_t* const place : {L"", L"first.gif"}) {
        Desk desk{place, true};
        const Clip edited = withDelay(desk.clip, 9);
        desk.desk.ask(Task::Copy, edited);
        CHECK(desk.untilSent(1) && !desk.app.sent[0].isPart);  // which goes over nothing
        desk.answer(What::GifCopied);
        desk.desk.ask(Task::Save, edited);
        CHECK(desk.untilSent(2) && desk.app.sent[1].isPart);
        desk.answer(What::GifNotSaved, {}, SaveFailure::FolderGone);  // the app has it, and tries again
        desk.desk.ask(Task::Save, withDelay(desk.clip, 10));
        CHECK(desk.untilSent(3) && desk.app.sent[2].isPart);
        desk.answer(What::GifSaved, L"first (2).gif");
        desk.desk.ask(Task::Save, withDelay(desk.clip, 11));
        CHECK(desk.untilSent(4) && !desk.app.sent[3].isPart);
    }
    // A copy of the old file is all of it, and still breaks off.
    Desk desk{L"", true};
    desk.desk.ask(Task::Save, desk.clip);
    CHECK(desk.untilSent(1) && !desk.app.sent[0].isPart);
    desk.answer(What::GifSaved, L"first.gif");
    desk.desk.ask(Task::Save, withDelay(desk.clip, 9));
    CHECK(desk.untilSent(2) && desk.app.sent[1].isPart);
}

void knowsWhenItIsNotNeededAnyMore() {
    Desk desk;
    const Clip edited = withDelay(desk.clip, 9);
    CHECK(desk.desk.isAllHandedOver() && !desk.desk.isSaving());
    desk.desk.ask(Task::Save, edited);
    CHECK(desk.desk.isSaving(edited) && !desk.desk.isSaving(desk.clip) && !desk.desk.isAllHandedOver());
    CHECK(desk.untilSent(1) && !desk.desk.isAllHandedOver());  // the app has the file, and may have no room for it
    const Time sent = desk.now;
    CHECK(desk.until([&] { return desk.desk.isAllHandedOver(); }) && desk.desk.isSaving() && desk.told.empty());
    CHECK(desk.now - sent >= 3s && desk.now - sent < 4s);
    desk.desk.ask(Task::Copy, edited);
    CHECK(!desk.desk.isAllHandedOver() && desk.desk.isSaving(edited));
    desk.answer(What::GifSaved, L"first.gif");
    CHECK(desk.untilSent(2) && !desk.desk.isAllHandedOver() && !desk.desk.isSaving());
    desk.answer(What::GifCopied);
    CHECK(desk.desk.isAllHandedOver());
}

void givesUpOnAnAppThatRefuses() {
    Desk desk;
    desk.app.takes = false;
    desk.desk.ask(Task::Save, withDelay(desk.clip, 9));
    CHECK(desk.untilTold(1) && desk.told[0].failure && desk.app.refused == 3 && desk.app.started == 0);
    CHECK(desk.files->given == 0);
    desk.app.takes = true;  // the next try is a new one
    desk.desk.ask(Task::Save, withDelay(desk.clip, 9));
    CHECK(desk.untilSent(1));
}

void givesUpOnAnAppThatNeverAnswers() {
    Desk desk;
    desk.desk.ask(Task::Save, withDelay(desk.clip, 9));
    CHECK(desk.untilSent(1));
    const Time sent = desk.now;
    CHECK(desk.untilTold(1) && desk.told[0].failure && desk.now - sent >= 60s);

    // It was only slow. By then its folder has the new GIF, and the old one isn't there any more.
    desk.answer(What::GifSaved, L"slow.gif");
    CHECK(desk.told.size() == 2 && !desk.told[1].failure && desk.told[1].clip == withDelay(desk.clip, 9));
    desk.desk.ask(Task::Save, desk.clip);
    CHECK(desk.untilSent(2) && desk.app.sent[1].saved.place == L"slow.gif");
    desk.answer(What::GifSaved, L"slow.gif");
    desk.told.clear();
    desk.app.sent.clear();

    desk.desk.ask(Task::Save, withDelay(desk.clip, 10));
    CHECK(desk.untilSent(1));
    const Time again = desk.now;
    desk.app.there = false;  // it dies after it has taken the file
    CHECK(desk.untilTold(1) && desk.told[0].failure && desk.now - again < 1s);
    CHECK(desk.app.started == 0);
}

void doesOneAfterTheOther() {
    Desk desk;
    for (int delay = 10; delay < 14; ++delay) {
        desk.desk.ask(Task::Save, withDelay(desk.clip, delay));
    }
    for (std::size_t i = 0; i < 4; ++i) {
        CHECK(desk.untilSent(i + 1) && desk.app.sent.size() == i + 1);
        desk.answer(What::GifSaved, L"a.gif");
        CHECK(desk.told.size() == i + 1 && desk.told[i].clip == withDelay(desk.clip, 10 + static_cast<int>(i)));
    }
    CHECK(desk.desk.isAllHandedOver());
}

void canGoWhileAGifIsWritten() {
    for (int round = 0; round < 30; ++round) {
        std::deque<std::function<void()>> left;
        {
            Desk desk;
            desk.desk.ask(Task::Save, withDelay(desk.clip, 9));
            if (round % 2 == 0) {
                left = desk.clock.waitForWork();
            }
        }
        for (const auto& each : left) {
            each();  // comes when the desk is gone
        }
    }
}

}  // namespace

int main() {
    savesThroughTheApp();
    saysThatSomethingIsHidden();
    copiesWhatTheAppHas();
    saysWhyItWasNotSaved();
    startsTheAppIfItIsGone();
    complainsToTheApp();
    writesWhatTheAppHasNoMore();
    takesBackWhatTheAppHasNoRoomFor();
    saysThatTheClipboardIsBusy();
    savesAnUnchangedGifThatHasNoFile();
    savesWhereThePersonWants();
    saysThatItHadOnlyAPart();
    knowsWhenItIsNotNeededAnyMore();
    givesUpOnAnAppThatRefuses();
    givesUpOnAnAppThatNeverAnswers();
    doesOneAfterTheOther();
    canGoWhileAGifIsWritten();
    return checkResult();
}

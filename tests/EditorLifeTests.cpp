#include "Check.h"
#include "EditorSamples.h"
#include "recorder/editor/EditorLife.h"

#include <chrono>
#include <cstddef>
#include <exception>
#include <memory>
#include <new>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

using namespace std::chrono_literals;
using namespace snip::test;
using namespace snip::recorder;
using namespace snip::recorder::editor;
using snip::SaveFailure;
using snip::recorder::gif::EncodingThreads;
using What = snip::link::Message::What;
using Task = SaveDesk::Task;
using Answer = EditorLife::Answer;
using Time = EditorLife::Time;

namespace {

class FakeWindow final : public EditorLife::Window {
public:
    void askToSave() override { ++asked; }
    std::optional<std::wstring> choosePlace(const std::wstring& place, bool alsoVideo) override {
        placesBefore.push_back(place);
        offeredVideo = alsoVideo;
        return chosen;
    }
    void saveVideo(const Clip& clip, const std::wstring& file) override { videos.push_back({clip, file}); }
    void hide() override { isShown = false; }
    void freeze() override { isFrozen = true; }
    void show() override {
        isShown = true;
        isFrozen = false;
        ++shown;
    }
    void end() override { hasEnded = true; }
    void tellAboutSaving() override { ++told; }
    void tellCopied() override { ++copied; }

    bool isShown = true;
    bool isFrozen = false;
    bool hasEnded = false;
    int asked = 0;
    std::optional<std::wstring> chosen = L"chosen.gif";  // nothing if that window is canceled
    std::vector<std::wstring> placesBefore;
    bool offeredVideo = false;
    std::vector<std::pair<Clip, std::wstring>> videos;
    int shown = 0;  // again
    int told = 0;
    int copied = 0;
};

struct Editor {
    explicit Editor(const std::wstring& place = L"first.gif", bool hasFolder = false)
        : gif(clip, 777, [this] { return std::make_shared<Files::File>(files, ++files->made); }, threads, [] {}, 1ms),
          life(model,
               {.recording = 42,
                .recorded = clip,
                .saved = {.place = place, .stamp = 1},
                .later = clock.later(),
                .hasFolder = [hasFolder] { return hasFolder; }},
               gif, app, window) {}

    template <typename Holds>
    bool until(Holds holds) {
        return clock.until([this](Time time) { return life.goOn(time); }, holds);
    }
    bool untilSent(std::size_t count) {
        return until([&] { return app.sent.size() >= count; });
    }
    void hear(What what, SaveFailure why = {}) {
        life.hear({.what = what, .recording = 42, .why = why, .saved = {.place = L"saved.gif", .stamp = 7}});
    }
    // The app couldn't even keep the file.
    void lose(Task task, SaveFailure why) {
        life.hear({.what = What::GifNotSaved, .recording = 42, .why = why, .isCopy = task == Task::Copy, .isLost = true});
    }
    void edit() { model.nudge(Setting::Delay, 1); }
    void closeAndSave() {
        life.close();
        life.answered(Answer::Save);
    }

    Clip clip = recorded();
    std::shared_ptr<Files::Kept> files = std::make_shared<Files::Kept>();
    EncodingThreads threads{2};
    TestClock clock;
    FakeApp app;
    FakeWindow window;
    EditorModel model{clip};
    FinishedGif gif;
    EditorLife life;
};

void closesAtOnceWithoutChanges() {
    Editor editor;
    CHECK(!editor.life.canSave());  // it is saved as it is
    editor.life.close();
    CHECK(editor.window.hasEnded && editor.window.asked == 0);
}

void asksAboutChanges() {
    Editor editor;
    editor.edit();
    editor.life.close();
    editor.life.close();  // the question is still open
    CHECK(editor.window.asked == 1 && editor.window.isShown && !editor.window.hasEnded);
    editor.life.answered(Answer::Cancel);
    CHECK(editor.window.isShown && !editor.window.hasEnded && editor.app.sent.empty());
    editor.life.answered(Answer::DontSave);  // nobody has asked
    CHECK(!editor.window.hasEnded);
    editor.life.close();
    editor.life.answered(Answer::DontSave);
    CHECK(editor.window.asked == 2 && editor.window.hasEnded && editor.app.sent.empty());
}

// Only Windows' own window knows where, if the GIF was never saved.
void asksForAPlace() {
    Editor editor(L"");
    CHECK(editor.life.canSave());
    editor.window.chosen.reset();
    editor.life.save();
    CHECK(editor.window.placesBefore == std::vector<std::wstring>{L""} && !editor.life.isBusy());
    editor.edit();
    editor.closeAndSave();  // and it is closed without a place either
    CHECK(editor.window.placesBefore.size() == 2 && editor.window.isShown && !editor.window.hasEnded);
    editor.window.chosen = L"D:\\one.gif";
    editor.life.save();
    CHECK(editor.untilSent(1) && editor.app.sent[0].target == L"D:\\one.gif");
    editor.life.save();  // it is on its way
    editor.hear(What::GifSaved);
    CHECK(editor.window.placesBefore.size() == 3 && !editor.model.hasUnsavedChanges() && !editor.life.canSave());
    editor.life.saveAs();  // always asks, and begins beside the file that is there
    CHECK(editor.window.placesBefore.back() == L"saved.gif" && editor.untilSent(2) && editor.app.sent[1].target == L"D:\\one.gif");

    Editor closed(L"");
    closed.edit();
    closed.closeAndSave();
    CHECK(closed.window.placesBefore.size() == 1 && !closed.window.isShown);
    CHECK(closed.untilSent(1) && closed.app.sent[0].target == L"chosen.gif");
    closed.hear(What::GifSaved);
    CHECK(closed.window.hasEnded && closed.app.sent.size() == 1);

    // With a folder for everything it is still on its way there, and the app knows where.
    Editor early(L"", true);
    early.edit();
    early.closeAndSave();
    CHECK(early.window.placesBefore.empty() && early.untilSent(1) && early.app.sent[0].target.empty());
    early.hear(What::GifSaved);
    CHECK(early.window.hasEnded);
}

void savesHiddenAndEnds() {
    Editor editor;
    editor.edit();
    editor.closeAndSave();
    CHECK(!editor.window.isShown && !editor.window.hasEnded);
    CHECK(editor.untilSent(1) && editor.app.sent[0].what == What::SaveGif);
    CHECK(!editor.window.hasEnded);  // the app may have no room for it
    editor.hear(What::GifSaved);
    CHECK(editor.window.hasEnded && editor.window.shown == 0);

    // The folder is slow, but the app has the file.
    Editor slow;
    slow.edit();
    slow.closeAndSave();
    CHECK(slow.untilSent(1));
    const Time sent = slow.clock.now;
    CHECK(slow.until([&] { return slow.window.hasEnded; }) && slow.clock.now - sent < 4s && slow.window.shown == 0);

    // It has the file and is closed, or tries again later.
    Editor closed;
    closed.edit();
    closed.closeAndSave();
    CHECK(closed.untilSent(1));
    closed.app.there = false;
    CHECK(closed.until([&] { return closed.window.hasEnded; }) && closed.window.shown == 0 && closed.app.started == 0);
    Editor later;
    later.edit();
    later.closeAndSave();
    CHECK(later.untilSent(1));
    later.hear(What::GifNotSaved, SaveFailure::NetworkGone);
    CHECK(later.window.hasEnded && later.window.shown == 0);
}

// The process may not end as long as the changes are only there.
void staysWhenTheAppHasNoRoom() {
    Editor editor;
    editor.edit();
    editor.closeAndSave();
    CHECK(editor.untilSent(1));
    editor.lose(Task::Save, SaveFailure::DiskFull);
    CHECK(!editor.window.hasEnded && !editor.window.isShown);
    CHECK(editor.untilSent(2) && editor.app.sent[1].what == What::GifNotSaved && editor.app.sent[1].why == SaveFailure::DiskFull);
    CHECK(editor.life.comeBack());
    CHECK(editor.window.isShown && editor.model.hasUnsavedChanges() && editor.life.problem()->why == SaveFailure::DiskFull);
    editor.closeAndSave();
    CHECK(editor.untilSent(3) && editor.app.sent[2].what == What::SaveGif);
    editor.hear(What::GifSaved);
    CHECK(editor.window.hasEnded);
}

void holdsUpWindowsWhileChangesWouldBeLost() {
    Editor editor;
    CHECK(!editor.life.holdsUpWindows());
    editor.edit();
    CHECK(editor.life.holdsUpWindows());
    editor.life.close();
    CHECK(editor.window.asked == 1 && editor.life.holdsUpWindows());  // the question is still open
    editor.life.answered(Answer::Save);
    CHECK(editor.window.isShown && editor.window.isFrozen && !editor.window.hasEnded);  // or Windows wouldn't wait
    CHECK(editor.life.holdsUpWindows());  // it asks once more
    CHECK(editor.untilSent(1) && editor.life.holdsUpWindows());
    editor.hear(What::GifSaved);
    CHECK(editor.window.hasEnded && !editor.life.holdsUpWindows());

    // It is being saved, but not there yet.
    Editor saving;
    saving.edit();
    saving.life.save();
    CHECK(saving.life.holdsUpWindows());
    saving.life.close();
    CHECK(saving.window.asked == 0 && saving.window.isShown && saving.window.isFrozen);
    CHECK(saving.untilSent(1));
    saving.lose(Task::Save, SaveFailure::DiskFull);
    // The window is still in view, so it says that itself, and can be used again.
    CHECK(saving.window.isShown && !saving.window.isFrozen && saving.window.shown == 1 && saving.app.sent.size() == 1);
    CHECK(saving.life.problem()->why == SaveFailure::DiskFull && saving.life.holdsUpWindows());

    // The person has thought better of it, and later closes the window as usual.
    Editor stays;
    stays.edit();
    CHECK(stays.life.holdsUpWindows());
    stays.life.close();
    stays.life.answered(Answer::Cancel);
    stays.closeAndSave();
    CHECK(!stays.window.isShown && !stays.window.isFrozen);
    CHECK(!stays.life.holdsUpWindows());  // nobody sees it any more
    stays.life.windowsEnds();
    CHECK(stays.window.hasEnded);
}

void asksNothingWhileTheClipIsBeingSaved() {
    Editor editor;
    editor.edit();
    editor.life.save();
    CHECK(editor.life.isBusy() && !editor.life.canSave());
    editor.life.close();
    CHECK(editor.window.asked == 0 && !editor.window.isShown && !editor.window.hasEnded);
    CHECK(editor.until([&] { return editor.window.hasEnded; }));

    Editor another;
    another.edit();
    another.life.save();
    another.edit();  // goes on after it
    another.life.close();
    CHECK(another.window.asked == 1);
    another.life.answered(Answer::DontSave);
    CHECK(!another.window.isShown && !another.window.hasEnded);  // the first one is still to be saved
    CHECK(another.until([&] { return another.window.hasEnded; }) && another.app.sent.size() == 1);
}

void waitsForACopy() {
    Editor editor;
    editor.life.copy();
    editor.life.close();
    CHECK(!editor.window.isShown && !editor.window.hasEnded);
    CHECK(editor.untilSent(1) && !editor.window.hasEnded);  // it may say that it has no such GIF
    editor.hear(What::GifCopied);
    CHECK(editor.window.hasEnded && editor.window.copied == 1);
}

// The changes were only for the clipboard, so nobody saves them. But they must get there.
void comesBackIfACopyFails() {
    Editor editor;
    editor.edit();
    editor.files->full = true;
    editor.life.copy();
    editor.life.close();
    editor.life.answered(Answer::DontSave);
    CHECK(!editor.window.isShown);
    CHECK(editor.until([&] { return editor.window.isShown; }) && !editor.window.hasEnded && editor.window.copied == 0);
    CHECK(editor.life.problem()->task == Task::Copy && editor.life.problem()->why == SaveFailure::DiskFull);

    Editor refused;
    refused.life.copy();
    CHECK(refused.untilSent(1));
    refused.lose(Task::Copy, SaveFailure::FolderGone);  // the app has no such GIF any more, so the editor writes it
    refused.life.close();
    CHECK(refused.untilSent(2));
    refused.lose(Task::Copy, SaveFailure::NoPermission);
    CHECK(refused.window.isShown && refused.life.problem()->task == Task::Copy);
}

// What is on its way would replace what the person has gone back to.
void asksIfAnOlderVersionIsOnItsWay() {
    Editor editor;
    editor.edit();
    editor.life.save();
    editor.model.run(Command::Undo, editor.clock.now);
    CHECK(!editor.model.hasUnsavedChanges() && editor.life.canSave());
    editor.life.close();
    CHECK(editor.window.asked == 1 && !editor.window.hasEnded);
    editor.life.answered(Answer::Save);
    CHECK(editor.untilSent(1));
    editor.hear(What::GifSaved);
    CHECK(editor.until([&] { return editor.window.hasEnded; }));
    CHECK(editor.app.sent.size() == 2 && editor.app.sent[1].what == What::SaveGif && !editor.app.sent[1].file.empty());
}

void staysHiddenWhenTheDiskIsFull() {
    Editor editor;
    editor.edit();
    editor.files->full = true;
    editor.closeAndSave();
    CHECK(editor.untilSent(1) && editor.app.sent[0].what == What::GifNotSaved);
    CHECK(editor.app.sent[0].why == SaveFailure::DiskFull && editor.app.sent[0].recording == 42);
    CHECK(!editor.window.isShown && !editor.window.hasEnded);

    CHECK(editor.life.comeBack());
    CHECK(editor.window.isShown && editor.window.shown == 1 && editor.model.hasUnsavedChanges());
    CHECK(editor.life.problem() && editor.life.problem()->why == SaveFailure::DiskFull);
    editor.hear(What::EndEditor);  // the card is closed, but the person is here now
    CHECK(!editor.window.hasEnded);

    editor.files->full = false;
    editor.closeAndSave();
    editor.hear(What::EndEditor);  // or it comes late
    CHECK(!editor.window.hasEnded);
    CHECK(editor.until([&] { return editor.window.hasEnded; }) && editor.app.sent.size() == 2);
}

void endsWithTheCard() {
    Editor editor;
    editor.edit();
    editor.files->full = true;
    editor.closeAndSave();
    CHECK(editor.untilSent(1));
    editor.hear(What::EndEditor);
    CHECK(editor.window.hasEnded && editor.window.shown == 0);
}

// The app keeps what it couldn't save and tries again by itself.
void endsWhenALateTryWorks() {
    Editor editor;
    editor.edit();
    editor.life.save();
    CHECK(editor.untilSent(1));
    editor.hear(What::GifNotSaved, SaveFailure::FileInUse);
    editor.hear(What::GifNotSaved, SaveFailure::FileInUse);  // for each of its tries
    CHECK(editor.life.problem() && editor.window.isShown);
    editor.files->full = true;
    editor.closeAndSave();
    CHECK(editor.untilSent(2) && editor.app.sent[1].what == What::GifNotSaved && !editor.window.hasEnded);
    editor.hear(What::GifSaved);  // the first one, which has all changes
    CHECK(editor.until([&] { return editor.window.hasEnded; }) && editor.window.shown == 0);

    // With newer changes it still waits for the person.
    Editor newer;
    newer.edit();
    newer.life.save();
    CHECK(newer.untilSent(1));
    newer.hear(What::GifNotSaved, SaveFailure::FileInUse);
    newer.edit();
    newer.files->full = true;
    newer.closeAndSave();
    CHECK(newer.untilSent(2));
    newer.hear(What::GifSaved);
    CHECK(!newer.window.hasEnded && !newer.window.isShown && newer.model.hasUnsavedChanges());
}

void comesBackIfTheAppIsGone() {
    Editor editor;
    editor.edit();
    editor.app.there = editor.app.startsWell = false;
    editor.closeAndSave();
    CHECK(editor.until([&] { return editor.window.isShown; }) && editor.app.started == 1);
    CHECK(editor.life.problem() && !editor.life.problem()->why && editor.model.hasUnsavedChanges());

    // It says no, although it is there.
    Editor refused;
    refused.edit();
    refused.app.takes = false;
    refused.closeAndSave();
    CHECK(refused.until([&] { return refused.window.isShown; }) && refused.life.problem());

    // Its card was the only way back to us.
    Editor alone;
    alone.edit();
    alone.files->full = true;
    alone.closeAndSave();
    CHECK(alone.untilSent(1));
    alone.app.there = false;
    CHECK(alone.until([&] { return alone.window.isShown; }) && alone.life.problem()->why == SaveFailure::DiskFull);

    // The disk is full, and nobody is there to say so.
    Editor both;
    both.edit();
    both.files->full = true;
    both.app.there = both.app.startsWell = false;
    both.closeAndSave();
    CHECK(both.until([&] { return both.window.isShown; }) && both.life.problem()->why == SaveFailure::DiskFull);
}

// Edit is pressed again. Only a yes may keep the app from starting another editor.
void comesBackUnlessItHasEnded() {
    Editor shown;
    CHECK(shown.life.comeBack() && shown.window.shown == 1);
    shown.life.close();  // nothing was changed
    CHECK(shown.window.hasEnded && !shown.life.comeBack() && shown.window.shown == 1);

    Editor asking;
    asking.edit();
    asking.life.close();
    CHECK(asking.life.comeBack() && asking.window.shown == 1 && asking.life.isAsking());
    asking.life.answered(Answer::DontSave);
    CHECK(asking.window.hasEnded && !asking.life.comeBack() && asking.window.shown == 1);

    // Hidden, while the GIF is on its way. It comes back, and what was about to end it doesn't any more.
    Editor finishing;
    finishing.edit();
    finishing.closeAndSave();
    CHECK(!finishing.window.isShown && finishing.life.comeBack() && finishing.window.isShown);
    CHECK(finishing.untilSent(1));
    finishing.hear(What::GifSaved);
    CHECK(!finishing.window.hasEnded && !finishing.model.hasUnsavedChanges());
    finishing.life.close();
    CHECK(finishing.window.hasEnded && !finishing.life.comeBack());

    // Hidden, because the disk is full.
    Editor waiting;
    waiting.edit();
    waiting.files->full = true;
    waiting.closeAndSave();
    CHECK(waiting.untilSent(1) && !waiting.window.isShown && waiting.life.comeBack() && waiting.window.isShown);

    Editor dropped;
    dropped.edit();
    dropped.files->full = true;
    dropped.closeAndSave();
    CHECK(dropped.untilSent(1));
    dropped.hear(What::EndEditor);
    CHECK(dropped.window.hasEnded && !dropped.life.comeBack());

    Editor shutDown;
    shutDown.edit();
    shutDown.life.windowsEnds();
    CHECK(shutDown.window.hasEnded && !shutDown.life.comeBack() && shutDown.window.shown == 0);
}

void saysWhatWentWrong() {
    Editor editor;
    editor.edit();
    editor.life.save();
    CHECK(editor.untilSent(1));
    editor.hear(What::GifNotSaved, SaveFailure::FileInUse);
    CHECK(editor.window.isShown && editor.life.problem()->why == SaveFailure::FileInUse && editor.model.hasUnsavedChanges());
    const int told = editor.window.told;
    editor.hear(What::GifSaved);  // the app has tried again
    CHECK(!editor.life.problem() && !editor.model.hasUnsavedChanges() && editor.window.told > told);
    CHECK(editor.life.place() == L"saved.gif");

    editor.app.takes = false;
    editor.life.copy();
    CHECK(editor.until([&] { return editor.life.problem().has_value(); }) && editor.life.problem()->task == Task::Copy);
    editor.life.forgetProblem();
    CHECK(!editor.life.problem());
    CHECK(editor.life.comeBack());  // Edit was pressed although the window is there
    CHECK(editor.window.shown == 1);
}

void leavesAnOldFailureToTheApp() {
    Editor editor;
    editor.edit();
    editor.life.save();
    CHECK(editor.untilSent(1));
    editor.edit();
    editor.closeAndSave();
    editor.hear(What::GifNotSaved, SaveFailure::NetworkGone);  // about the first one
    CHECK(!editor.window.isShown && !editor.window.hasEnded);
    CHECK(editor.until([&] { return editor.window.hasEnded; }) && editor.app.sent.size() == 2);
}

}  // namespace

// A video is one more file, and the GIF stays as unsaved as it was.
void savesVideosBesideTheGif() {
    const std::exception_ptr failed = std::make_exception_ptr(std::system_error(std::make_error_code(std::errc::no_space_on_device)));
    const std::wstring file = L"D:\\Work\\Mine.MP4";
    Editor editor;
    editor.edit();
    editor.window.chosen = file;
    editor.life.saveAs();
    CHECK(editor.window.offeredVideo && editor.window.videos.size() == 1 && editor.window.videos[0].second == file);
    CHECK(editor.window.videos[0].first == editor.model.clip() && editor.life.isSavingVideo() && !editor.life.isBusy());
    CHECK(editor.app.sent.empty() && editor.life.place() == L"first.gif" && editor.model.hasUnsavedChanges());
    editor.life.videoEnded(file, failed);
    CHECK(editor.life.problem()->video == file && editor.life.problem()->why == SaveFailure::DiskFull && !editor.life.isSavingVideo());
    editor.life.saveAs();
    editor.life.videoEnded(file, {});
    CHECK(!editor.life.problem());

    // Closing asks about the GIF all the same, and only for a GIF then
    Editor unsaved({});
    unsaved.edit();
    unsaved.window.chosen = file;
    unsaved.life.save();
    unsaved.life.videoEnded(file, {});
    unsaved.window.chosen.reset();
    unsaved.closeAndSave();
    CHECK(unsaved.window.videos.size() == 1 && !unsaved.window.offeredVideo && unsaved.window.isShown && !unsaved.window.hasEnded);
}

// Whoever closes the window gets it all the same, or hears that it failed.
void endsAfterTheVideo() {
    const std::wstring file = L"D:\\Work\\Mine.mp4";
    Editor editor;
    editor.window.chosen = file;
    editor.life.saveAs();
    editor.life.saveAs();
    editor.life.close();
    CHECK(!editor.window.isShown && !editor.window.hasEnded && !editor.life.holdsUpWindows());
    editor.life.videoEnded(file, {});
    CHECK(!editor.window.hasEnded);
    editor.life.videoEnded(file, {});
    CHECK(editor.window.hasEnded && !editor.window.isShown);

    // Windows waits for no program without a window
    Editor inView;
    inView.window.chosen = file;
    CHECK(!inView.life.holdsUpWindows());
    inView.life.saveAs();
    CHECK(inView.life.holdsUpWindows());
    inView.life.close();
    CHECK(inView.window.isShown && inView.window.isFrozen && inView.life.holdsUpWindows());
    inView.life.videoEnded(file, {});
    CHECK(inView.window.hasEnded);

    Editor failing;
    failing.window.chosen = file;
    failing.life.saveAs();
    failing.life.close();
    failing.life.videoEnded(file, std::make_exception_ptr(std::bad_alloc()));
    CHECK(failing.window.isShown && !failing.window.hasEnded && failing.life.problem()->video == file && !failing.life.problem()->why);
    // And a GIF that arrives has nothing to do with that
    failing.life.copy();
    CHECK(failing.untilSent(1));
    failing.hear(What::GifCopied);
    CHECK(failing.life.problem().has_value());
    failing.life.close();
    CHECK(failing.window.hasEnded);
}

int main() {
    savesVideosBesideTheGif();
    endsAfterTheVideo();
    closesAtOnceWithoutChanges();
    asksAboutChanges();
    savesHiddenAndEnds();
    asksForAPlace();
    staysWhenTheAppHasNoRoom();
    holdsUpWindowsWhileChangesWouldBeLost();
    asksNothingWhileTheClipIsBeingSaved();
    waitsForACopy();
    comesBackIfACopyFails();
    asksIfAnOlderVersionIsOnItsWay();
    staysHiddenWhenTheDiskIsFull();
    endsWithTheCard();
    endsWhenALateTryWorks();
    comesBackIfTheAppIsGone();
    comesBackUnlessItHasEnded();
    saysWhatWentWrong();
    leavesAnOldFailureToTheApp();
    return checkResult();
}

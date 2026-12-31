#pragma once

#include "core/Image.h"
#include "core/Rect.h"
#include "core/Saving.h"
#include "core/TrayMenu.h"
#include "link/Message.h"
#include "recorder/RecordingControl.h"
#include "recorder/RecordingSession.h"
#include "ui/Canvas.h"
#include "win/Clock.h"
#include "win/Handle.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace snip::recorder {

// All recordings of the app: the one that runs, those whose GIF is still being finished, and those
// that can be edited. For the main thread of the app. Only rescue() is for others.
class Recordings {
public:
    struct Setup {
        std::filesystem::path folder;           // of our own, for recordings while they are made
        std::filesystem::path editor;           // the program that edits them,
        std::vector<std::wstring> editorWords;  // and its first arguments. The number comes after them
        // From any thread: does something on the main thread, and never before this has returned.
        std::function<void(std::function<void()>)> later;
        // The screen that all of this area is on, for a recording whose area is dragged there. Nothing if
        // there is none. Without this an area stays on the screen where it was at the start.
        std::function<std::optional<ScreenSource>(const Rect& area)> screenOf = {};
        std::wstring apart = {};  // keeps a test away from a running app
        bool isTest = false;      // nothing reaches the screen
    };

    // Why there is no GIF.
    enum class NoGif { NotStarted, NothingRecorded, NotFinished };

    // They all come through `later`. The number is the recording's, by which its editor knows it too.
    struct Events {
        std::function<void()> changed;  // what the tray menu has to say
        // Where the bar of the recording is on the desktop, so that nothing else goes there. Again
        // whenever that changes, and empty once it is gone or can't be seen.
        std::function<void(const Rect& place)> barMoved;
        // It is over and its GIF is being finished. One of the next two follows.
        std::function<void(std::uint64_t number, std::shared_ptr<const Image> still, const Rect& where, RecordingEnd reason)>
            stopped;
        std::function<void(std::uint64_t number, const std::filesystem::path& file)> finished;  // the file is the app's now
        // Without a reason it is one that nobody can do anything about.
        std::function<void(std::uint64_t number, NoGif what, std::optional<SaveFailure> why)> failed;
        // Waits for undoCancel() or forgetCanceled(). No picture if it was canceled before there was one.
        std::function<void(std::uint64_t number, std::shared_ptr<const Image> still, const Rect& where)> canceled;
        // A crash left this GIF behind, and it is whole now. It can't be edited.
        std::function<void(std::uint64_t number, const std::filesystem::path& file, std::shared_ptr<const Image> still)> found;
    };

    struct Wanted {
        Rect area;  // on the desktop that spans all screens, and all of it on the one screen
        bool showsPointer = true;
        int framesPerSecond = 20;
        std::wstring stopShortcut = {};  // for the bar's tooltip
        int updatesPerSecond = 1;        // of the numbers in the bar
    };

    Recordings(Setup setup, Events events);
    // Doesn't wait for GIFs that aren't finished yet. They are left for findLeftBehind().
    ~Recordings();
    Recordings(const Recordings&) = delete;
    Recordings& operator=(const Recordings&) = delete;

    // True if it records now, and otherwise failed() comes. Only one records at a time, while the
    // GIFs of others may still be being finished.
    bool start(const Wanted& wanted, ScreenSource screen);
    // `pressed` is the moment the person did it. False if nothing is being recorded.
    bool stop(Time pressed);

    // What the tray menu offers now, and what became of it.
    [[nodiscard]] std::vector<TrayItem> trayLines() const;
    void trayChosen(int number);

    // Goes on as if it had been stopped. False if it is gone.
    bool undoCancel(std::uint64_t number);
    // The card with Undo is gone, and nothing more is heard of the recording. Does nothing after
    // undoCancel(), because that takes the card away too.
    void forgetCanceled(std::uint64_t number);

    // Once it is finished, and until it was released.
    [[nodiscard]] bool canEdit(std::uint64_t number) const;
    // The editor's process. Null if there is one already, which comes to the front, or if it can't
    // be started.
    [[nodiscard]] Handle openEditor(std::uint64_t number, const link::Message::Saved& saved);
    // What the editor behind that window has made of it, while it waits for the answer to its message.
    // Once the app has the GIF for good it calls the result, and Edit goes on from there. Null if there
    // is nothing to take, and then Edit stays at the version before.
    [[nodiscard]] std::function<void()> takeEdited(std::uint64_t number, HWND from, const link::Message::Edited& edited);
    // The app doesn't need it any more. While its editor is open it stays all the same.
    void release(std::uint64_t number);
    // Whether something is hidden in the GIF that is saved now. If so, everything recorded goes as
    // soon as no editor needs it for its Undo, and canEdit() is false from now on.
    void setHides(std::uint64_t number, bool hides);
    // Takes release() back, for a GIF that the editor has saved since. False if it is gone.
    bool keep(std::uint64_t number);
    // How much of the disk the unedited pictures of a finished one take, with those that an editor has
    // made, and how much is free there. If nobody knows, there is plenty.
    [[nodiscard]] std::uint64_t bytesOf(std::uint64_t number) const;
    [[nodiscard]] std::uint64_t freeBytes() const;

    // For the start of the app: finishes the GIFs that a crash left. Doesn't wait for that.
    void findLeftBehind();

    // For the end of the app: stops what is being recorded, and calls `done` after everything is
    // handed over.
    void finishAll(std::function<void()> done);
    // The same for the end of Windows, where there is no time. Waits at most that long and handles
    // no messages. The app has to do what came through `later` after this. True if that is all.
    bool finishWithin(std::chrono::milliseconds longest);

    // For the watchdog, on any thread, while the main thread hangs: stops what is being recorded,
    // and waits at most that long for the GIFs. findLeftBehind() finds them after the restart. True
    // if all are whole.
    bool rescue(std::chrono::milliseconds longest);

private:
    enum class State { Recording, Paused, Canceled, Finishing, Finished };
    class EditorWatch;
    struct Entry;

    void say(std::function<void()> what);
    void tell(std::uint64_t number, std::function<void()> what);
    void tellStopped(std::uint64_t number, Entry& entry);
    void tellChanged();

    [[nodiscard]] Entry* find(std::uint64_t number);
    [[nodiscard]] const Entry* current() const;
    [[nodiscard]] std::uint64_t currentNumber() const;
    [[nodiscard]] bool isBusy() const;

    void showBar(std::uint64_t number, Entry& entry, const Wanted& wanted);
    void endBar(Entry& entry);
    void moveArea(Entry& entry, const Rect& wanted, Point pointer) const;
    void pauseOrResume(std::uint64_t number, Time pressed);
    void cancel(std::uint64_t number, Time pressed);
    void over(std::uint64_t number, Entry& entry);
    void heardKept(std::uint64_t number, Clip clip, const std::exception_ptr& failure);
    void heardWritten(std::uint64_t number, const std::exception_ptr& failure);
    void finishIfDone(std::uint64_t number, Entry& entry);
    void repair(std::uint64_t number, std::filesystem::path file);
    void giveUp(std::uint64_t number, Entry& entry, NoGif what, const std::exception_ptr& why);
    void endSession(Entry& entry);
    void inBackground(const std::function<void()>& work);
    void checkDone();

    Setup setup_;
    Events events_;
    std::shared_ptr<const int> alive_ = std::make_shared<const int>(0);  // what comes later looks whether this is
    std::map<std::uint64_t, Entry> entries_;
    std::function<void()> done_;
    std::optional<ui::Fonts> fonts_;

    // The main thread has it only while it adds or takes one away, so rescue() never waits for it.
    std::timed_mutex rescueMutex_;
    std::vector<RecordingSession*> running_;

    std::atomic<bool> isOver_ = false;
    std::vector<std::future<void>> work_;
};

}  // namespace snip::recorder

#include "recorder/Recordings.h"

#include "core/RecordingNumber.h"
#include "recorder/KnownFailure.h"
#include "recorder/RecorderBar.h"
#include "recorder/RecordingFiles.h"
#include "recorder/editor/AppLink.h"
#include "recorder/editor/SharedRecording.h"
#include "recorder/gif/GifFrames.h"
#include "recorder/gif/GifRepair.h"
#include "text/Text.h"
#include "win/Com.h"
#include "win/Dpi.h"

#include <algorithm>
#include <limits>
#include <ranges>
#include <system_error>
#include <utility>

namespace snip::recorder {
namespace {

using namespace std::chrono_literals;

enum TrayLine { StopLine, PauseLine, CancelLine };

MONITORINFO aboutScreen(HMONITOR monitor) {
    MONITORINFO about{.cbSize = sizeof about};
    if (!GetMonitorInfoW(monitor, &about)) {
        throwLastError("the screen of a recording");
    }
    return about;
}

Rect screenAt(Point point) {
    return capture::toRect(aboutScreen(MonitorFromPoint({point.x, point.y}, MONITOR_DEFAULTTONEAREST)).rcMonitor);
}

RecorderBar::Place placeOf(const Rect& area) {
    const RECT there{area.left, area.top, area.right, area.bottom};
    const HMONITOR monitor = MonitorFromRect(&there, MONITOR_DEFAULTTONEAREST);
    const MONITORINFO about = aboutScreen(monitor);
    return {.area = area, .screen = capture::toRect(about.rcMonitor), .workArea = capture::toRect(about.rcWork), .dpi = dpiOf(monitor)};
}

std::shared_ptr<const Image> firstPictureOf(const std::filesystem::path& gif) {
    try {
        gif::GifFrames frames(gif);
        return std::make_shared<const Image>(frames.picture(0));
    } catch (const std::exception&) {
        return nullptr;  // the GIF is worth keeping all the same
    }
}

}  // namespace

// Tells when an editor has ended, however that was.
class Recordings::EditorWatch {
public:
    EditorWatch(HANDLE editor, std::function<void()> ended) : ended_(std::move(ended)), id_(GetProcessId(editor)) {
        HANDLE own = nullptr;
        if (!DuplicateHandle(GetCurrentProcess(), editor, GetCurrentProcess(), &own, SYNCHRONIZE | PROCESS_DUP_HANDLE, FALSE, 0)) {
            throwLastError("an editor");
        }
        process_.reset(own);
        if (!RegisterWaitForSingleObject(&wait_, own, [](void* self, BOOLEAN) { static_cast<EditorWatch*>(self)->ended_(); },
                                         this, INFINITE, WT_EXECUTEONLYONCE)) {
            throwLastError("waiting for an editor");
        }
    }
    ~EditorWatch() { UnregisterWaitEx(wait_, INVALID_HANDLE_VALUE); }  // also waits for a call under way
    EditorWatch(const EditorWatch&) = delete;
    EditorWatch& operator=(const EditorWatch&) = delete;

    [[nodiscard]] bool isOpen() const noexcept { return WaitForSingleObject(process_.get(), 0) == WAIT_TIMEOUT; }
    [[nodiscard]] HANDLE process() const noexcept { return process_.get(); }
    [[nodiscard]] DWORD id() const noexcept { return id_; }

private:
    std::function<void()> ended_;
    DWORD id_;
    Handle process_;
    HANDLE wait_ = nullptr;
};

struct Recordings::Entry {
    Rect area;
    State state = State::Recording;
    RecordingEnd reason = RecordingEnd::Asked;
    std::unique_ptr<RecorderBar> bar;           // while it records
    std::unique_ptr<RecordingSession> session;  // until the GIF is written, or can't be
    std::optional<Clip> clip;                   // once it is over
    std::uint64_t gifBytes = 0;
    std::vector<std::uint64_t> frameBytes;  // see editor::Recording
    bool isStoppedTold = false;
    bool isWritten = false;
    std::exception_ptr failure;  // of the GIF
    bool isReleased = false;
    bool hides = false;  // see setHides()
    // Edit pressed twice at once starts two, and one of them ends by itself.
    std::vector<std::unique_ptr<EditorWatch>> editors;
    std::shared_ptr<const editor::SharedRecording> edited;  // what the last editor has made of it

    [[nodiscard]] bool isBeingEdited() const { return std::ranges::any_of(editors, &EditorWatch::isOpen); }
};

Recordings::Recordings(Setup setup, Events events) : setup_(std::move(setup)), events_(std::move(events)) {}

Recordings::~Recordings() {
    // First everything that other threads do, because they look at the rest.
    isOver_ = true;
    work_.clear();
    for (Entry& entry : entries_ | std::views::values) {
        entry.editors.clear();
        entry.bar.reset();  // without telling anybody
        endSession(entry);
    }
}

// ---- What the app hears ----

void Recordings::say(std::function<void()> what) {
    setup_.later([alive = std::weak_ptr(alive_), what = std::move(what)] {
        if (!alive.expired()) {
            what();
        }
    });
}

// Not if the recording is gone by then.
void Recordings::tell(std::uint64_t number, std::function<void()> what) {
    say([this, number, what = std::move(what)] {
        if (entries_.contains(number)) {
            what();
        }
    });
}

void Recordings::tellChanged() {
    say([this] { events_.changed(); });
}

// At once, although the GIF may take a while. If there is no picture yet, one may still come.
void Recordings::tellStopped(std::uint64_t number, Entry& entry) {
    auto still = entry.isStoppedTold ? nullptr : entry.session->still();
    if (still) {
        entry.isStoppedTold = true;
        tell(number, [this, number, still = std::move(still), area = entry.area, reason = entry.reason] {
            events_.stopped(number, still, area, reason);
        });
    }
}

// ---- Which there are ----

Recordings::Entry* Recordings::find(std::uint64_t number) {
    const auto found = entries_.find(number);
    return found == entries_.end() ? nullptr : &found->second;
}

std::uint64_t Recordings::currentNumber() const {
    const auto records = [](const auto& each) {
        return each.second.state == State::Recording || each.second.state == State::Paused;
    };
    const auto found = std::ranges::find_if(entries_, records);
    return found == entries_.end() ? 0 : found->first;
}

const Recordings::Entry* Recordings::current() const {
    const auto found = entries_.find(currentNumber());
    return found == entries_.end() ? nullptr : &found->second;
}

bool Recordings::isBusy() const {
    return std::ranges::any_of(entries_ | std::views::values, [](const Entry& entry) {
        return entry.state != State::Canceled && entry.state != State::Finished;
    });
}

// ---- While it records ----

bool Recordings::start(const Wanted& wanted, ScreenSource screen) {
    const std::uint64_t number = newRecordingNumber();
    std::exception_ptr failure;
    if (!current()) {
        Entry& entry = entries_[number];
        entry.area = wanted.area;
        try {
            std::filesystem::create_directories(setup_.folder);
            entry.session = std::make_unique<RecordingSession>(
                std::move(screen),
                RecordingSession::Request{.area = wanted.area,
                                          .step = Hundredths{100 / std::clamp(wanted.framesPerSecond, 1, 50)},
                                          .showsPointer = wanted.showsPointer,
                                          .folder = setup_.folder},
                RecordingSession::Events{
                    .ended = [this, number](RecordingEnd) { over(number, *find(number)); },
                    .kept = [this, number](Clip clip, const std::exception_ptr& why) { heardKept(number, std::move(clip), why); },
                    .written = [this, number](const std::exception_ptr& why) { heardWritten(number, why); }});
            {
                const std::lock_guard lock(rescueMutex_);
                running_.push_back(entry.session.get());
            }
            showBar(number, entry, wanted);
            tellChanged();
            return true;
        } catch (const std::exception&) {
            failure = std::current_exception();
        }
        if (entry.session) {
            entry.session->cancel(now());  // so that nothing of it stays
        }
        endSession(entry);
        entries_.erase(number);
    }
    say([this, number, why = knownFailure(failure)] { events_.failed(number, NoGif::NotStarted, why); });
    return false;
}

void Recordings::showBar(std::uint64_t number, Entry& entry, const Wanted& wanted) {
    if (!fonts_) {
        fonts_.emplace();
    }
    entry.bar = std::make_unique<RecorderBar>(
        placeOf(entry.area),
        RecorderBar::Options{.stopShortcut = wanted.stopShortcut, .updatesPerSecond = wanted.updatesPerSecond}, *fonts_,
        [&entry] {
            const Recorder::Progress progress = entry.session->progress();
            return RecorderBar::Facts{.length = progress.length,
                                      .bytes = entry.session->bytes(),
                                      .frames = progress.frames,
                                      .framesPerSecond = progress.framesPerSecond,
                                      .paused = entry.state == State::Paused};
        },
        RecorderBar::Actions{.press =
                                 [this, number](BarButton button, Time pressed) {
                                     switch (button) {
                                         case BarButton::MoveArea: break;  // the bar asks for it with moveArea
                                         case BarButton::PauseOrResume: pauseOrResume(number, pressed); break;
                                         case BarButton::Stop: stop(pressed); break;
                                         case BarButton::Cancel: cancel(number, pressed); break;
                                     }
                                 },
                             .moveArea =
                                 [this, &entry](const Rect& area, Point pointer) {
                                     moveArea(entry, area, pointer);
                                     return placeOf(entry.area);
                                 },
                             .moved = [this](const Rect& place) { say([this, place] { events_.barMoved(place); }); },
                             .usesPointer = [&entry](const Rect& where) { entry.session->leaveOutPointerIn(where); }});
    if (!setup_.isTest) {
        entry.bar->show();
    }
}

// It goes to another screen once the pointer is there, if it has room there and isn't all of that screen,
// because then nothing would be left to take hold of. Otherwise it stops at the edge of its own.
void Recordings::moveArea(Entry& entry, const Rect& wanted, Point pointer) const {
    RecordingSession& session = *entry.session;
    if (!session.screen().contains(pointer) && setup_.screenOf) {
        const Rect screen = screenAt(pointer);
        const Rect there = keptOn(screen, wanted);
        if (there.intersected(screen) == there && there != screen) {
            if (auto source = setup_.screenOf(there)) {
                session.moveTo(there, std::move(source));
                entry.area = there;
                return;
            }
        }
    }
    if (const Rect here = keptOn(session.screen(), wanted); here != entry.area) {
        session.moveTo(here);
        entry.area = here;
    }
}

void Recordings::pauseOrResume(std::uint64_t number, Time pressed) {
    Entry& entry = *find(number);
    if (entry.state == State::Paused) {
        entry.session->resume();
        entry.state = State::Recording;
    } else {
        entry.session->pause(pressed);
        entry.state = State::Paused;
    }
    entry.bar->update();
    tellChanged();
}

bool Recordings::stop(Time pressed) {
    const std::uint64_t number = currentNumber();
    Entry* const entry = find(number);
    if (!entry) {
        return false;
    }
    entry->session->stop(pressed);
    over(number, *entry);
    return true;
}

void Recordings::cancel(std::uint64_t number, Time pressed) {
    Entry& entry = *find(number);
    entry.session->cancel(pressed);
    if (!entry.session->isCanceled()) {
        over(number, entry);  // it had ended by itself a moment before, and that is no reason to lose it
        return;
    }
    endBar(entry);
    entry.state = State::Canceled;
    tellChanged();
    tell(number, [this, number, still = entry.session->still(), area = entry.area] { events_.canceled(number, still, area); });
}

std::vector<TrayItem> Recordings::trayLines() const {
    const Entry* const entry = current();
    if (!entry) {
        return {};
    }
    const auto line = [](TrayLine what, Text words) {
        return TrayItem{.what = TrayItem::Do::Recording, .words = std::wstring(text(words)), .number = what};
    };
    return {line(StopLine, Text::StopRecording),
            line(PauseLine, entry->state == State::Paused ? Text::ResumeRecording : Text::PauseRecording),
            line(CancelLine, Text::CancelRecording)};
}

// The menu may have been open for a while, and the recording is over by now.
void Recordings::trayChosen(int number) {
    const Time pressed = now();
    const std::uint64_t recording = currentNumber();
    if (recording == 0) {
        return;
    }
    switch (number) {
        case StopLine: stop(pressed); break;
        case PauseLine: pauseOrResume(recording, pressed); break;
        case CancelLine: cancel(recording, pressed); break;
        default: break;
    }
}

// ---- After Cancel ----

bool Recordings::undoCancel(std::uint64_t number) {
    Entry* const entry = find(number);
    if (!entry || entry->state != State::Canceled) {
        return false;
    }
    entry->session->takeBackCancel();
    over(number, *entry);
    return true;
}

void Recordings::forgetCanceled(std::uint64_t number) {
    Entry* const entry = find(number);
    if (entry && entry->state == State::Canceled) {
        endSession(*entry);
        entries_.erase(number);
    }
}

// ---- Once it is over ----

void Recordings::over(std::uint64_t number, Entry& entry) {
    if (entry.state == State::Finishing) {
        return;  // it ended by itself just when Stop was pressed
    }
    entry.state = State::Finishing;
    entry.reason = entry.session->ending().value_or(RecordingEnd::Asked);
    endBar(entry);
    tellChanged();
    tellStopped(number, entry);
}

void Recordings::heardKept(std::uint64_t number, Clip clip, const std::exception_ptr& failure) {
    Entry& entry = *find(number);
    if (clip.frames.empty()) {
        endSession(entry);
        giveUp(number, entry, failure ? NoGif::NotFinished : NoGif::NothingRecorded, failure);
        return;
    }
    entry.clip = std::move(clip);
    tellStopped(number, entry);
    finishIfDone(number, entry);
}

void Recordings::heardWritten(std::uint64_t number, const std::exception_ptr& failure) {
    Entry& entry = *find(number);
    entry.isWritten = true;
    entry.failure = failure;
    finishIfDone(number, entry);
}

void Recordings::finishIfDone(std::uint64_t number, Entry& entry) {
    if (!entry.clip || !entry.isWritten) {
        return;
    }
    const std::filesystem::path file = entry.session->file();
    entry.gifBytes = entry.session->bytes();
    entry.frameBytes = entry.session->frameBytes();
    endSession(entry);  // which closes the file
    entry.clip->store->rest();
    if (entry.failure) {
        repair(number, file);
        return;
    }
    entry.state = State::Finished;
    tell(number, [this, number, file] { events_.finished(number, file); });
    checkDone();
}

// The GIF couldn't be written to its end, for example because the disk is full. What there is of it
// is worth keeping.
void Recordings::repair(std::uint64_t number, std::filesystem::path file) {
    inBackground([this, number, file = std::move(file)] {
        std::uint64_t bytes = 0;
        try {
            if (gif::finishGif(file)) {
                bytes = std::filesystem::file_size(file);
            }
        } catch (const std::exception&) {
            bytes = 0;  // told as what went wrong first
        }
        tell(number, [this, number, file, bytes] {
            Entry& entry = *find(number);
            if (bytes == 0) {
                std::error_code ignored;  // the name is ours alone, and there is nothing in it
                std::filesystem::remove(file, ignored);
                giveUp(number, entry, NoGif::NotFinished, entry.failure);
                return;
            }
            entry.gifBytes = bytes;
            entry.state = State::Finished;
            events_.finished(number, file);
            checkDone();
        });
    });
}

void Recordings::giveUp(std::uint64_t number, Entry& entry, NoGif what, const std::exception_ptr& why) {
    entry.state = State::Finished;
    entry.clip.reset();
    tell(number, [this, number, what, why = knownFailure(why)] {
        entries_.erase(number);
        events_.failed(number, what, why);
    });
    checkDone();
}

void Recordings::endBar(Entry& entry) {
    if (entry.bar) {
        entry.bar.reset();
        say([this] { events_.barMoved({}); });
    }
}

void Recordings::endSession(Entry& entry) {
    endBar(entry);
    if (entry.session) {
        {
            const std::lock_guard lock(rescueMutex_);
            std::erase(running_, entry.session.get());
        }
        entry.session.reset();
    }
}

void Recordings::inBackground(const std::function<void()>& work) {
    std::erase_if(work_, [](const std::future<void>& each) { return each.wait_for(0s) == std::future_status::ready; });
    try {
        work_.push_back(std::async(std::launch::async, work));
    } catch (const std::exception&) {
        work();  // Windows has no thread to give. The app stands still for a moment, but no GIF is lost
    }
}

// ---- Its editor ----

bool Recordings::canEdit(std::uint64_t number) const {
    const auto found = entries_.find(number);
    return found != entries_.end() && found->second.state == State::Finished && found->second.clip && !found->second.hides;
}

Handle Recordings::openEditor(std::uint64_t number, const link::Message::Saved& saved) {
    if (!canEdit(number)) {
        return {};
    }
    Entry& entry = *find(number);
    std::vector<std::wstring> words = setup_.editorWords;
    words.push_back(std::to_wstring(number));
    try {
        const editor::Recording recording{.clip = *entry.clip, .gifBytes = entry.gifBytes, .frameBytes = entry.frameBytes, .number = number, .saved = saved};
        Handle editor = editor::openEditor(recording, entry.edited.get(), setup_.editor, words, setup_.apart);
        if (editor) {
            entry.editors.push_back(std::make_unique<EditorWatch>(editor.get(), [this, number] {
                tell(number, [this, number] {
                    Entry& left = *find(number);
                    std::erase_if(left.editors, [](const auto& each) { return !each->isOpen(); });
                    if ((left.isReleased || left.hides) && left.editors.empty()) {
                        entries_.erase(number);
                    }
                });
            }));
        }
        return editor;
    } catch (const std::system_error&) {
        return {};
    }
}

std::function<void()> Recordings::takeEdited(std::uint64_t number, HWND from, const link::Message::Edited& edited) {
    const Entry* const entry = find(number);
    if (!entry) {
        return nullptr;
    }
    DWORD process = 0;
    GetWindowThreadProcessId(from, &process);
    const auto sender = std::ranges::find(entry->editors, process, &EditorWatch::id);
    if (sender == entry->editors.end()) {
        return nullptr;  // from before the app was started again
    }
    try {
        if (auto handles = editor::takeFrom((*sender)->process(), edited)) {
            return [this, alive = std::weak_ptr(alive_), number,
                    taken = std::make_shared<const editor::SharedRecording>(std::move(*handles))] {
                Entry* const still = alive.expired() ? nullptr : find(number);
                if (still) {
                    still->edited = taken;
                }
            };
        }
    } catch (const std::system_error&) {
        return nullptr;  // it was ended just now
    }
    return nullptr;
}

void Recordings::release(std::uint64_t number) {
    Entry* const entry = find(number);
    if (!entry || entry->state != State::Finished) {
        return;
    }
    entry->isReleased = true;
    if (!entry->isBeingEdited()) {
        entries_.erase(number);
    }
}

void Recordings::setHides(std::uint64_t number, bool hides) {
    Entry* const entry = find(number);
    if (!entry || entry->state != State::Finished) {
        return;
    }
    entry->hides = hides;
    if (hides && !entry->isBeingEdited()) {
        entries_.erase(number);
    }
}

bool Recordings::keep(std::uint64_t number) {
    Entry* const entry = find(number);
    if (entry) {
        entry->isReleased = false;
    }
    return entry != nullptr;
}

std::uint64_t Recordings::bytesOf(std::uint64_t number) const {
    const auto found = entries_.find(number);
    if (found == entries_.end() || !found->second.clip) {
        return 0;
    }
    return editor::bytesOnDisk(*found->second.clip, found->second.edited.get());
}

std::uint64_t Recordings::freeBytes() const {
    std::error_code unknown;
    const auto room = std::filesystem::space(setup_.folder, unknown);
    return unknown ? std::numeric_limits<std::uint64_t>::max() : std::uint64_t{room.available};
}

// ---- The start and the end of the app ----

void Recordings::findLeftBehind() {
    // Looked for at once, before there are new ones that only look like these.
    std::vector<std::filesystem::path> files;
    try {
        files = leftBehindIn(setup_.folder);
    } catch (const std::system_error&) {
        return;  // the folder can't be read now. Perhaps the next start can
    }
    if (files.empty()) {
        return;
    }
    inBackground([this, files = std::move(files)] {
        const ComHere com;
        for (const std::filesystem::path& file : files) {
            if (isOver_) {
                break;
            }
            std::error_code ignored;
            try {
                if (gif::finishGif(file)) {
                    say([this, number = newRecordingNumber(), file, still = firstPictureOf(file)] {
                        events_.found(number, file, still);
                    });
                } else {
                    std::filesystem::remove(file, ignored);  // not even one frame of it was written
                }
            } catch (const std::exception&) {
                continue;  // perhaps the next start can read it
            }
        }
    });
}

void Recordings::checkDone() {
    if (done_ && !isBusy()) {
        say(std::exchange(done_, nullptr));
    }
}

void Recordings::finishAll(std::function<void()> done) {
    stop(now());
    done_ = std::move(done);
    checkDone();
}

bool Recordings::finishWithin(std::chrono::milliseconds longest) {
    const auto until = std::chrono::steady_clock::now() + longest;
    stop(now());
    const auto hasSession = [](const Entry& entry) { return entry.session && entry.state != State::Canceled; };
    for (;;) {
        for (Entry& entry : entries_ | std::views::values | std::views::filter(hasSession)) {
            while (entry.session && entry.session->tellNext()) {
            }
        }
        const bool isRepaired = std::ranges::all_of(work_, [](const auto& each) { return each.wait_for(0s) == std::future_status::ready; });
        if (isRepaired && std::ranges::none_of(entries_ | std::views::values, hasSession)) {
            return true;
        }
        if (std::chrono::steady_clock::now() >= until) {
            return false;
        }
        Sleep(2);
    }
}

bool Recordings::rescue(std::chrono::milliseconds longest) {
    const auto until = std::chrono::steady_clock::now() + longest;
    const std::unique_lock lock(rescueMutex_, until);
    if (!lock) {
        return false;
    }
    bool areWhole = true;
    // The newest first, because it may still be recording, and ends at the moment it is asked.
    for (RecordingSession* const session : running_ | std::views::reverse) {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(until - std::chrono::steady_clock::now());
        areWhole = session->rescue(std::max(left, 0ms)) != Recorder::Rescue::Unfinished && areWhole;
    }
    return areWhole;
}

}  // namespace snip::recorder

// All recordings of the app from start to end, with real files, windows and threads. Only the
// screen is made up.

#include "Check.h"
#include "GifReader.h"
#include "GifSamples.h"
#include "MadeUpScreen.h"
#include "OnWindows.h"
#include "recorder/Recordings.h"
#include "recorder/gif/GifRepair.h"
#include "win/Clock.h"
#include "win/Handle.h"

#include <windows.h>
#include <tlhelp32.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <initializer_list>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

using namespace snip;
using namespace snip::test;
using namespace snip::recorder;
using namespace std::chrono_literals;

namespace {

constexpr Rgb Red = 0xFF0000;
constexpr Rgb Green = 0x00FF00;
constexpr Rgb Blue = 0x0000FF;

struct Heard {
    std::string what;
    std::uint64_t number = 0;
    std::shared_ptr<const Image> still = {};
    Rect where = {};
    RecordingEnd reason = RecordingEnd::Asked;
    std::filesystem::path file = {};
    Recordings::NoGif none = {};
};

// What the app does with it: it notes everything.
class App {
public:
    explicit App(const std::filesystem::path& folder, std::vector<std::wstring> words = {})
        : folder_(folder),
          recordings_(std::in_place,
                      Recordings::Setup{.folder = folder,
                                        .editor = thisProgram(),
                                        .editorWords = std::move(words),
                                        .later =
                                            [this](std::function<void()> work) {
                                                const std::lock_guard lock(mutex_);
                                                later_.push_back(std::move(work));
                                            },
                                        .screenOf = [this](const Rect& area) { return screenOf ? screenOf(area) : std::nullopt; },
                                        .apart = ownName(),
                                        .isTest = true},
                      events()) {}

    [[nodiscard]] Recordings& operator*() { return *recordings_; }
    [[nodiscard]] Recordings* operator->() { return &*recordings_; }

    bool start(MadeUpScreen& screen) { return recordings_->start({.area = MadeUpScreen::Area}, screen.source()); }

    void doLater() {
        for (;;) {
            std::function<void()> work;
            {
                const std::lock_guard lock(mutex_);
                if (later_.empty()) {
                    return;
                }
                work = std::move(later_.front());
                later_.pop_front();
            }
            work();
        }
    }
    bool step() {
        handleMessages();
        doLater();
        return true;
    }
    bool hears(const std::string& what, std::size_t times = 1) {
        return waitFor([&] { return count(what) >= times; }, [&] { return step(); });
    }
    // Nothing more comes, as far as a test can wait for that.
    void rest() {
        const ULONGLONG end = GetTickCount64() + 250;
        while (GetTickCount64() < end) {
            step();
        }
    }
    // As if the process had ended, or been ended.
    void end() { recordings_.reset(); }

    [[nodiscard]] std::size_t count(const std::string& what) const {
        return static_cast<std::size_t>(std::ranges::count(heard, what, &Heard::what));
    }
    [[nodiscard]] const Heard& last(const std::string& what) const {
        static const Heard nothing;
        const auto found = std::ranges::find(heard.rbegin(), heard.rend(), what, &Heard::what);
        return found == heard.rend() ? nothing : *found;
    }
    [[nodiscard]] std::string story() const {
        std::string all;
        for (const Heard& each : heard) {
            all += (all.empty() ? "" : " ") + each.what;
        }
        return all;
    }
    // Everything that lies in the folder. A file that was just closed can take a moment to go.
    [[nodiscard]] std::size_t files(std::size_t expected = 0) const {
        const auto now = [&] { return static_cast<std::size_t>(std::distance(std::filesystem::directory_iterator(folder_), {})); };
        (void)waitFor([&] { return now() == expected; }, sleepBriefly, 10000);
        return now();
    }

    std::vector<Heard> heard;  // without "changed"
    int changes = 0;
    std::vector<Rect> bars;  // each place of the bar, empty when it was gone
    std::function<std::optional<snip::recorder::ScreenSource>(const Rect& area)> screenOf;

private:
    Recordings::Events events() {
        return {.changed = [this] { ++changes; },
                .barMoved = [this](const Rect& place) { bars.push_back(place); },
                .stopped =
                    [this](std::uint64_t number, auto still, const Rect& where, RecordingEnd reason) {
                        heard.push_back({.what = "stopped", .number = number, .still = std::move(still), .where = where, .reason = reason});
                    },
                .finished =
                    [this](std::uint64_t number, const std::filesystem::path& file) {
                        heard.push_back({.what = "finished", .number = number, .file = file});
                    },
                .failed =
                    [this](std::uint64_t number, Recordings::NoGif what, std::optional<SaveFailure>) {
                        heard.push_back({.what = "failed", .number = number, .none = what});
                    },
                .canceled =
                    [this](std::uint64_t number, auto still, const Rect& where) {
                        heard.push_back({.what = "canceled", .number = number, .still = std::move(still), .where = where});
                    },
                .found =
                    [this](std::uint64_t number, const std::filesystem::path& file, auto still) {
                        heard.push_back({.what = "found", .number = number, .still = std::move(still), .file = file});
                    }};
    }

    std::filesystem::path folder_;
    std::mutex mutex_;
    std::deque<std::function<void()>> later_;
    std::optional<Recordings> recordings_;
};

// The colors of its frames. Empty if it is no whole GIF.
std::vector<Rgb> colorsOf(const std::filesystem::path& file) {
    std::ifstream stream(file, std::ios::binary);
    const std::string text(std::istreambuf_iterator<char>(stream), {});
    std::vector<Rgb> colors;
    try {
        for (const GifFrame& frame : readGif(std::as_bytes(std::span(text))).frames) {
            colors.push_back(colorAt(frame.picture, 0));
        }
    } catch (const GifError& error) {
        std::printf("  no GIF: %s\n", error.what());
        return {};
    }
    return colors;
}

using Colors = std::vector<Rgb>;

// Whether that many frames of the running recording are in its file by now. They are written in the background,
// and on a busy PC that takes a while.
bool hasWritten(const std::filesystem::path& folder, std::size_t frames) {
    const OwnFolder aside(L"written");
    return waitFor(
        [&] {
            for (const auto& each : std::filesystem::directory_iterator(folder)) {
                const std::filesystem::path copy = aside / L"copy.gif";
                if (each.path().extension() == L".gif") {
                    std::filesystem::copy_file(each.path(), copy, std::filesystem::copy_options::overwrite_existing);
                    if (gif::finishGif(copy) && colorsOf(copy).size() >= frames) {
                        return true;
                    }
                }
            }
            return false;
        },
        sleepBriefly);
}

std::vector<HWND> ownWindows(const wchar_t* name) {
    std::vector<HWND> found;
    for (HWND window = nullptr; (window = FindWindowExW(nullptr, window, name, nullptr)) != nullptr;) {
        DWORD process = 0;
        GetWindowThreadProcessId(window, &process);
        if (process == GetCurrentProcessId()) {
            found.push_back(window);
        }
    }
    return found;
}

// Windows says this to all windows that asked for it, among them the one of a recording.
void tellRecording(UINT message, WPARAM what) {
    for (const HWND window : ownWindows(L"SnipRecordingNotices")) {
        SendMessageW(window, message, what, 0);
    }
}

// With messages, so the mouse stays where it is. By the arrows in the bar, the fourth of its buttons from the right,
// which are as wide as the bar is high.
void dragArea(int right, int down) {
    const auto bars = ownWindows(L"SnipRecordingBar");
    CHECK(bars.size() == 1);
    for (const HWND bar : bars) {
        RECT place{};
        GetClientRect(bar, &place);
        const int x = place.right - place.bottom * 7 / 2;
        SendMessageW(bar, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, 5));
        SendMessageW(bar, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(x + right, 5 + down));
        SendMessageW(bar, WM_LBUTTONUP, 0, MAKELPARAM(x, 5));
    }
}

// ---- Tests ----

void stopsAndHandsOver(const std::filesystem::path& folder) {
    App app(folder);
    MadeUpScreen screen;
    CHECK(!app->stop(now()));  // so the app knows that Win+Shift+G is to begin one
    CHECK(app.start(screen));
    screen.show({Red, Green, Blue});
    CHECK(app->stop(now()) && !app->stop(now()));
    CHECK(!screen.isFollowed());
    app.doLater();  // before any message is handled, so while the GIF is still being finished
    CHECK(app.story() == "stopped");
    CHECK(app.bars.size() >= 2 && !app.bars.front().empty() && app.bars.front().intersected(MadeUpScreen::Area).empty());
    CHECK(app.bars.back().empty());  // so the card can go where the bar was
    const Heard stopped = app.last("stopped");
    CHECK(stopped.reason == RecordingEnd::Asked && stopped.where == MadeUpScreen::Area);
    CHECK(stopped.still && stopped.still->width() == 40 && stopped.still->isOpaque() && colorAt(*stopped.still, 0) == Red);
    CHECK(!app->canEdit(stopped.number));

    CHECK(app.hears("finished"));
    app.rest();
    CHECK(app.story() == "stopped finished" && app.last("finished").number == stopped.number);
    CHECK((colorsOf(app.last("finished").file) == Colors{Red, Green, Blue}));
    CHECK(app->canEdit(stopped.number));
    // So the app can decide how many of them it keeps.
    CHECK(app->bytesOf(stopped.number) >= snip::recorder::BlockSource::BlockSize && app->bytesOf(stopped.number + 1) == 0);
    CHECK(app->freeBytes() > 0);

    // The file is the app's, and nothing else stays once nobody needs the recording.
    std::filesystem::remove(app.last("finished").file);
    app->release(stopped.number);
    CHECK(!app->canEdit(stopped.number) && !app->keep(stopped.number));
    CHECK(app.files() == 0);
}

void recordsOneAtATime(const std::filesystem::path& folder) {
    App app(folder);
    MadeUpScreen screen;
    MadeUpScreen other;
    CHECK(app.start(screen));
    app.rest();
    CHECK(app.heard.empty());
    CHECK(!app.start(other));
    app.rest();
    CHECK(app.story() == "failed" && app.last("failed").none == Recordings::NoGif::NotStarted);
    screen.show({Red});
    CHECK(app->stop(now()) && app.hears("finished") && app.story() == "failed stopped finished");
    CHECK((colorsOf(app.last("finished").file) == Colors{Red}));
    std::filesystem::remove(app.last("finished").file);
}

// The first screen lies beside the made-up one, and the bar is on it, because that one isn't really there.
void movesItsArea(const std::filesystem::path& folder) {
    App app(folder);
    MadeUpScreen screen;
    CHECK(app.start(screen));
    screen.show({Red});
    dragArea(30, 12);
    CHECK(screen.isFollowed());
    screen.show({Green});
    CHECK(app->stop(now()) && app.hears("finished"));
    CHECK(app.last("stopped").where == MadeUpScreen::Area.moved(30, 12));
    CHECK((colorsOf(app.last("finished").file) == Colors{Red, Green}));

    // Not beyond its screen, although the pointer is.
    CHECK(app.start(screen));
    screen.show({Red});
    dragArea(5000, 5000);
    CHECK(app->stop(now()) && app.hears("finished", 2));
    CHECK(app.last("stopped").where == Rect(-40, 850, 0, 880));

    // Unless somebody can record the other one.
    MadeUpScreen other;
    other.where = {0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    std::vector<Rect> asked;
    app.screenOf = [&](const Rect& area) {
        asked.push_back(area);
        return std::optional(other.source());
    };
    CHECK(app.start(screen));
    screen.show({Red});
    dragArea(2000, 300);
    CHECK(!screen.isFollowed() && other.isFollowed());
    const Rect there = MadeUpScreen::Area.moved(2000, 300);
    CHECK(asked == std::vector{there});
    other.show({Blue});
    CHECK(app->stop(now()) && app.hears("finished", 3) && !other.isFollowed());
    CHECK(app.last("stopped").where == there);
    CHECK((colorsOf(app.last("finished").file) == Colors{Red, Blue}));

    // It stays where it is if there is nothing to record it from.
    app.screenOf = [](const Rect&) { return std::nullopt; };
    CHECK(app.start(screen));
    screen.show({Red});
    dragArea(2000, 0);
    CHECK(screen.isFollowed());
    CHECK(app->stop(now()) && app.hears("finished", 4) && app.last("stopped").where == Rect(-40, -150, 0, -120));
    std::error_code ignored;
    for (const Heard& each : app.heard) {
        std::filesystem::remove(each.file, ignored);  // most have none
    }
}

void saysThatItCannotStart(const std::filesystem::path& folder) {
    App app(folder);
    MadeUpScreen screen;
    CHECK(!app->start({.area = {5000, 0, 5100, 100}}, screen.source()));  // on no screen
    app.rest();
    CHECK(app.story() == "failed" && app.files() == 0 && app->trayLines().empty());

    std::ofstream(folder / L"a file") << "in the way";
    App blocked(folder / L"a file" / L"Recordings");
    CHECK(!blocked.start(screen));
    blocked.rest();
    CHECK(blocked.story() == "failed" && blocked.last("failed").none == Recordings::NoGif::NotStarted);
    std::filesystem::remove(folder / L"a file");
    CHECK(app.start(screen));  // nothing is in the way of the next one
}

void saysThatNothingWasRecorded(const std::filesystem::path& folder) {
    App app(folder);
    MadeUpScreen screen;
    CHECK(app.start(screen) && app->stop(now()));
    CHECK(app.hears("failed"));
    app.rest();
    CHECK(app.story() == "failed" && app.last("failed").none == Recordings::NoGif::NothingRecorded);
    CHECK(app.files() == 0);
}

void saysWhyItEnded(const std::filesystem::path& folder) {
    App app(folder);
    MadeUpScreen screen;
    CHECK(app.start(screen));
    screen.show({Red, Green});
    tellRecording(WM_WTSSESSION_CHANGE, WTS_SESSION_LOCK);
    CHECK(app.hears("finished") && app.story() == "stopped finished");
    CHECK(app.last("stopped").reason == RecordingEnd::Locked && app.last("stopped").still);
    CHECK(!app->stop(now()));

    CHECK(app.start(screen));
    screen.show({Red});
    tellRecording(WM_DISPLAYCHANGE, 32);  // another screen has changed, not this one
    app.rest();
    CHECK(!app->trayLines().empty());
    screen.isThere = false;
    tellRecording(WM_DISPLAYCHANGE, 32);
    CHECK(app.hears("finished", 2) && app.last("stopped").reason == RecordingEnd::ScreenChanged);

    // Both at the same moment: it is over once, and the reason isn't lost.
    CHECK(app.start(screen));
    screen.show({Red});
    tellRecording(WM_WTSSESSION_CHANGE, WTS_SESSION_LOCK);
    CHECK(app->stop(now()));
    CHECK(app.hears("finished", 3));
    app.rest();
    CHECK(app.count("stopped") == 3 && app.last("stopped").reason == RecordingEnd::Locked);
}

void takesCancelBack(const std::filesystem::path& folder) {
    App app(folder);
    MadeUpScreen screen;
    CHECK(app.start(screen));
    screen.show({Red, Green});
    app->trayChosen(app->trayLines().at(2).number);
    app.rest();
    CHECK(app.story() == "canceled" && app->trayLines().empty() && !screen.isFollowed());
    const Heard canceled = app.last("canceled");
    CHECK(canceled.still && colorAt(*canceled.still, 0) == Red && canceled.where == MadeUpScreen::Area);
    CHECK(!app->stop(now()));

    CHECK(app->undoCancel(canceled.number) && !app->undoCancel(canceled.number));
    app->forgetCanceled(canceled.number);  // the card goes with Undo, and the recording must not
    CHECK(app.hears("finished") && app.story() == "canceled stopped finished");
    CHECK(app.last("finished").number == canceled.number && app.last("stopped").reason == RecordingEnd::Asked);
    CHECK((colorsOf(app.last("finished").file) == Colors{Red, Green}));
}

void forgetsWhatWasCanceled(const std::filesystem::path& folder) {
    App app(folder);
    MadeUpScreen screen;
    const auto cancel = [&] {
        CHECK(app.start(screen));
        screen.show({Red, Green});
        app->trayChosen(app->trayLines().at(2).number);
    };
    cancel();
    CHECK(app.hears("canceled"));
    const std::uint64_t number = app.last("canceled").number;
    app->forgetCanceled(number);
    CHECK(app.files() == 0);
    CHECK(!app->undoCancel(number));  // too late
    app.rest();
    CHECK(app.story() == "canceled");

    // The app ends while the card is still there.
    cancel();
    CHECK(app.hears("canceled", 2));
    app.end();
    CHECK(app.files() == 0);
}

// How many threads of this process step back for others.
int backgroundThreads() {
    int count = 0;
    THREADENTRY32 entry{.dwSize = sizeof entry};
    const Handle all(CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0));
    for (BOOL isThere = Thread32First(all.get(), &entry); isThere; isThere = Thread32Next(all.get(), &entry)) {
        const Handle thread(entry.th32OwnerProcessID == GetCurrentProcessId() ? OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ThreadID)
                                                                              : nullptr);
        count += thread && GetThreadPriority(thread.get()) == THREAD_PRIORITY_BELOW_NORMAL ? 1 : 0;
    }
    return count;
}

// While other programs keep every core busy, a thread that steps back hardly ever gets to run.
void hurriesOnceSomebodyWaits(const std::filesystem::path& folder) {
    App app(folder);
    MadeUpScreen screen;
    CHECK(app.start(screen));
    screen.show({Red, Green});
    CHECK(backgroundThreads() >= 3);  // those that encode, and the one that writes
    auto held = screen.hold();
    screen.show({Blue});
    app->trayChosen(app->trayLines()[1].number);
    CHECK(backgroundThreads() >= 3);  // paused, and nobody waits for anything
    CHECK(app->stop(now()));
    CHECK(backgroundThreads() == 0);
    held.unlock();
    CHECK(app.hears("finished"));

    // Nobody waits for one that is canceled, until it is taken back.
    CHECK(app.start(screen));
    screen.show({Red});
    app->trayChosen(app->trayLines()[2].number);
    CHECK(app.hears("canceled") && backgroundThreads() >= 3);
    CHECK(app->undoCancel(app.last("canceled").number));
    CHECK(app.hears("finished", 2));
}

void finishesSeveralAtOnce(const std::filesystem::path& folder) {
    App app(folder);
    MadeUpScreen first;
    MadeUpScreen second;
    CHECK(app.start(first));
    first.show({Red});
    auto held = first.hold();
    first.show({Green});
    CHECK(app->stop(now()));
    CHECK(app.start(second));  // right after it
    second.show({Blue, Red});
    CHECK(app->stop(now()));
    CHECK(app.hears("finished"));
    CHECK(app.story() == "stopped stopped finished");
    const Heard early = app.last("finished");
    CHECK(app.heard[0].number != app.heard[1].number && early.number == app.heard[1].number);
    held.unlock();
    CHECK(app.hears("finished", 2));
    CHECK(app.last("finished").number == app.heard[0].number);
    CHECK((colorsOf(app.last("finished").file) == Colors{Red, Green}));
    CHECK((colorsOf(early.file) == Colors{Blue, Red}));
}

void keepsWhatCouldBeWritten(const std::filesystem::path& folder) {
    App app(folder);
    MadeUpScreen screen;
    CHECK(app.start(screen));
    screen.show({Red, Green, Blue});
    CHECK(hasWritten(folder, 2));
    // From here on the file can't get longer, as if the disk were full. A few bytes are left, with
    // which the GIF can be ended.
    Handle blocker;
    for (const auto& entry : std::filesystem::directory_iterator(folder)) {
        if (entry.path().extension() == L".gif") {
            blocker.reset(CreateFileW(entry.path().c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                      nullptr, OPEN_EXISTING, 0, nullptr));
        }
    }
    LARGE_INTEGER size{};
    OVERLAPPED from{};
    CHECK(blocker && GetFileSizeEx(blocker.get(), &size) && size.QuadPart > 0);
    from.Offset = size.LowPart + 4;
    CHECK(LockFileEx(blocker.get(), LOCKFILE_EXCLUSIVE_LOCK, 0, 1 << 20, 0, &from));
    // The recorder has noticed after this, and this thread not yet. From then on nobody asks for more.
    screen.show({Red, Green}, 2000);
    blocker.reset();  // a locked part can't be read either, unlike a full disk
    CHECK(app.hears("finished"));
    CHECK(app.story() == "stopped finished" && app.last("stopped").reason == RecordingEnd::Failed);
    const Colors kept = colorsOf(app.last("finished").file);
    CHECK(kept.size() >= 2 && kept[0] == Red && kept[1] == Green);
    CHECK(app->canEdit(app.last("finished").number));
}

void pausesFromTheTray(const std::filesystem::path& folder) {
    App app(folder);
    MadeUpScreen screen;
    CHECK(app->trayLines().empty());
    CHECK(app.start(screen));
    app.step();
    const int changes = app.changes;
    CHECK(changes > 0);
    auto lines = app->trayLines();
    CHECK(lines.size() == 3 && std::ranges::all_of(lines, [](const TrayItem& line) { return line.what == TrayItem::Do::Recording; }));
    CHECK(lines[0].words == L"Stop recording" && lines[1].words == L"Pause recording" && lines[2].words == L"Cancel recording");
    screen.show({Red});
    app->trayChosen(lines[1].number);
    CHECK(app->trayLines()[1].words == L"Resume recording" && !screen.isFollowed());
    app.step();
    CHECK(app.changes > changes);
    screen.show({Green});  // nobody sees that
    app->trayChosen(lines[1].number);
    screen.show({Blue});
    app->trayChosen(lines[0].number);
    CHECK(app->trayLines().empty());
    CHECK(app.hears("finished"));
    CHECK((colorsOf(app.last("finished").file) == Colors{Red, Blue}));
    app->trayChosen(lines[1].number);  // a menu that was open for too long
    app->trayChosen(lines[2].number);
    app.rest();
    CHECK(app.story() == "stopped finished");
}

void rescuesWhileTheAppHangs(const std::filesystem::path& folder) {
    App app(folder);
    MadeUpScreen first;
    MadeUpScreen second;
    CHECK(app.start(first));
    first.show({Red, Green});
    CHECK(app->stop(now()) && app.start(second));
    second.show({Blue, Green});
    // This thread does nothing at all until the rescue is over.
    const auto start = now();
    CHECK(std::async(std::launch::async, [&] { return app->rescue(200s); }).get());
    std::printf("two recordings were rescued in %.0f ms\n", std::chrono::duration<double, std::milli>(now() - start).count());
    CHECK(now() - start < 60s);  // it knows when they are whole
    app.end();

    App next(folder);
    next->findLeftBehind();
    CHECK(next.hears("found", 2));
    next.rest();
    CHECK(next.count("found") == 2 && next.heard.size() == 2 && next.heard[0].number != next.heard[1].number);
    std::vector<Colors> found{colorsOf(next.heard[0].file), colorsOf(next.heard[1].file)};
    std::ranges::sort(found);
    CHECK((found == std::vector<Colors>{{Blue, Green}, {Red, Green}}));
}

void doesNotWaitForeverToRescue(const std::filesystem::path& folder) {
    App app(folder);
    MadeUpScreen screen;
    CHECK(app.start(screen));
    screen.show({Red, Green, Blue});
    auto held = screen.hold();
    screen.show({Red});
    const auto start = now();
    CHECK(!std::async(std::launch::async, [&] { return app->rescue(200ms); }).get());
    CHECK(now() - start < 60s);  // the picture would be held for as long as it waits
    held.unlock();
    app.end();
    App next(folder);
    next->findLeftBehind();
    CHECK(next.hears("found"));
    const Colors found = colorsOf(next.last("found").file);
    CHECK(found.size() >= 2 && found[0] == Red && found[1] == Green);
}

void finishesBeforeTheAppEnds(const std::filesystem::path& folder) {
    App app(folder);
    MadeUpScreen screen;
    MadeUpScreen canceled;
    bool isDone = false;
    app->finishAll([&] { isDone = true; });  // there is nothing to wait for
    app.doLater();
    CHECK(isDone);

    CHECK(app.start(canceled));
    canceled.show({Blue});
    app->trayChosen(app->trayLines().at(2).number);
    CHECK(app.start(screen));
    screen.show({Red, Green});
    std::string storyThen;
    app->finishAll([&] { storyThen = app.story(); });
    CHECK(waitFor([&] { return !storyThen.empty(); }, [&] { return app.step(); }));
    CHECK(storyThen == "canceled stopped finished");
    CHECK((colorsOf(app.last("finished").file) == Colors{Red, Green}));
    std::filesystem::remove(app.last("finished").file);
    app.end();
    CHECK(app.files() == 0);
}

void finishesBeforeWindowsEnds(const std::filesystem::path& folder) {
    App app(folder);
    MadeUpScreen screen;
    CHECK(app->finishWithin(0ms));
    CHECK(app.start(screen));
    screen.show({Red, Green});
    CHECK(app->finishWithin(60s));  // handles no messages
    app.doLater();
    CHECK(app.story() == "stopped finished" && (colorsOf(app.last("finished").file) == Colors{Red, Green}));
    std::filesystem::remove(app.last("finished").file);

    // No time for this one. The next start finds what there is of it.
    CHECK(app.start(screen));
    screen.show({Red, Green, Blue});
    CHECK(hasWritten(folder, 1));
    auto held = screen.hold();
    screen.show({Red});
    const auto start = now();
    CHECK(!app->finishWithin(100ms) && now() - start < 60s);
    app.doLater();
    CHECK(app.count("finished") == 1);
    held.unlock();
    app.end();
    App next(folder);
    next->findLeftBehind();
    CHECK(next.hears("found"));
    const Heard& found = next.last("found");
    CHECK(found.still && colorAt(*found.still, 0) == Red && !colorsOf(found.file).empty());
    CHECK(!next->canEdit(found.number) && !next->openEditor(found.number, {}));
    next->release(found.number);  // does nothing
    std::filesystem::remove(found.file);
    CHECK(next.files() == 0);
}

void cleansUpWhatIsNoGif(const std::filesystem::path& folder) {
    std::ofstream(folder / L"{1}.unfinished.gif", std::ios::binary) << "GIF89a";
    std::ofstream(folder / L"{2}.unfinished.gif", std::ios::binary) << "something else";
    std::ofstream(folder / L"{3}") << "pictures that a power cut left";
    App app(folder);
    app->findLeftBehind();
    CHECK(app.files() == 0);
    app.rest();
    CHECK(app.heard.empty());
    App nowhere(folder / L"no folder");
    nowhere->findLeftBehind();
    nowhere.rest();
    CHECK(nowhere.heard.empty());
}

void keepsItWhileItsEditorIsOpen(const std::filesystem::path& folder) {
    const Handle mayEnd(CreateEventW(nullptr, TRUE, FALSE, ownName(L"editor").c_str()));
    App app(folder, {L"editor", ownName(L"editor")});
    MadeUpScreen screen;
    CHECK(app.start(screen));
    screen.show({Red, Green});
    CHECK(app->stop(now()));
    CHECK(app.hears("finished"));
    const std::uint64_t number = app.last("finished").number;
    std::filesystem::remove(app.last("finished").file);

    const Handle editor = app->openEditor(number, {});
    CHECK(editor && WaitForSingleObject(editor.get(), 0) == WAIT_TIMEOUT);
    app->release(number);
    app.rest();
    CHECK(app->canEdit(number));                               // someone still edits it
    CHECK(app->keep(number) && !app->openEditor(12345, {}));  // and has saved it, so the new card needs it
    SetEvent(mayEnd.get());
    CHECK(WaitForSingleObject(editor.get(), Patience) == WAIT_OBJECT_0 && exitCodeOf(editor) == 0);
    app.rest();
    CHECK(app->canEdit(number));
    app->release(number);
    CHECK(!app->canEdit(number) && app.files() == 0);

    // Released first, closed afterwards.
    ResetEvent(mayEnd.get());
    CHECK(app.start(screen));
    screen.show({Red});
    CHECK(app->stop(now()));
    CHECK(app.hears("finished", 2));
    const std::uint64_t second = app.last("finished").number;
    std::filesystem::remove(app.last("finished").file);
    const Handle again = app->openEditor(second, {});
    app->release(second);
    CHECK(again && app->canEdit(second));
    SetEvent(mayEnd.get());
    CHECK(waitFor([&] { return !app->canEdit(second); }, [&] { return app.step(); }));
    CHECK(app.files() == 0);
}

// The other process of the test above.
int beEditor(const wchar_t* event) {
    const Handle mayEnd(OpenEventW(SYNCHRONIZE, FALSE, event));
    return mayEnd && WaitForSingleObject(mayEnd.get(), 30000) == WAIT_OBJECT_0 ? 0 : 1;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc > 2 && std::wstring_view(argv[1]) == L"editor") {
        return beEditor(argv[2]);
    }
    if (!endAllWithThis()) {
        return 1;
    }
    try {
        for (const auto test : {stopsAndHandsOver, recordsOneAtATime, movesItsArea, saysThatItCannotStart, saysThatNothingWasRecorded,
                                saysWhyItEnded, takesCancelBack, forgetsWhatWasCanceled, hurriesOnceSomebodyWaits, finishesSeveralAtOnce,
                                keepsWhatCouldBeWritten, pausesFromTheTray, rescuesWhileTheAppHangs, doesNotWaitForeverToRescue,
                                finishesBeforeTheAppEnds, finishesBeforeWindowsEnds, cleansUpWhatIsNoGif, keepsItWhileItsEditorIsOpen}) {
            const OwnFolder folder;
            test(folder.path());
        }
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    return checkResult();
}

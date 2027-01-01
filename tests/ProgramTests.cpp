// The program as separate processes: one app, one settings window, and what they do when they are
// started again. Nothing reaches the screen, and all places are this test's own.
//
// The test starts itself for the others, with the name of its places before the usual words.

#include "Check.h"
#include "GifSamples.h"
#include "OnWindows.h"
#include "app/Giving.h"
#include "app/HandOver.h"
#include "app/Program.h"
#include "app/Removal.h"
#include "app/Session.h"
#include "app/Shell.h"
#include "clipboard/MemoryBoard.h"
#include "core/Hints.h"
#include "core/WaitingNote.h"
#include "files/GivenCopies.h"
#include "files/Png.h"
#include "recorder/RecordingFiles.h"
#include "settings/SettingsStore.h"
#include "win/Com.h"
#include "win/PcLock.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

using namespace snip;
using namespace snip::app;
using link::Link;
using link::Role;
namespace fs = std::filesystem;
using namespace std::chrono_literals;

namespace {

constexpr wchar_t HangWord[] = L"--hang";  // only this test knows it

Setup setupFor(const std::wstring& name) {
    const fs::path folder = fs::temp_directory_path() / name;
    return {.places = {.ownFolder = (folder / L"own").wstring(),
                       .registry = L"Software\\" + name,
                       .usualFolder = {.path = (folder / L"Screenshots").wstring(), .name = L"Screenshots"},
                       .apart = name,
                       .isTest = true},
            .signIn = L"Software\\" + name + L"\\SignIn",
            .classes = L"Software\\" + name + L"\\Classes",
            .startSelf = [name](const std::wstring& words) { return startSelf(name + L" " + words); },
            .firstWords = {name}};
}

template <typename Holds>
bool waitFor(Holds holds) {
    return test::waitFor(holds, test::sleepBriefly);
}

bool endsWell(const Handle& process) {
    if (!process || WaitForSingleObject(process.get(), test::Patience) != WAIT_OBJECT_0) {
        std::fputs(process ? "a process doesn't end\n" : "a process didn't start\n", stderr);
        return false;
    }
    const DWORD code = test::exitCodeOf(process);
    if (code != 0) {
        std::fprintf(stderr, "a process ended with 0x%08lX\n", code);
    }
    return code == 0;
}

DWORD processOf(HWND window) {
    DWORD process = 0;
    GetWindowThreadProcessId(window, &process);
    return process;
}

// The window with Windows' own controls that belongs to that process.
HWND controlsWindowOf(DWORD process) {
    // All at once. Going from one window to the next ends early if another test closes one meanwhile.
    std::pair<DWORD, HWND> search{process, nullptr};
    EnumWindows(
        [](HWND window, LPARAM data) -> BOOL {
            auto& [wanted, found] = *reinterpret_cast<std::pair<DWORD, HWND>*>(data);
            wchar_t name[64]{};
            GetClassNameW(window, name, 64);
            if (std::wstring_view(name) == L"SnippingControls" && processOf(window) == wanted && IsWindowVisible(window)) {
                found = window;
            }
            return found == nullptr;
        },
        reinterpret_cast<LPARAM>(&search));
    return search.second;
}

bool close(DWORD process) {
    HWND const window = controlsWindowOf(process);
    return window && PostMessageW(window, WM_CLOSE, 0, 0);
}

void runsOnce(const Setup& setup) {
    const std::wstring& name = setup.places.apart;
    const auto start = std::chrono::steady_clock::now();
    const Handle app = setup.startSelf(QuietWord);
    CHECK(waitFor([&] { return Link::find(Role::App, name) != nullptr; }));
    const std::chrono::duration<double, std::milli> took = std::chrono::steady_clock::now() - start;
    std::printf("app started in %.0f ms\n", took.count());
    HWND const there = Link::find(Role::App, name);

    CHECK(endsWell(setup.startSelf(QuietWord)));
    CHECK(Link::find(Role::App, name) == there && !Link::find(Role::Settings, name));

    // By hand it opens the settings, and the second time the same ones.
    CHECK(endsWell(setup.startSelf(L"")));
    CHECK(waitFor([&] { return Link::find(Role::Settings, name) != nullptr; }));
    const DWORD settings = processOf(Link::find(Role::Settings, name));
    CHECK(settings != processOf(there));
    CHECK(waitFor([&] { return controlsWindowOf(settings) != nullptr; }));
    CHECK(endsWell(setup.startSelf(L"")) && endsWell(setup.startSelf(SettingsWord)));
    CHECK(processOf(Link::find(Role::Settings, name)) == settings);

    // Closing it ends its process and leaves the app alone.
    const Handle process(OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, settings));
    CHECK(close(settings));
    CHECK(endsWell(process) && !Link::find(Role::Settings, name));
    CHECK(WaitForSingleObject(app.get(), 0) == WAIT_TIMEOUT);

    CHECK(Session::end(name));
    CHECK(endsWell(app) && !Link::find(Role::App, name) && !Session::end(name));
}

// While nobody wants anything of it, it does nothing at all.
void restsWhileNobodyNeedsIt(const Setup& setup) {
    const Handle app = setup.startSelf(QuietWord);
    CHECK(waitFor([&] { return Link::find(Role::App, setup.places.apart) != nullptr; }));
    Sleep(1000);
    const auto work = [&] {
        FILETIME unused;
        FILETIME kernel;
        FILETIME user;
        GetProcessTimes(app.get(), &unused, &unused, &kernel, &user);
        const auto of = [](const FILETIME& time) { return static_cast<double>(std::uint64_t{time.dwHighDateTime} << 32 | time.dwLowDateTime) / 1e4; };
        return of(kernel) + of(user);
    };
    const double before = work();
    Sleep(3000);
    const double spent = work() - before;
    std::printf("three seconds of doing nothing took %.1f ms of work\n", spent);
    CHECK(spent < 20);
    CHECK(Session::end(setup.places.apart) && endsWell(app));
}

void opensItsSettingsAtTheFirstStart(const Setup& setup) {
    const std::wstring& name = setup.places.apart;
    // Two at the same moment, as after an impatient second double click
    const Handle first = setup.startSelf(L"");
    const Handle second = setup.startSelf(L"");
    CHECK(waitFor([&] { return Link::find(Role::Settings, name) != nullptr; }));
    CHECK(waitFor([&] {
        return (WaitForSingleObject(first.get(), 0) == WAIT_OBJECT_0) != (WaitForSingleObject(second.get(), 0) == WAIT_OBJECT_0);
    }));
    const DWORD settings = processOf(Link::find(Role::Settings, name));
    CHECK(waitFor([&] { return controlsWindowOf(settings) != nullptr; }));
    const Handle process(OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, settings));
    CHECK(close(settings));
    CHECK(endsWell(process));
    CHECK(Session::end(name));
    CHECK(endsWell(first) && endsWell(second));
}

void welcomesSomeoneNew(const Setup& setup) {
    const std::wstring& name = setup.places.apart;
    const SettingsStore store(setup.places.registry);
    const Handle app = setup.startSelf(NewWord);
    // It says how to take a snip, and opens nothing.
    CHECK(waitFor([&] { return store.loadHints() == static_cast<std::uint32_t>(Hint::Welcome); }));
    CHECK(waitFor([&] { return Link::find(Role::App, name) != nullptr; }));
    Sleep(500);
    CHECK(!Link::find(Role::Settings, name));
    CHECK(Session::end(name) && endsWell(app));
    SignIn(setup.signIn).set(false);
}

void startsAtSignIn(const Setup& setup) {
    const SignIn signIn(setup.signIn);
    CHECK(!signIn.isOn());
    signIn.set(true);
    CHECK(signIn.isOn());
    const std::wstring line = readWords(HKEY_CURRENT_USER, (setup.signIn + L"\\Run").c_str(), L"Snipping");
    CHECK(line.starts_with(L'"') && line.ends_with(L"ProgramTests.exe\" --quiet"));

    // Switched off in Task Manager, and on again here
    const std::wstring approved = setup.signIn + L"\\Explorer\\StartupApproved\\Run";
    const BYTE off[12] = {3};
    RegSetKeyValueW(HKEY_CURRENT_USER, approved.c_str(), L"Snipping", REG_BINARY, off, sizeof off);
    CHECK(!signIn.isOn());
    signIn.set(true);
    CHECK(signIn.isOn());
    signIn.set(false);
    CHECK(!signIn.isOn());
}

std::wstring wordsAt(const std::wstring& place, const wchar_t* name) {
    return readWords(HKEY_CURRENT_USER, place.c_str(), name);
}

void savesWhereFileExplorerSays(const Setup& setup) {
    const std::wstring& name = setup.places.apart;
    const SettingsStore store(setup.places.registry);
    // The app isn't running, so this starts it.
    const Handle app = setup.startSelf(L"--save-here \"C:\\\"");
    CHECK(waitFor([&] { return store.loadFolders().chosen == L"C:\\"; }));
    // It is running, so this only tells it.
    CHECK(endsWell(setup.startSelf(L"--save-here \"C:\\Windows\"")));
    CHECK(waitFor([&] { return store.loadFolders().chosen == L"C:\\Windows"; }));
    CHECK(!Link::find(Role::Settings, name));

    for (const wchar_t* const kind : {L"Directory", L"Directory\\Background", L"Drive"}) {
        const std::wstring entry = setup.classes + L"\\" + kind + L"\\shell\\SnippingSaveHere";
        CHECK(wordsAt(entry, L"MUIVerb") == L"Save snips here");
        CHECK(wordsAt(entry + L"\\command", nullptr).ends_with(L"ProgramTests.exe\" --save-here \"%V\""));
    }
    Settings off;
    off.explorerMenu = false;
    store.save(off, {});
    CHECK(waitFor([&] { return wordsAt(setup.classes + L"\\Drive\\shell\\SnippingSaveHere", L"MUIVerb").empty(); }));
    store.save({}, off);
    CHECK(Session::end(name) && endsWell(app));
}

void findsWhatACrashLeft(const Setup& setup) {
    // A recording was running when the app went. Its GIF is there up to the last whole frame, and
    // goes into the folder that is chosen now.
    const fs::path work = fs::temp_directory_path() / setup.places.apart / L"Recorded";
    fs::create_directories(work);
    const fs::path recordings = fs::path(setup.places.ownFolder) / L"Recordings";
    fs::create_directories(recordings);
    auto gif = test::encode({{.picture = test::plain(8, 8, 0xFF0000), .delay = test::Hundredths{10}}});
    gif.pop_back();  // the byte that ends it
    std::ofstream(recorder::unfinishedGifIn(recordings), std::ios::binary)
        .write(reinterpret_cast<const char*>(gif.data()), static_cast<std::streamsize>(gif.size()));
    const SettingsStore store(setup.places.registry);
    const FolderSettings before = store.loadFolders();
    FolderSettings chosen = before;
    chosen.chosen = work.wstring();
    store.saveFolders(chosen, before);

    const Handle app = setup.startSelf(QuietWord);
    const auto isSaved = [&] {
        const auto files = fs::directory_iterator(work);
        return std::any_of(begin(files), end(files), [](const auto& file) { return file.path().extension() == L".gif"; });
    };
    CHECK(waitFor(isSaved));
    CHECK(fs::is_empty(recordings));
    CHECK(Session::end(setup.places.apart) && endsWell(app));
    store.saveFolders(before, chosen);
}

void opensADrawingOnce(const Setup& setup) {
    const fs::path file = fs::temp_directory_path() / setup.places.apart / L"a.png";
    std::ofstream(file, std::ios::binary) << "no picture";
    const std::wstring words = wordsFor({.taken = 77, .file = file.wstring(), .saved = {}});
    CHECK(endsWell(setup.startSelf(words)));  // there is nothing to draw on

    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const auto png = files::toPng(Image(300, 200));
    std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
    const auto start = std::chrono::steady_clock::now();
    const Handle first = setup.startSelf(words);
    const std::wstring name = setup.places.apart + L"-snip-77";
    CHECK(waitFor([&] { return Link::find(Role::Editor, name) != nullptr; }));
    const DWORD process = processOf(Link::find(Role::Editor, name));
    CHECK(waitFor([&] { return controlsWindowOf(process) != nullptr; }));
    std::printf("window for drawing after %.0f ms\n",
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
    CHECK(endsWell(setup.startSelf(words)));  // the second one only brings the first forward
    CHECK(WaitForSingleObject(first.get(), 0) == WAIT_TIMEOUT);
    CHECK(close(process));
    CHECK(endsWell(first));
}

void takesThePlaceOfOneThatHasEnded(const std::wstring& name) {
    const std::wstring place = name + L"place";
    auto before = std::make_unique<OnlyOne>(place);
    CHECK(before->isFirst() && !OnlyOne(place).isFirst());
    // Somebody is there and hears it.
    int told = 0;
    CHECK(!OnlyOne(place, [&] { return ++told == 3; }).isFirst() && told == 3);
    // Nobody hears it any more, and after a moment the place is free.
    std::jthread ending([&] {
        Sleep(200);
        before.reset();
    });
    CHECK(OnlyOne(place, [] { return false; }).isFirst());
}

void startsAgainAtOnce(const Setup& setup) {
    for (int i = 0; i < 5; ++i) {
        const Handle app = setup.startSelf(QuietWord);
        CHECK(waitFor([&] { return Link::find(Role::App, setup.places.apart) != nullptr; }));
        TerminateProcess(app.get(), 0);  // as after a hang, with nothing in between
    }
    const Handle last = setup.startSelf(QuietWord);
    CHECK(waitFor([&] { return Link::find(Role::App, setup.places.apart) != nullptr; }));
    CHECK(WaitForSingleObject(last.get(), 300) == WAIT_TIMEOUT);
    CHECK(Session::end(setup.places.apart) && endsWell(last));
}

void endsEverythingForSetup(const Setup& setup) {
    const std::wstring& name = setup.places.apart;
    const fs::path file = fs::temp_directory_path() / name / L"b.png";
    const auto png = files::toPng(Image(300, 200));
    std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
    const Handle app = setup.startSelf(QuietWord);
    const Handle settings = setup.startSelf(SettingsWord);
    const Handle drawing = setup.startSelf(wordsFor({.taken = 78, .file = file.wstring(), .saved = {}}));
    const auto isOurs = [&](DWORD process) {
        return process == GetProcessId(app.get()) || process == GetProcessId(settings.get()) || process == GetProcessId(drawing.get());
    };
    const auto isThere = [&] {
        return std::array{Link::find(Role::App, name) != nullptr, controlsWindowOf(GetProcessId(settings.get())) != nullptr,
                          controlsWindowOf(GetProcessId(drawing.get())) != nullptr};
    };
    if (!waitFor([&] { return isThere() == std::array{true, true, true}; })) {
        const auto there = isThere();
        const Handle* const processes[]{&app, &settings, &drawing};
        for (std::size_t i = 0; i < there.size(); ++i) {
            std::fprintf(stderr, "%s: %s, %s\n", std::array{"app", "settings", "drawing"}[i], there[i] ? "is there" : "didn't come",
                         WaitForSingleObject(processes[i]->get(), 0) == WAIT_TIMEOUT
                             ? "still runs"
                             : ("ended with " + std::to_string(test::exitCodeOf(*processes[i]))).c_str());
        }
        CHECK(!"all three are there");
    }
    CHECK(endRunning(isOurs, 20s));
    CHECK(endsWell(app) && endsWell(settings) && endsWell(drawing));
    CHECK(endRunning(isOurs, 0s));  // there is nothing left to end
}

void leavesNothingBehindWhenRemoved(const Setup& setup) {
    const fs::path folder = fs::temp_directory_path() / setup.places.apart;
    const fs::path own = setup.places.ownFolder;
    fs::create_directories(folder / L"Receipts");
    fs::create_directories(own);
    // One snip waits for a folder that is there again, one for a folder that never comes back, and
    // one was only copied.
    const auto put = [](const fs::path& file, const std::wstring& words) {
        std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char*>(words.data()), static_cast<std::streamsize>(words.size() * sizeof(wchar_t)));
    };
    const auto waits = [&](const wchar_t* stem, const fs::path& where) {
        put(own / (std::wstring(stem) + L".png"), L"a picture");
        put(own / (std::wstring(stem) + L".png.waiting"),
            write(WaitingNote{.folder = folderAt(where.wstring()), .stem = stem, .fileTime = files::Moment::now().fileTime}));
    };
    waits(L"one", folder / L"Receipts");
    waits(L"two", folder / L"gone");
    put(own / L"three.png", L"a picture");
    SignIn(setup.signIn).set(true);
    ExplorerMenu(setup.classes).show(true);
    // A GIF that wasn't finished in time, up to its last whole frame
    fs::create_directories(own / L"Recordings");
    auto gif = test::encode({{.picture = test::plain(8, 8, 0xFF0000), .delay = test::Hundredths{10}}});
    gif.pop_back();
    std::ofstream(recorder::unfinishedGifIn(own / L"Recordings"), std::ios::binary)
        .write(reinterpret_cast<const char*>(gif.data()), static_cast<std::streamsize>(gif.size()));
    // It goes into the folder that is chosen. A test before this one has chosen one of Windows' own,
    // where an administrator can save.
    const SettingsStore store(setup.places.registry);
    FolderSettings chosen = store.loadFolders();
    chosen.chosen = (folder / L"gone").wstring();
    store.saveFolders(chosen, store.loadFolders());

    const auto nobody = [](DWORD) { return false; };
    saveTheRest(setup);
    const auto saved = fs::directory_iterator(setup.places.usualFolder.path);
    CHECK(std::any_of(begin(saved), end(saved), [](const auto& file) { return file.path().extension() == L".gif"; }));
    CHECK(fs::exists(own) && SignIn(setup.signIn).isOn());  // until it is certain that the program goes
    // One that nobody can save now, because another program has it open
    const fs::path kept = recorder::unfinishedGifIn(own / L"Recordings");
    std::ofstream(kept, std::ios::binary) << "GIF89a";
    const LeftBehind unsaved = leaveNothingBehind(setup, nobody);
    CHECK(unsaved.folder == own.wstring() && unsaved.isUnsaved && fs::exists(kept));
    fs::remove(kept);
    // Somebody has opened a copy in Paint and saved another picture beside it. That is theirs.
    const files::Written copy = files::giveCopy(own.wstring(), L"three.png", std::as_bytes(std::span("a picture")));
    const fs::path theirs = own / files::GivenFolder / L"Trip" / L"mine.png";
    fs::create_directories(theirs.parent_path());
    std::ofstream(theirs, std::ios::binary) << "a picture";
    std::ofstream(own / L"mine.jpg", std::ios::binary) << "a picture";
    const LeftBehind beside = leaveNothingBehind(setup, nobody);
    CHECK(copy.error == ERROR_SUCCESS && beside.folder == (own / files::GivenFolder).wstring() && !beside.isUnsaved);
    CHECK(fs::exists(theirs) && !fs::exists(copy.path) && !fs::exists(own / L"three.png") && !fs::exists(own / L"Recordings"));
    fs::remove_all(own / files::GivenFolder);
    CHECK(leaveNothingBehind(setup, nobody).folder == own.wstring() && fs::exists(own / L"mine.jpg"));
    fs::remove(own / L"mine.jpg");
    CHECK(leaveNothingBehind(setup, nobody).folder.empty());
    CHECK(fs::exists(folder / L"Receipts" / L"one.png") && fs::exists(fs::path(setup.places.usualFolder.path) / L"two.png"));
    CHECK(!fs::exists(own));
    CHECK(!SignIn(setup.signIn).isOn() && wordsAt(setup.classes + L"\\Drive\\shell\\SnippingSaveHere", L"MUIVerb").empty());
    HKEY settings = nullptr;
    CHECK(RegOpenKeyExW(HKEY_CURRENT_USER, setup.places.registry.c_str(), 0, KEY_READ, &settings) == ERROR_FILE_NOT_FOUND);
    saveTheRest(setup);
    CHECK(leaveNothingBehind(setup, nobody).folder.empty());  // twice does no harm

    // Somebody still works on a drawing, and saves it through this folder.
    fs::create_directories(own);
    const Handle settingsWindow = setup.startSelf(SettingsWord);
    const auto isOurs = [&](DWORD process) { return process == GetProcessId(settingsWindow.get()); };
    CHECK(waitFor([&] { return controlsWindowOf(GetProcessId(settingsWindow.get())) != nullptr; }));
    CHECK(leaveNothingBehind(setup, isOurs).folder.empty());
    CHECK(fs::exists(own));
    CHECK(endRunning(isOurs, 20s) && endsWell(settingsWindow));
}

// The other program gets a file of its own, and the process that hands it over is told which.
void givesPicturesAway() {
    const ComHere com;
    const test::OwnFolder folder(L"Giving");
    std::wstring words;
    Setup setup;
    const test::OwnKey key(L"Giving");
    setup.places.ownFolder = folder.path().wstring();
    setup.places.registry = key.name();
    setup.startSelf = [&words](const std::wstring& said) {
        words = said;
        return Handle();
    };
    Image picture(4, 3);
    std::ranges::fill(picture.pixels(), std::byte{0xFF});
    HWND const window = GetDesktopWindow();
    givePicture(setup, StartOrder::Give::To::Print, window, picture, L"plan");
    const std::wstring file = (folder.path() / files::GivenFolder / L"plan.png").wstring();
    CHECK(words == wordsFor(StartOrder::Give{.to = StartOrder::Give::To::Print, .file = file, .window = reinterpret_cast<std::uintptr_t>(window)}));
    const auto bytes = files::readWhole(file);
    const auto back = bytes ? files::fromPng(*bytes) : std::nullopt;
    CHECK(back && back->width() == 4 && back->height() == 3);

    // Something is hidden in it now, and there is no room for the new one. Nobody may get the one from before.
    std::ranges::fill(picture.pixels(), std::byte{0x80});
    setup.places.write = [](const std::wstring&, std::span<const std::byte>) { return static_cast<DWORD>(ERROR_DISK_FULL); };
    givePicture(setup, StartOrder::Give::To::Share, window, picture, L"plan");
    const StartOrder order = readStartOrder(std::vector<std::wstring>{L"--share", L"?", L"5"});
    CHECK(words.starts_with(L"--share \"?\" ") && order.as == StartOrder::As::Give && files::stampOf(order.give.file) == 0);
    CHECK(files::readWhole(file) == bytes);
}

void tellsWhenThePersonIsAway(const std::wstring& name) {
    std::vector<bool> heard;
    int endings = 0;
    const Session session({.away = [&](bool away) { heard.push_back(away); }, .ending = [&] { ++endings; }}, name + L"away");
    if (isPcLocked()) {
        CHECK(heard == std::vector{true});
        SendMessageW(session.window(), WM_WTSSESSION_CHANGE, WTS_SESSION_UNLOCK, 0);
    }
    heard.clear();
    const auto send = [&](UINT message, WPARAM what) { SendMessageW(session.window(), message, what, 0); };
    send(WM_WTSSESSION_CHANGE, WTS_SESSION_LOCK);
    send(WM_POWERBROADCAST, PBT_APMSUSPEND);
    send(WM_POWERBROADCAST, PBT_APMRESUMEAUTOMATIC);
    send(WM_POWERBROADCAST, PBT_APMRESUMESUSPEND);
    CHECK(heard == std::vector{true});  // awake, but still locked
    send(WM_WTSSESSION_CHANGE, WTS_SESSION_UNLOCK);
    CHECK((heard == std::vector{true, false}));
    CHECK(SendMessageW(session.window(), WM_QUERYENDSESSION, 0, 0) == TRUE);
    send(WM_ENDSESSION, FALSE);  // someone else said no
    CHECK(endings == 0);
    send(WM_ENDSESSION, TRUE);
    CHECK(endings == 1);
}

// The program that hangs: everything of it is real but the view and the recording.
int hang(const Setup& setup) {
    OnlyOne only(L"SnippingApp" + setup.places.apart);
    std::optional<App> app;
    HandOver handOver({.takeAway = [] {},
                       .onAppsThread = [&app](std::function<void()> work) { app->later(std::move(work)); },
                       .letGo =
                           [&] {
                               app->finish();
                               app->letGo();
                               only.letGo();
                           },
                       .startNext = [&setup] { (void)setup.startSelf(QuietWord); },
                       .rescue =
                           [&setup](std::chrono::milliseconds) {
                               // Ready only after the next process has looked for it.
                               Sleep(1500);
                               auto gif = test::encode({{.picture = test::plain(8, 8, 0x00FF00), .delay = test::Hundredths{10}}});
                               std::ofstream(recorder::unfinishedGifIn(fs::path(setup.places.ownFolder) / L"Recordings"), std::ios::binary)
                                   .write(reinterpret_cast<const char*>(gif.data()), static_cast<std::streamsize>(gif.size()));
                           },
                       .end = [] { TerminateProcess(GetCurrentProcess(), 7); }},
                      setup.places.apart);
    App::Doors doors{.showInExplorer = [](bool) {},
                     .useShortcuts = [](const Settings&) {},
                     .changed = [] {},
                     .makeClipboard = [](App::Doors::Copied copied) { return std::make_unique<clipboard::MemoryBoard>(std::move(copied)); }};
    app.emplace(setup.places, std::move(doors));
    const ULONGLONG start = GetTickCount64();
    while (app->step(10)) {
        if (GetTickCount64() - start > 500) {
            handOver.begin();
        }
    }
    Sleep(INFINITE);  // as the view that hangs keeps the rest from ending
    return 0;
}

void goesOnAfterAHang(const Setup& setup) {
    const std::wstring& name = setup.places.apart;
    const fs::path work = fs::temp_directory_path() / name / L"Rescued";
    fs::create_directories(work);
    fs::create_directories(fs::path(setup.places.ownFolder) / L"Recordings");
    const SettingsStore store(setup.places.registry);
    const FolderSettings before = store.loadFolders();
    FolderSettings chosen = before;
    chosen.chosen = work.wstring();
    store.saveFolders(chosen, before);

    const Handle hung = setup.startSelf(HangWord);
    CHECK(waitFor([&] { return Link::find(Role::App, name) != nullptr; }));
    // The next one is there while the first still saves its recording.
    CHECK(waitFor([&] {
        HWND const there = Link::find(Role::App, name);
        return there && processOf(there) != GetProcessId(hung.get());
    }));
    CHECK(WaitForSingleObject(hung.get(), 0) == WAIT_TIMEOUT);
    const Handle next(OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processOf(Link::find(Role::App, name))));
    CHECK(WaitForSingleObject(hung.get(), 10000) == WAIT_OBJECT_0 && test::exitCodeOf(hung) == 7);
    CHECK(waitFor([&] {
        const auto files = fs::directory_iterator(work);
        return std::any_of(begin(files), end(files), [](const auto& file) { return file.path().extension() == L".gif"; });
    }));
    CHECK(Session::end(name) && endsWell(next));
    store.saveFolders(before, chosen);
}

void endsEvenIfAllHangs() {
    std::vector<std::string> steps;
    {
        HandOver handOver({.takeAway = [&] { steps.emplace_back("away"); },
                           .onAppsThread = [](const std::function<void()>&) {},  // which never gets to it
                           .letGo = [&] { steps.emplace_back("let go"); },
                           .startNext = [&] { steps.emplace_back("next"); },
                           .rescue =
                               [&](std::chrono::milliseconds longest) {
                                   steps.push_back(longest < 5s ? "short rescue" : "rescue");
                                   throw std::runtime_error("no recording");
                               },
                           .end = [&] { steps.emplace_back("end"); }},
                          L"nobody");
        handOver.begin();
        handOver.begin();  // it is told again and again
    }
    CHECK((steps == std::vector<std::string>{"away", "short rescue", "next", "end"}));
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc > 1) {
        const std::vector<std::wstring> words(argv + 2, argv + argc);
        if (words == std::vector<std::wstring>{HangWord}) {
            return hang(setupFor(argv[1]));
        }
        return run(readStartOrder(words), setupFor(argv[1]));
    }
    CHECK(test::endAllWithThis());
    const std::wstring name = test::ownName(L"Program");
    const test::OwnFolder folder(L"Program");
    const test::OwnKey key(L"Program");
    const Setup setup = setupFor(name);
    startsAtSignIn(setup);
    givesPicturesAway();
    tellsWhenThePersonIsAway(name);
    runsOnce(setup);
    restsWhileNobodyNeedsIt(setup);
    opensItsSettingsAtTheFirstStart(setup);
    welcomesSomeoneNew(setup);
    savesWhereFileExplorerSays(setup);
    findsWhatACrashLeft(setup);
    opensADrawingOnce(setup);
    takesThePlaceOfOneThatHasEnded(name);
    startsAgainAtOnce(setup);
    endsEvenIfAllHangs();
    goesOnAfterAHang(setup);
    endsEverythingForSetup(setup);
    leavesNothingBehindWhenRemoved(setup);
    return snip::test::checkResult();
}

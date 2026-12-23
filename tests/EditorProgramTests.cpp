// The GIF editor as a process of its own, with the real app at the other end. It is used the way
// Narrator does it. Nothing reaches the screen, and all places are this test's own.
//
// The test starts itself for the editor, with the name of its places before the usual words.

#include "Check.h"
#include "GifReader.h"
#include "GifSamples.h"
#include "Narrator.h"
#include "OnWindows.h"
#include "app/App.h"
#include "app/Program.h"
#include "app/Removal.h"
#include "app/Session.h"
#include "app/Shell.h"
#include "clipboard/MemoryBoard.h"
#include "files/Disk.h"
#include "recorder/ClipWriter.h"
#include "recorder/RecordingFiles.h"
#include "recorder/RecordingNumber.h"
#include "recorder/editor/AppLink.h"
#include "recorder/editor/window/RunEditor.h"

#include <windows.h>

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <future>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

using namespace std::chrono_literals;
using namespace snip;
using namespace snip::test;
using namespace snip::recorder;
using app::App;
using app::Setup;
using link::Link;
using link::Role;
using recorder::editor::Recording;
namespace fs = std::filesystem;

namespace {

Setup setupFor(const std::wstring& name) {
    const fs::path folder = fs::temp_directory_path() / name;
    return {.places = {.ownFolder = (folder / L"own").wstring(),
                       .registry = L"Software\\" + name,
                       .usualFolder = {.path = (folder / L"Client work").wstring(), .name = L"Client work"},
                       .apart = name,
                       .isTest = true},
            .signIn = L"Software\\" + name + L"\\SignIn",
            .classes = L"Software\\" + name + L"\\Classes",
            .startSelf = [name](const std::wstring& words) { return app::startSelf(name + L" " + words); },
            .edit = recorder::editor::runEditor};
}

App::Doors closedDoors() {
    return {.pickFolder = [] { return std::nullopt; },
            .openFolder = [](const std::wstring&) {},
            .recycle = [](const std::wstring&) { return false; },
            .dragOut = [](const std::wstring&) {},
            .showMenu = [](POINT, const auto&) { return std::nullopt; },
            .showInExplorer = [](bool) {},
            .useShortcuts = [](const Settings&) {},
            .changed = [] {},
            .openSettings = [] {},
            .startSnip = [] {},
            .draw = [](const StartOrder::Snip&) {},
            .end = [] {},
            .makeClipboard = [](app::App::Doors::Copied copied) {
                return std::make_unique<clipboard::MemoryBoard>(std::move(copied));
            },
            .recorder = {.canEdit = [](std::uint64_t) { return true; },
                         .openEditor = [](std::uint64_t, const SavedFile&) {},
                         .release = [](std::uint64_t) {},
                         .keep = [](std::uint64_t) { return true; },
                         .undoCancel = [](std::uint64_t) {},
                         .forgetCanceled = [](std::uint64_t) {},
                         .trayLines = [] { return std::vector<TrayItem>{}; },
                         .trayChosen = [](int) {}}};
}

// A recording of four frames that the app has saved, and the editor for it.
struct Journey {
    explicit Journey(const wchar_t* what)
        : name(ownName(what)), folder(what), key(what), setup(setupFor(name)) {
        fs::create_directories(recordings);
        fs::create_directories(work);
        app.emplace(setup.places, closedDoors());
        app->chooseFolder(setup.places.usualFolder);

        Clip& clip = recording.clip;
        clip.store = std::make_shared<PictureStore>(64, 48, std::make_unique<FileBlocks>(recordings));
        for (std::uint32_t i = 0; i < 4; ++i) {
            clip.frames.push_back({.picture = std::make_shared<const StoredPicture>(clip.store->add(plain(64, 48, i + 1))),
                                   .pointer = {},
                                   .delay = Hundredths{10}});
        }
        clip.view.crop = clip.store->area();
        const fs::path file = unfinishedGifIn(recordings);
        {
            GifFile gif(file);
            gif::EncodingThreads threads(2);
            CHECK(writeGif(clip, gif, threads, {}));
            recording.gifBytes = gif.size();
        }
        app->gifTaken(recording.number, file.wstring(), std::make_shared<const Image>(plain(64, 48, 1)), {0, 0, 64, 48});
        CHECK(until([&] { return framesSaved() == 4; }));
        const std::wstring place = fs::directory_iterator(work)->path().wstring();
        recording.saved = {.place = place, .stamp = files::stampOf(place)};
    }

    // The app goes on meanwhile, if it is there.
    bool until(const std::function<bool()>& holds, DWORD longestMs = 15000) {
        return test::waitFor(holds, [&] { return app ? app->step(10) : sleepBriefly(); }, longestMs);
    }
    [[nodiscard]] Handle open() const {
        return recorder::editor::openEditor(recording, thisProgram(), {name, EditorWord, std::to_wstring(recording.number)}, name);
    }
    // The editor's window, once it can be used.
    HWND windowOf(const Handle& editor) {
        const DWORD id = GetProcessId(editor.get());
        HWND found = nullptr;
        until([&] {
            for (HWND window = nullptr; (window = FindWindowExW(nullptr, window, L"SnippingControls", nullptr)) != nullptr;) {
                DWORD process = 0;
                GetWindowThreadProcessId(window, &process);
                if (process == id && IsWindowVisible(window)) {
                    found = window;
                }
            }
            return found != nullptr;
        });
        CHECK(found != nullptr);
        return found;
    }
    bool asNarrator(HWND window, const std::function<bool(const Reader&)>& act) {
        return test::asNarrator(window, [this](const auto& holds) { until(holds, 30000); }, act);
    }
    bool hasEnded(const Handle& process) {
        return until([&] { return WaitForSingleObject(process.get(), 0) == WAIT_OBJECT_0; }) && exitCodeOf(process) == 0;
    }
    // In the only GIF of the folder. Nothing if there is none, or it is just being replaced.
    [[nodiscard]] std::size_t framesSaved() const {
        std::vector<fs::path> files;
        for (const auto& each : fs::directory_iterator(work)) {
            // While it is being written it is there already, whole or not, but has another name.
            if (each.path().extension() == L".gif") {
                files.push_back(each.path());
            }
        }
        if (files.size() != 1) {
            return 0;
        }
        std::ifstream in(files.front(), std::ios::binary);
        const std::string bytes{std::istreambuf_iterator<char>(in), {}};
        if (bytes.empty()) {
            return 0;
        }
        return readGif(std::as_bytes(std::span(bytes))).frames.size();
    }
    [[nodiscard]] std::ptrdiff_t leftInRecordings() const { return std::distance(fs::directory_iterator(recordings), {}); }

    std::wstring name;
    OwnFolder folder;
    OwnKey key;
    Setup setup;
    fs::path recordings = folder / L"own" / L"Recordings";
    fs::path work = folder / L"Client work";
    Recording recording{.number = newRecordingNumber()};
    std::optional<App> app;
};

bool deleteOneFrame(const Reader& reader) { return reader.press(L"Delete frame"); }

void savesOverTheOldGif() {
    Journey journey(L"save");
    const Handle editor = journey.open();
    const HWND window = journey.windowOf(editor);
    CHECK(journey.asNarrator(window, [](const Reader& reader) { return deleteOneFrame(reader) && reader.press(L"Save"); }));
    CHECK(journey.until([&] { return journey.framesSaved() == 3; }));
    CHECK(journey.asNarrator(window, [](const Reader& reader) {
        return reader.hasNo(L"Finishing the GIF", UIA_TextControlTypeId) && deleteOneFrame(reader) && reader.press(L"Save");
    }));
    CHECK(journey.until([&] { return journey.framesSaved() == 2; }));
    CHECK(journey.asNarrator(window, [](const Reader& reader) { return reader.hasNo(L"Finishing the GIF", UIA_TextControlTypeId); }));
    PostMessageW(window, WM_CLOSE, 0, 0);
    CHECK(journey.hasEnded(editor));
    CHECK(journey.leftInRecordings() == 1);  // the pictures of the recording, which are ours
}

void savesAfterTheWindowIsClosed() {
    Journey journey(L"close");
    const Handle editor = journey.open();
    const HWND window = journey.windowOf(editor);
    CHECK(journey.asNarrator(window, deleteOneFrame));
    PostMessageW(window, WM_CLOSE, 0, 0);
    CHECK(journey.asNarrator(window, [](const Reader& reader) {
        return reader.has(L"Do you want to save changes to this GIF?", UIA_TextControlTypeId) && reader.press(L"Save");
    }));
    CHECK(journey.hasEnded(editor) && journey.until([&] { return journey.framesSaved() == 3; }));
    CHECK(journey.leftInRecordings() == 1);
}

void saysThatTheFileIsInUse() {
    Journey journey(L"busy");
    const Handle editor = journey.open();
    const HWND window = journey.windowOf(editor);
    const Handle user(CreateFileW(journey.recording.saved.place.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                  OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    CHECK(journey.asNarrator(window, [](const Reader& reader) {
        return deleteOneFrame(reader) && reader.press(L"Save") &&
               reader.has(L"Couldn't save the changes.\nAnother app is using this file.", UIA_TextControlTypeId);
    }));
    CHECK(IsWindowVisible(window) && journey.framesSaved() == 4);
    PostMessageW(window, WM_CLOSE, 0, 0);
    CHECK(journey.asNarrator(window, [](const Reader& reader) {
        return reader.has(L"Do you want to save changes to this GIF?", UIA_TextControlTypeId) && reader.press(L"Don't save");
    }));
    CHECK(journey.hasEnded(editor));
}

void opensOnce() {
    Journey journey(L"twice");
    const Handle first = journey.open();
    const Handle second = journey.open();  // before the first one can be found
    CHECK(first && second);
    const auto isOver = [](const Handle& process) { return WaitForSingleObject(process.get(), 0) == WAIT_OBJECT_0; };
    CHECK(journey.until([&] { return isOver(first) != isOver(second); }));
    const Handle& stays = isOver(first) ? second : first;
    CHECK(exitCodeOf(isOver(first) ? first : second) == 0);
    const HWND window = journey.windowOf(stays);
    CHECK(!journey.open());  // it is there now
    PostMessageW(window, WM_CLOSE, 0, 0);
    CHECK(journey.hasEnded(stays));
}

void startsTheAppAgain() {
    Journey journey(L"gone");
    const Handle editor = journey.open();
    const HWND window = journey.windowOf(editor);
    journey.app.reset();
    CHECK(journey.asNarrator(window, [](const Reader& reader) { return deleteOneFrame(reader) && reader.press(L"Save"); }));
    CHECK(journey.until([&] { return journey.framesSaved() == 3; }));  // over the same file, which the new app didn't know
    CHECK(journey.asNarrator(window, [](const Reader& reader) { return reader.hasNo(L"Finishing the GIF", UIA_TextControlTypeId); }));
    PostMessageW(window, WM_CLOSE, 0, 0);
    CHECK(journey.hasEnded(editor));
    CHECK(app::Session::end(journey.name));
    CHECK(journey.until([&] { return !Link::find(Role::App, journey.name); }));
}

void doesNotHoldUpWindows() {
    Journey journey(L"shutdown");
    const Handle editor = journey.open();
    const HWND window = journey.windowOf(editor);
    CHECK(journey.asNarrator(window, deleteOneFrame));
    CHECK(app::Session::end(recorder::editor::editorName(journey.recording.number, journey.name)));
    CHECK(journey.hasEnded(editor));  // without asking about the changes
    CHECK(journey.framesSaved() == 4 && journey.leftInRecordings() == 1);
}

// Windows is in a hurry when it shuts down, and setup isn't.
void setupAsksAboutChanges() {
    Journey journey(L"setup");
    const Handle editor = journey.open();
    const HWND window = journey.windowOf(editor);
    CHECK(journey.asNarrator(window, deleteOneFrame));
    auto ended = std::async(std::launch::async, [process = GetProcessId(editor.get())] {
        return app::endRunning([process](DWORD each) { return each == process; }, std::chrono::seconds(30));
    });
    CHECK(journey.asNarrator(window, [](const Reader& reader) {
        return reader.has(L"Do you want to save changes to this GIF?", UIA_TextControlTypeId) && reader.press(L"Save");
    }));
    CHECK(journey.hasEnded(editor) && ended.get());
    CHECK(journey.until([&] { return journey.framesSaved() == 3; }));
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc > 1) {
        const std::vector<std::wstring> words(argv + 2, argv + argc);
        return app::run(readStartOrder(words), setupFor(argv[1]));
    }
    CHECK(endAllWithThis());
    savesOverTheOldGif();
    savesAfterTheWindowIsClosed();
    saysThatTheFileIsInUse();
    opensOnce();
    startsTheAppAgain();
    doesNotHoldUpWindows();
    setupAsksAboutChanges();
    return checkResult();
}

// The GIF editor as a process of its own, with the real app at the other end. It is used the way
// Narrator does it. Nothing reaches the screen, and all places are this test's own.
//
// The test starts itself for the editor, with the name of its places before the usual words.

#include "Check.h"
#include "GifReader.h"
#include "GifSamples.h"
#include "MadeUpScreen.h"
#include "Narrator.h"
#include "OnWindows.h"
#include "app/App.h"
#include "app/Program.h"
#include "app/RecorderSide.h"
#include "app/Session.h"
#include "app/Shell.h"
#include "clipboard/MemoryBoard.h"
#include "files/Disk.h"
#include "recorder/ClipWriter.h"
#include "recorder/RecordingFiles.h"
#include "recorder/RecordingNumber.h"
#include "recorder/Recordings.h"
#include "recorder/editor/AppLink.h"
#include "recorder/editor/window/RunEditor.h"

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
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

// The app with places of its own, and an editor beside it.
struct Stage {
    explicit Stage(const wchar_t* what) : name(ownName(what)), folder(what), key(what), setup(setupFor(name)) {
        fs::create_directories(recordings);
        fs::create_directories(work);
    }

    // The app goes on meanwhile, if it is there.
    bool until(const std::function<bool()>& holds, DWORD longestMs = 15000) {
        return test::waitFor(holds, [&] { return app ? app->step(10) : sleepBriefly(); }, longestMs);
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
            files.push_back(each.path());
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
    std::optional<App> app;
};

// A recording of four frames that the app has saved, and the editor for it.
struct Journey : Stage {
    explicit Journey(const wchar_t* what) : Stage(what) {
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

    [[nodiscard]] Handle open() const {
        return recorder::editor::openEditor(recording, thisProgram(), {name, EditorWord, std::to_wstring(recording.number)}, name);
    }

    Recording recording{.number = newRecordingNumber()};
};

// The app and the recorder, put together as the program does it. Only the screen is made up.
struct WholeJourney : Stage {
    explicit WholeJourney(const wchar_t* what) : Stage(what) {
        App::Doors doors = closedDoors();
        doors.recorder = app::recorderDoors([this] { return all ? &*all : nullptr; },
                                            [this](std::uint64_t, Handle process) { editor = std::move(process); });
        app.emplace(setup.places, std::move(doors));
        all.emplace(Recordings::Setup{.folder = recordings,
                                      .editor = thisProgram(),
                                      .editorWords = {name, EditorWord},
                                      .later = [this](std::function<void()> what) { app->later(std::move(what)); },
                                      .apart = name,
                                      .isTest = true},
                    app::recorderEvents([this]() -> App& { return *app; }));
        app->chooseFolder(setup.places.usualFolder);
    }

    // Whether the card says that, among other things.
    bool says(const std::wstring& words) {
        return until([&] {
            const auto card = app->card();
            return card && std::ranges::find(card->lines, words) != card->lines.end();
        });
    }
    bool offers(Card::Button button) {
        return until([&] {
            const auto card = app->card();
            return card && std::ranges::find(card->offers, button, &Card::Offer::button) != card->offers.end();
        });
    }
    [[nodiscard]] std::ptrdiff_t gifs() const { return std::distance(fs::directory_iterator(work), {}); }

    MadeUpScreen screen;
    std::optional<Recordings> all;
    Handle editor;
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

void hasWindowsWaitForChanges() {
    Journey journey(L"waiting");
    const Handle editor = journey.open();
    const HWND window = journey.windowOf(editor);
    const auto mayWindowsEnd = [&] { return SendMessageW(window, WM_QUERYENDSESSION, 0, 0) != 0; };
    CHECK(mayWindowsEnd());
    CHECK(journey.asNarrator(window, deleteOneFrame));
    CHECK(!mayWindowsEnd());
    CHECK(journey.asNarrator(window, [](const Reader& reader) {
        return reader.has(L"Do you want to save changes to this GIF?", UIA_TextControlTypeId) && reader.press(L"Save");
    }));
    CHECK(journey.hasEnded(editor) && journey.framesSaved() == 3);
}

void recordsEditsAndSaves() {
    WholeJourney journey(L"whole");
    CHECK(journey.all->start({.area = MadeUpScreen::Area}, journey.screen.source()));
    journey.screen.show({0xFF0000, 0x00FF00});
    CHECK(journey.until([&] { return journey.app->trayState().recorder.size() == 3; }));
    journey.screen.show({0x0000FF, 0xFFFFFF});
    CHECK(journey.all->stop(now()));
    CHECK(journey.says(L"Saved to Client work") && journey.framesSaved() == 4);
    CHECK(journey.app->trayState().recorder.empty());

    // Edit on the card, a change, and Save.
    CHECK(journey.offers(Card::Button::Draw));
    journey.app->pressed(Card::Button::Draw);
    CHECK(journey.until([&] { return journey.editor != nullptr; }));
    const Handle first = std::move(journey.editor);
    const HWND window = journey.windowOf(first);
    CHECK(journey.asNarrator(window, [](const Reader& reader) { return deleteOneFrame(reader) && reader.press(L"Save"); }));
    CHECK(journey.until([&] { return journey.framesSaved() == 3; }) && journey.gifs() == 1);  // the same file
    PostMessageW(window, WM_CLOSE, 0, 0);
    CHECK(journey.hasEnded(first));

    // Once more from the card, this time closed with Save.
    CHECK(journey.offers(Card::Button::Draw));
    journey.app->pressed(Card::Button::Draw);
    CHECK(journey.until([&] { return journey.editor != nullptr; }));
    const Handle second = std::move(journey.editor);
    const HWND again = journey.windowOf(second);
    CHECK(journey.asNarrator(again, [](const Reader& reader) { return deleteOneFrame(reader) && deleteOneFrame(reader); }));
    PostMessageW(again, WM_CLOSE, 0, 0);
    CHECK(journey.asNarrator(again, [](const Reader& reader) {
        return reader.has(L"Do you want to save changes to this GIF?", UIA_TextControlTypeId) && reader.press(L"Save");
    }));
    CHECK(journey.hasEnded(second) && journey.until([&] { return journey.framesSaved() == 2; }) && journey.gifs() == 1);

    // Nobody needs the recording any more when its card goes.
    journey.app->cardClosed();
    CHECK(journey.until([&] { return journey.leftInRecordings() == 0; }));
}

void cancelsAndTakesItBack() {
    WholeJourney journey(L"canceled");
    const auto recordAndCancel = [&] {
        CHECK(journey.all->start({.area = MadeUpScreen::Area}, journey.screen.source()));
        journey.screen.show({0xFF0000, 0x00FF00});
        CHECK(journey.until([&] { return journey.app->trayState().recorder.size() == 3; }));
        journey.app->trayChosen(journey.app->trayState().recorder[2]);
        CHECK(journey.says(L"Recording canceled") && journey.offers(Card::Button::UndoCancel));
    };
    recordAndCancel();
    journey.app->pressed(Card::Button::UndoCancel);
    CHECK(journey.says(L"Saved to Client work") && journey.framesSaved() == 2);

    recordAndCancel();
    journey.app->cardClosed();
    journey.until([&] { return journey.leftInRecordings() == 0; }, 3000);
    CHECK(journey.leftInRecordings() == 0 && journey.gifs() == 1);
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
    hasWindowsWaitForChanges();
    recordsEditsAndSaves();
    cancelsAndTakesItBack();
    return checkResult();
}

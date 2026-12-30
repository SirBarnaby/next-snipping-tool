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
#include "app/Removal.h"
#include "app/Session.h"
#include "app/Shell.h"
#include "clipboard/MemoryBoard.h"
#include "core/RecordingNumber.h"
#include "files/Disk.h"
#include "recorder/ClipWriter.h"
#include "recorder/RecordingFiles.h"
#include "recorder/Recordings.h"
#include "recorder/editor/AppLink.h"
#include "recorder/editor/window/RunEditor.h"
#include "recorder/gif/GifEncoder.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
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
#include <string_view>
#include <utility>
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
            .dragOut = [](const std::wstring&, const Image&) {},
            .showMenu = [](POINT, const auto&) { return std::nullopt; },
            .showInExplorer = [](bool) {},
            .useShortcuts = [](const Settings&) {},
            .changed = [] {},
            .openSettings = [] {},
            .play = [](app::Sound) {},
            .startSnip = [] {},
            .draw = [](const StartOrder::Snip&) {},
            .end = [] {},
            .makeClipboard = [](app::App::Doors::Copied copied) {
                return std::make_unique<clipboard::MemoryBoard>(std::move(copied));
            },
            .recorder = {.canEdit = [](std::uint64_t) { return true; },
                         .openEditor = [](std::uint64_t, const SavedFile&) {},
                         .openFile = [](std::uint64_t, const StartOrder::Gif&) {},
                         .takeEdited = [](std::uint64_t, HWND, const link::Message::Edited&) { return nullptr; },
                         .setHides = [](std::uint64_t, bool) {},
                         .release = [](std::uint64_t) {},
                         .keep = [](std::uint64_t) { return true; },
                         .bytesOf = [](std::uint64_t) { return std::uint64_t{0}; },
                         .freeBytes = [] { return ~std::uint64_t{0}; },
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
        setup.places.write = [this](const std::wstring& path, std::span<const std::byte> bytes) {
            while (isSlow && path.starts_with(work.wstring())) {
                Sleep(5);
            }
            return files::writeNew(path, bytes);
        };
    }
    ~Stage() { isSlow = false; }  // or the app would wait for it
    Stage(const Stage&) = delete;
    Stage& operator=(const Stage&) = delete;

    // The app goes on meanwhile, if it is there.
    bool until(const std::function<bool()>& holds, DWORD longestMs = Patience) {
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
        return test::asNarrator(window, [this](const auto& holds) { until(holds, 200000); }, act);
    }
    // As a person does it. In the same tick of Windows' clock nobody could tell which came first, Edit or this.
    void closeAfterEdit(HWND window) {
        until([] { return false; }, 40);
        PostMessageW(window, WM_CLOSE, 0, 0);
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
        const auto bytes = contentsOf(files.front());
        return bytes.empty() ? 0 : readGif(bytes).frames.size();
    }
    // For when a GIF isn't what it should be, so that one failure in hundreds of runs is enough to know why.
    void sayWhatIsThere(const Handle& editor, HWND window) {
        for (const fs::path& place : {work, folder / L"own", recordings}) {
            for (const auto& each : fs::directory_iterator(place)) {
                const auto bytes = each.is_regular_file() ? contentsOf(each.path()) : std::vector<std::byte>{};
                const bool isGif = each.path().extension() == L".gif" && !bytes.empty();
                std::size_t frames = 0;
                try {
                    frames = isGif ? readGif(bytes).frames.size() : 0;
                } catch (const std::exception&) {
                    frames = 0;
                }
                std::fprintf(stderr, "  %ls: %zu bytes, %zu frames, stamp %llu\n", each.path().wstring().c_str(), bytes.size(), frames,
                             static_cast<unsigned long long>(files::stampOf(each.path().wstring())));
            }
        }
        const auto card = app ? app->card() : std::nullopt;
        for (const std::wstring& line : card ? card->lines : std::vector<std::wstring>{L"no card"}) {
            std::fprintf(stderr, "  the card says: %ls\n", line.c_str());
        }
        const bool runs = WaitForSingleObject(editor.get(), 0) == WAIT_TIMEOUT;
        std::fprintf(stderr, "  the editor %s, and its window is %s\n", runs ? "runs" : "has ended",
                     !IsWindow(window) ? "gone" : IsWindowVisible(window) ? "there" : "hidden");
        if (runs && IsWindow(window)) {
            asNarrator(window, [](const Reader& reader) {
                std::fprintf(stderr, "  it says: %ls\n", reader.allWords().c_str());
                return true;
            });
        }
    }
    [[nodiscard]] std::ptrdiff_t leftInRecordings() const { return std::distance(fs::directory_iterator(recordings), {}); }

    std::wstring name;
    OwnFolder folder;
    OwnKey key;
    Setup setup;
    fs::path recordings = folder / L"own" / L"Recordings";
    fs::path work = folder / L"Client work";
    std::atomic<bool> isSlow = false;  // that folder, as on a network drive that doesn't answer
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
        return recorder::editor::openEditor(recording, nullptr, thisProgram(), {name, EditorWord, std::to_wstring(recording.number)}, name);
    }

    Recording recording{.number = newRecordingNumber()};
};

// The app and the recorder, put together as the program does it. Only the screen is made up.
struct WholeJourney : Stage {
    explicit WholeJourney(const wchar_t* what) : Stage(what) {
        App::Doors doors = closedDoors();
        doors.recorder = app::recorderDoors([this] { return all ? &*all : nullptr; },
                                            [this](std::uint64_t recording, Handle process) {
                                                number = recording;
                                                editor = std::move(process);
                                            }, setup.startSelf, name);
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
    // Edit on the card, until the window is there.
    std::pair<Handle, HWND> edit() {
        // On a busy PC the time of the card can be up by now. Right after a recording it is still to come.
        if (const auto recent = app->recentLines(); !app->card() && !recent.empty()) {
            app->bringBack(recent.front().snip);
        }
        CHECK(offers(Card::Button::Draw));
        app->pressed(Card::Button::Draw);
        CHECK(until([&] { return editor != nullptr; }));
        const HWND window = windowOf(editor);
        return {std::move(editor), window};
    }
    void record() {
        CHECK(all->start({.area = MadeUpScreen::Area}, screen.source()));
        screen.show({0xFF0000, 0x00FF00, 0x0000FF, 0xFFFFFF});
        CHECK(all->stop(now()));
        CHECK(says(L"Saved to Client work") && framesSaved() == 4);
    }
    // While Windows replaces one, the old one is still there for a moment under another name.
    [[nodiscard]] std::ptrdiff_t gifs() const {
        return std::count_if(fs::directory_iterator(work), {}, [](const auto& each) { return each.path().extension() == L".gif"; });
    }

    MadeUpScreen screen;
    std::optional<Recordings> all;
    Handle editor;
    std::uint64_t number = 0;  // of the recording that Edit was pressed for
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
    journey.closeAfterEdit(window);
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
    const auto [first, window] = journey.edit();
    CHECK(journey.asNarrator(window, [](const Reader& reader) { return deleteOneFrame(reader) && reader.press(L"Save"); }));
    CHECK(journey.until([&] { return journey.framesSaved() == 3; }) && journey.gifs() == 1);  // the same file
    PostMessageW(window, WM_CLOSE, 0, 0);
    CHECK(journey.hasEnded(first));

    // Once more from the card, this time closed with Save.
    const auto [second, again] = journey.edit();
    CHECK(journey.asNarrator(again, [](const Reader& reader) { return deleteOneFrame(reader) && deleteOneFrame(reader); }));
    PostMessageW(again, WM_CLOSE, 0, 0);
    CHECK(journey.asNarrator(again, [](const Reader& reader) {
        return reader.has(L"Do you want to save changes to this GIF?", UIA_TextControlTypeId) && reader.press(L"Save");
    }));
    // One frame less from the first time and two from now.
    CHECK(journey.hasEnded(second) && journey.until([&] { return journey.framesSaved() == 1; }) && journey.gifs() == 1);

    // All that was cut can still be had back, with one step.
    const auto [third, last] = journey.edit();
    CHECK(journey.asNarrator(last, [](const Reader& reader) {
        return !reader.isOn(L"Redo") && reader.press(L"Undo") && reader.press(L"Save");
    }));
    CHECK(journey.until([&] { return journey.framesSaved() == 4; }));
    PostMessageW(last, WM_CLOSE, 0, 0);
    CHECK(journey.hasEnded(third));

    // Its card goes, and it can still come back from the recent snips, with everything that was cut.
    journey.app->cardClosed();
    CHECK(!journey.app->card() && journey.leftInRecordings() > 0);
    journey.app->bringBack(journey.app->recentLines().at(0).snip);
    const auto [fourth, back] = journey.edit();
    CHECK(journey.asNarrator(back, [](const Reader& reader) { return reader.has(L"Frame 1 of 4", UIA_TextControlTypeId); }));
    PostMessageW(back, WM_CLOSE, 0, 0);
    CHECK(journey.hasEnded(fourth));
}

// The app was started again since, so there is nothing but the file.
struct OldGif : WholeJourney {
    // Five frames, 10 hundredths long. As much of the file as `part` says. No space in the name, since it
    // goes on a command line.
    explicit OldGif(const wchar_t* what, double part = 1, bool saves = true, bool slow = false) : WholeJourney(what) {
        isSlow = slow;
        if (!saves) {
            app->chooseFolder(std::nullopt);
            app->cardClosed();  // which says so
        }
        const fs::path file = unfinishedGifIn(recordings);
        {
            GifFile gif(file);
            gif::EncodingThreads threads(2);
            gif::GifEncoder encoder(64, 48, gif, threads);
            Random random(3);
            for (int i = 0; i < 5; ++i) {
                encoder.add(paint(64, 48, [&](auto, auto) { return random.below(200) * 0x10203; }), Hundredths{10 * i});
            }
            encoder.finish(Hundredths{50});
        }
        fs::resize_file(file, static_cast<std::uintmax_t>(static_cast<double>(fs::file_size(file)) * part));
        first = contentsOf(file);
        app->gifFound(newRecordingNumber(), file.wstring(), std::make_shared<const Image>(plain(64, 48, 1)), {});
    }
    std::vector<std::byte> first;
};

void editsAGifWithoutItsRecording() {
    OldGif journey(L"fromfile");
    CHECK(journey.says(L"Saved to Client work") && journey.framesSaved() == 5);
    const auto [first, window] = journey.edit();
    CHECK(journey.asNarrator(window, [](const Reader& reader) {
        // Nothing was changed, and the pointer is a part of the pictures.
        return reader.has(L"Frame 1 of 5", UIA_TextControlTypeId) && !reader.isOn(L"Undo") && !reader.isOn(L"Show pointer") &&
               !reader.isOn(L"Save") && deleteOneFrame(reader) && reader.press(L"Save");
    }));
    CHECK(journey.until([&] { return journey.framesSaved() == 4; }) && journey.gifs() == 1);  // the same file
    PostMessageW(window, WM_CLOSE, 0, 0);
    CHECK(journey.hasEnded(first));
    // Once more, from what is there now.
    const auto [second, again] = journey.edit();
    CHECK(journey.asNarrator(again, [](const Reader& reader) { return reader.has(L"Frame 1 of 4", UIA_TextControlTypeId) && !reader.isOn(L"Undo"); }));
    PostMessageW(again, WM_CLOSE, 0, 0);
    CHECK(journey.hasEnded(second));
}

// Edit is there before the GIF is in its folder, and nobody has to wait for that.
enum class Arrives { BeforeEdit, BeforeSave, AfterSave };

void savesOneFileWhileTheFolderIsSlow() {
    const auto editAndSave = [](WholeJourney& journey, Arrives arrives, int frames) {
        const auto [editor, window] = journey.edit();
        CHECK(journey.gifs() == 0);
        if (arrives == Arrives::BeforeSave) {
            journey.isSlow = false;
            CHECK(journey.says(L"Saved to Client work"));
        }
        CHECK(journey.asNarrator(window, [](const Reader& reader) { return deleteOneFrame(reader) && reader.press(L"Save"); }));
        journey.isSlow = false;
        CHECK(journey.until([&] { return journey.framesSaved() == static_cast<std::size_t>(frames - 1); }));
        PostMessageW(window, WM_CLOSE, 0, 0);
        CHECK(journey.hasEnded(editor) && journey.gifs() == 1);
    };
    for (const Arrives arrives : {Arrives::BeforeSave, Arrives::AfterSave}) {
        OldGif old(L"slowfile", 1, true, true);
        editAndSave(old, arrives, 5);
        WholeJourney journey(L"slow");
        journey.isSlow = true;
        CHECK(journey.all->start({.area = MadeUpScreen::Area}, journey.screen.source()));
        journey.screen.show({0xFF0000, 0x00FF00, 0x0000FF, 0xFFFFFF});
        CHECK(journey.all->stop(now()));
        editAndSave(journey, arrives, 4);
    }
}

void neverSavesAPartOverTheWhole(Arrives arrives) {
    OldGif journey(L"brokenoff", 0.7, true, arrives != Arrives::BeforeEdit);
    if (arrives == Arrives::BeforeEdit) {
        CHECK(journey.says(L"Saved to Client work"));
    }
    const auto [editor, window] = journey.edit();
    if (arrives == Arrives::BeforeSave) {
        journey.isSlow = false;
        CHECK(journey.says(L"Saved to Client work"));
    }
    CHECK(journey.asNarrator(window, [](const Reader& reader) { return deleteOneFrame(reader) && reader.press(L"Save"); }));
    journey.isSlow = false;
    CHECK(journey.until([&] { return journey.gifs() == 2; }));
    std::vector<fs::path> files(fs::directory_iterator(journey.work), {});
    const auto whole = std::ranges::find(files, journey.first, contentsOf);
    CHECK(whole != files.end());
    const fs::path file = whole == files.end() ? fs::path{} : *whole;
    // From now on the new one is the one that is edited.
    CHECK(journey.asNarrator(window, [](const Reader& reader) { return deleteOneFrame(reader) && reader.press(L"Save"); }));
    PostMessageW(window, WM_CLOSE, 0, 0);
    CHECK(journey.hasEnded(editor) && journey.gifs() == 2 && contentsOf(file) == journey.first);
}

// Saved as it was, it is the whole of it. What is made of it after that is still made of a part.
void neverSavesAPartOverItsOwnCopy() {
    OldGif journey(L"brokenoffcopy", 0.7, false);
    const auto [editor, window] = journey.edit();
    CHECK(journey.asNarrator(window, [](const Reader& reader) { return reader.press(L"Save"); }));
    CHECK(journey.until([&] { return journey.gifs() == 1; }));
    const fs::path file = fs::directory_iterator(journey.work)->path();
    CHECK(journey.until([&] { return contentsOf(file) == journey.first; }));
    CHECK(journey.asNarrator(window, [](const Reader& reader) { return deleteOneFrame(reader) && reader.press(L"Save"); }));
    PostMessageW(window, WM_CLOSE, 0, 0);
    CHECK(journey.hasEnded(editor) && journey.until([&] { return journey.gifs() == 2; }));
    CHECK(contentsOf(file) == journey.first);
}

// It was never saved, and nothing was changed. So the file is just what it was.
void savesTheSameGifAsItIs() {
    OldGif journey(L"unchanged", 1, false);
    const auto [editor, window] = journey.edit();
    CHECK(journey.asNarrator(window, [](const Reader& reader) { return reader.isOn(L"Save") && reader.press(L"Save"); }));
    CHECK(journey.until([&] { return journey.framesSaved() == 5; }));
    CHECK(contentsOf(fs::directory_iterator(journey.work)->path()) == journey.first);
    PostMessageW(window, WM_CLOSE, 0, 0);
    CHECK(journey.hasEnded(editor));
}

// The one before is gone, but Windows still has things of it to clear away.
void opensRightAfterTheOneBefore() {
    Journey journey(L"in a row");
    Handle before = journey.open();
    (void)journey.windowOf(before);
    for (int i = 0; i < 5; ++i) {
        TerminateProcess(before.get(), 1);
        Handle next = journey.open();
        CHECK(next != nullptr && journey.windowOf(next) != nullptr);
        before = std::move(next);
    }
    TerminateProcess(before.get(), 1);
    CHECK(journey.until([&] { return WaitForSingleObject(before.get(), 0) == WAIT_OBJECT_0; }));
}

// The blur needs a pointer, so the test sends what the editor would. All the rest is real.
void letsGoOfWhatWasHidden() {
    WholeJourney journey(L"hidden");
    journey.record();
    const Link other(Role::Editor, [](const link::Message&, HWND) { return true; }, journey.name + L"other");
    const auto save = [&](std::size_t frames, bool hides) {
        const fs::path file = unfinishedGifIn(journey.recordings);
        {
            GifFile gif(file);
            gif::EncodingThreads threads(2);
            gif::GifEncoder encoder(64, 48, gif, threads);
            for (std::size_t i = 0; i < frames; ++i) {
                encoder.add(plain(64, 48, static_cast<std::uint32_t>(i) * 0x303030), Hundredths{10} * static_cast<int>(i));
            }
            encoder.finish(Hundredths{10} * static_cast<int>(frames));
        }
        CHECK(other.send(Link::find(Role::App, journey.name),
                         {.what = link::Message::What::SaveGif, .recording = journey.number, .hides = hides, .file = file.wstring()}));
        CHECK(journey.until([&] { return journey.framesSaved() == frames; }));
    };
    const auto [first, window] = journey.edit();
    save(3, true);
    save(2, false);  // without it after all
    PostMessageW(window, WM_CLOSE, 0, 0);
    CHECK(journey.hasEnded(first));
    CHECK(!journey.until([&] { return journey.leftInRecordings() == 0; }, 500));

    // Its editor keeps what it needs for Undo, and with it everything goes.
    const auto [second, again] = journey.edit();
    CHECK(journey.asNarrator(again, [](const Reader& reader) { return reader.has(L"Frame 1 of 4", UIA_TextControlTypeId); }));
    save(3, true);
    CHECK(!journey.until([&] { return journey.leftInRecordings() == 0; }, 500));
    CHECK(!journey.all->canEdit(journey.number));  // also for the moment in which its editor closes
    journey.app->pressed(Card::Button::Draw);  // which only shows the window that is there
    CHECK(!journey.editor);
    journey.closeAfterEdit(again);
    CHECK(journey.hasEnded(second) && journey.until([&] { return journey.leftInRecordings() == 0; }));

    // Edit opens the GIF as it was saved, and there is no way back. Also right after its editor was closed.
    const auto [third, last] = journey.edit();
    CHECK(journey.asNarrator(last, [](const Reader& reader) {
        return reader.has(L"Frame 1 of 3", UIA_TextControlTypeId) && !reader.isOn(L"Undo");
    }));
    PostMessageW(last, WM_CLOSE, 0, 0);
    CHECK(journey.until([&] { return !IsWindow(last); }));
    const auto [fourth, atOnce] = journey.edit();
    CHECK(journey.asNarrator(atOnce, [](const Reader& reader) { return reader.has(L"Frame 1 of 3", UIA_TextControlTypeId); }));
    PostMessageW(atOnce, WM_CLOSE, 0, 0);
    CHECK(journey.hasEnded(third) && journey.hasEnded(fourth) && journey.until([&] { return journey.leftInRecordings() == 0; }));
}

// Right after the GIF is saved, so it had no time for anything else.
void goesOnAfterTheEditorIsKilled() {
    WholeJourney journey(L"killed");
    journey.record();
    const auto [first, window] = journey.edit();
    CHECK(journey.asNarrator(window, [](const Reader& reader) { return deleteOneFrame(reader) && reader.press(L"Save"); }));
    CHECK(journey.until([&] { return journey.framesSaved() == 3; }));
    TerminateProcess(first.get(), 1);
    const auto [second, again] = journey.edit();
    CHECK(journey.asNarrator(again, [](const Reader& reader) {
        return reader.isOn(L"Undo") && deleteOneFrame(reader) && reader.press(L"Save");
    }));
    const bool isSaved = journey.until([&] { return journey.framesSaved() == 2; }, 20000) && journey.gifs() == 1;
    if (!isSaved) {
        journey.sayWhatIsThere(second, again);
    }
    CHECK(isSaved);
    PostMessageW(again, WM_CLOSE, 0, 0);
    CHECK(journey.hasEnded(second));
}

// Two editors start, one of them ends by itself, and the app hears from the other.
void goesOnAfterEditWasPressedTwice() {
    WholeJourney journey(L"pressed twice");
    journey.record();
    CHECK(journey.offers(Card::Button::Draw));
    std::array<Handle, 2> editors;
    for (Handle& each : editors) {
        journey.app->pressed(Card::Button::Draw);
        each = std::move(journey.editor);
        CHECK(each != nullptr);
    }
    const auto isOver = [](const Handle& process) { return WaitForSingleObject(process.get(), 0) == WAIT_OBJECT_0; };
    CHECK(journey.until([&] { return isOver(editors[0]) != isOver(editors[1]); }));
    const Handle& stays = isOver(editors[0]) ? editors[1] : editors[0];
    const HWND window = journey.windowOf(stays);
    CHECK(journey.asNarrator(window, [](const Reader& reader) { return deleteOneFrame(reader) && reader.press(L"Save"); }));
    CHECK(journey.until([&] { return journey.framesSaved() == 3; }));
    PostMessageW(window, WM_CLOSE, 0, 0);
    CHECK(journey.hasEnded(stays));
    const auto [next, again] = journey.edit();
    CHECK(journey.asNarrator(again, [](const Reader& reader) { return reader.isOn(L"Undo"); }));
    PostMessageW(again, WM_CLOSE, 0, 0);
    CHECK(journey.hasEnded(next));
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
    // Nothing is left of this one. The pictures of the first stay, since that can come back.
    journey.until([&] { return journey.leftInRecordings() == 1; }, 3000);
    CHECK(journey.leftInRecordings() == 1 && journey.gifs() == 1);
}

// Edit right after closing, sooner or later than the editor gets to it. Either the same window stays, or
// another one opens, and it always has what was saved last.
void opensAgainRightAfterItIsClosed() {
    WholeJourney journey(L"closed and opened");
    journey.record();
    auto [editor, window] = journey.edit();
    CHECK(journey.asNarrator(window, [](const Reader& reader) { return deleteOneFrame(reader) && reader.press(L"Save"); }));
    CHECK(journey.until([&] { return journey.framesSaved() == 3; }));
    int stayed = 0;
    int missing = 0;
    constexpr int Rounds = 16;
    for (int i = 0; i < Rounds; ++i) {
        PostMessageW(window, WM_CLOSE, 0, 0);
        const ULONGLONG closed = GetTickCount64();
        journey.until([&] { return GetTickCount64() - closed >= static_cast<ULONGLONG>(i % 8 * 4); });
        journey.app->pressed(Card::Button::Draw);
        if (journey.editor) {
            CHECK(journey.hasEnded(editor));
            editor = std::move(journey.editor);
            window = journey.windowOf(editor);
        } else {
            ++stayed;
        }
        journey.until([] { return false; }, 150);  // or it could still be the one that is just closing
        if (!IsWindowVisible(window)) {
            ++missing;
            journey.app->pressed(Card::Button::Draw);
            CHECK(journey.until([&] { return journey.editor != nullptr; }));
            editor = std::move(journey.editor);
            window = journey.windowOf(editor);
        }
    }
    std::printf("Edit right after closing: %d of %d times the window stayed, and %d times there was none\n", stayed, Rounds, missing);
    CHECK(missing == 0);
    CHECK(journey.asNarrator(window, [](const Reader& reader) {
        return reader.has(L"Frame 1 of 3", UIA_TextControlTypeId) && reader.isOn(L"Undo") && !reader.isOn(L"Save");
    }));
    PostMessageW(window, WM_CLOSE, 0, 0);
    CHECK(journey.hasEnded(editor));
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

// `--only <test> [times]` runs one of them, as often as that.
const std::vector<std::pair<std::wstring_view, void (*)()>> Tests{
    {L"savesOverTheOldGif", savesOverTheOldGif},
    {L"savesAfterTheWindowIsClosed", savesAfterTheWindowIsClosed},
    {L"saysThatTheFileIsInUse", saysThatTheFileIsInUse},
    {L"opensOnce", opensOnce},
    {L"startsTheAppAgain", startsTheAppAgain},
    {L"doesNotHoldUpWindows", doesNotHoldUpWindows},
    {L"hasWindowsWaitForChanges", hasWindowsWaitForChanges},
    {L"recordsEditsAndSaves", recordsEditsAndSaves},
    {L"editsAGifWithoutItsRecording", editsAGifWithoutItsRecording},
    {L"savesOneFileWhileTheFolderIsSlow", savesOneFileWhileTheFolderIsSlow},
    {L"neverSavesAPartOverTheWhole", [] { neverSavesAPartOverTheWhole(Arrives::BeforeEdit); }},
    {L"neverSavesAPartThatComesLate", [] { neverSavesAPartOverTheWhole(Arrives::BeforeSave); }},
    {L"neverSavesAPartThatComesLater", [] { neverSavesAPartOverTheWhole(Arrives::AfterSave); }},
    {L"neverSavesAPartOverItsOwnCopy", neverSavesAPartOverItsOwnCopy},
    {L"savesTheSameGifAsItIs", savesTheSameGifAsItIs},
    {L"opensRightAfterTheOneBefore", opensRightAfterTheOneBefore},
    {L"letsGoOfWhatWasHidden", letsGoOfWhatWasHidden},
    {L"goesOnAfterTheEditorIsKilled", goesOnAfterTheEditorIsKilled},
    {L"goesOnAfterEditWasPressedTwice", goesOnAfterEditWasPressedTwice},
    {L"opensAgainRightAfterItIsClosed", opensAgainRightAfterItIsClosed},
    {L"cancelsAndTakesItBack", cancelsAndTakesItBack},
    {L"setupAsksAboutChanges", setupAsksAboutChanges},
};

}  // namespace

int wmain(int argc, wchar_t** argv) {
    const std::vector<std::wstring> words(argv + 1, argv + argc);
    const bool isOne = words.size() > 1 && words[0] == L"--only";
    if (!words.empty() && !isOne) {
        return app::run(readStartOrder({words.begin() + 1, words.end()}), setupFor(words[0]));
    }
    CHECK(endAllWithThis());
    for (const auto& [name, test] : Tests) {
        const int times = !isOne ? 1 : words[1] != name ? 0 : words.size() > 2 ? std::stoi(words[2]) : 1;
        for (int i = 0; i < times; ++i) {
            test();
        }
    }
    return checkResult();
}

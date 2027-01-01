// The whole way of a snip and of a GIF, with real files and real messages between windows. Nothing
// reaches the screen or the clipboard. Files, registry and messages are in places of their own.

#include "Check.h"
#include "OnWindows.h"
#include "Printed.h"
#include "app/App.h"
#include "app/ChoosePlace.h"
#include "clipboard/MemoryBoard.h"
#include "core/OwnFiles.h"
#include "files/GivenCopies.h"
#include "files/Png.h"
#include "recorder/RecordingFiles.h"
#include "recorder/gif/EncodingThreads.h"
#include "recorder/gif/GifEncoder.h"

#include <objbase.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace snip;
using namespace snip::app;
using Button = Card::Button;
using link::Link;
using link::Message;
using What = Message::What;
namespace fs = std::filesystem;

namespace {

class Place {
public:
    explicit Place(const wchar_t* name) : folder_(name), key_(name), name_(test::ownName(name)) {
        for (const wchar_t* const each : {L"Client work", L"Receipts", L"Screenshots"}) {
            fs::create_directories(folder_ / each);
        }
    }
    [[nodiscard]] Folder at(const wchar_t* name) const { return {.path = (folder_ / name).wstring(), .name = name}; }
    [[nodiscard]] App::Places places() const {
        return {.ownFolder = (folder_ / L"own").wstring(),
                .registry = key_.name(),
                .usualFolder = at(L"Screenshots"),
                .apart = name_,
                .isTest = true};
    }
    [[nodiscard]] std::size_t count(const wchar_t* name) const {
        const auto files = fs::directory_iterator(folder_ / name);
        return static_cast<std::size_t>(std::count_if(begin(files), end(files), [](const auto&) { return true; }));
    }
    // Where an editor puts one, under a name that nothing has.
    [[nodiscard]] fs::path newGif() const {
        const fs::path recordings = folder_ / L"own" / RecordingsFolder;
        fs::create_directories(recordings);
        return recordings / (L"{" + std::to_wstring(++gifs_) + L"}" + std::wstring(UnfinishedGif));
    }
    [[nodiscard]] std::wstring gif(const std::string& words) const {
        const fs::path path = newGif();
        std::ofstream(path, std::ios::binary) << words;
        return path.wstring();
    }
    [[nodiscard]] fs::path folder() const { return folder_.path(); }
    [[nodiscard]] const std::wstring& name() const { return name_; }

private:
    test::OwnFolder folder_;
    test::OwnKey key_;
    std::wstring name_;  // keeps its messages apart too
    mutable int gifs_ = 0;
};

std::string wordsIn(const std::wstring& path) {
    const auto bytes = files::readWhole(path).value_or(std::vector<std::byte>{});
    return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
}

// Windows says no as long as anyone has a file in it open, as a virus scanner does with new ones.
void moveFolder(const fs::path& from, const fs::path& to) {
    std::error_code error;
    CHECK(test::waitFor(
        [&] {
            fs::rename(from, to, error);
            return !error;
        },
        test::sleepBriefly));
}

struct Tested {
    explicit Tested(const Place& place)
        : app(place.places(), {.pickFolder =
                                  [this] {
                                      if (whilePicking) {
                                          whilePicking();
                                      }
                                      return std::exchange(picked, std::nullopt);
                                  },
                               .pickPlace =
                                   [this](FileKind, const std::wstring& before, const std::wstring& stem) {
                                       askedPlace = {before, stem};
                                       if (whilePicking) {
                                           whilePicking();
                                       }
                                       return std::exchange(this->place, std::nullopt);
                                   },
                               .give =
                                   [this](const StartOrder::Give& give) {
                                       given.push_back(give);
                                       return canGive;
                                   },
                               .openFolder = [this](const std::wstring& path) { opened.push_back(path); },
                               .recycle = [](const std::wstring& path) { return DeleteFileW(path.c_str()) != FALSE; },
                               .dragOut = [this](const std::wstring& path, const Image&) { opened.push_back(path); },
                               .showMenu = [this](POINT, const std::vector<MenuLine>& lines) { return choose(lines); },
                               .showInExplorer = [this](bool shown) { inExplorer.push_back(shown); },
                               .useShortcuts = [this](const Settings& settings) { used = settings; },
                               .changed = [] {},
                               .openSettings = [this] { opened.emplace_back(L"settings"); },
                               .play = [this] { ++sounds; },
                               .startSnip = [this] { opened.emplace_back(L"snip"); },
                               .draw =
                                   [this](const StartOrder::Snip& snip) {
                                       opened.push_back(L"draw");
                                       drawing = snip;
                                   },
                               .end = [this] { app.close(); },
                               .canRead = [this] { return canRead; },
                               .textIn = [this](const Image& picture) -> std::wstring {
                                   if (picture.width() != 80) {
                                       throw std::runtime_error("Windows can't");
                                   }
                                   return written;
                               },
                               .makeClipboard = [this](App::Doors::Copied copied) {
                                   auto made = std::make_unique<clipboard::MemoryBoard>(std::move(copied));
                                   board = made.get();
                                   return made;
                               },
                               .recorder = {.canEdit = [this](std::uint64_t recording) { return hasRecordings && !gone.contains(recording); },
                                            .openEditor =
                                                [this](std::uint64_t recording, const SavedFile&) {
                                                    opened.push_back(L"editor " + std::to_wstring(recording));
                                                    openedWith = edits.contains(recording) ? edits[recording] : 0;
                                                },
                                            .openFile =
                                                [this](std::uint64_t recording, const StartOrder::Gif& gif) {
                                                    opened.push_back(L"file " + std::to_wstring(recording));
                                                    fromFile = gif;
                                                },
                                            .takeEdited =
                                                [this](std::uint64_t recording, HWND, const link::Message::Edited& edited) {
                                                    return [this, recording, list = edited.list] { edits[recording] = list; };
                                                },
                                            .setHides = [this](std::uint64_t recording, bool hides) { hiding[recording] = hides; },
                                            .release = [this](std::uint64_t recording) { released.push_back(recording); },
                                            .keep = [this](std::uint64_t recording) { return std::erase(released, recording) > 0; },
                                            .bytesOf = [this](std::uint64_t recording) { return bytes.contains(recording) ? bytes[recording] : 1; },
                                            .freeBytes = [this] { return freeBytes; },
                                            .undoCancel = [this](std::uint64_t recording) { undone.push_back(recording); },
                                            .forgetCanceled = [this](std::uint64_t recording) { forgotten.push_back(recording); },
                                            .trayLines = [this] { return trayLines; },
                                            .trayChosen = [this](int line) { chosenLine = line; }}}) {}

    template <typename Holds>
    bool waitFor(Holds holds, DWORD longestMs = 10000) {
        return test::waitFor(holds, [&] { return app.step(10); }, longestMs);
    }
    [[nodiscard]] std::wstring shown() const {
        const auto card = app.card();
        std::wstring result;
        for (const std::wstring& line : card ? card->lines : std::vector<std::wstring>{L"nothing"}) {
            result += (result.empty() ? L"" : L" / ") + line;
        }
        const auto offers = card ? card->offers : std::vector<Card::Offer>{};
        for (const auto& offer : offers) {
            // The folder beside Save is always there, and so it isn't in the words.
            CHECK((offer.button == Button::SaveElsewhere) == (&offer != &offers.front() && (&offer - 1)->button == Button::SaveTo));
            // Nor are the three dots, which are always last.
            CHECK(offer.button != Button::More || &offer == &offers.back());
            if (offer.button == Button::SaveElsewhere || offer.button == Button::More) {
                continue;
            }
            result += L" [" + offer.words + L"]";
        }
        return result;
    }
    bool waitForCard(const std::wstring& words) {
        const bool came = waitFor([&] { return shown() == words; });
        if (!came) {
            std::fprintf(stderr, "the card says: %ls\n", shown().c_str());
        }
        return came;
    }
    SnipNumber snip() {
        Image image(80, 60);
        std::ranges::fill(image.pixels(), std::byte{0xFF});
        return app.snipTaken(std::make_shared<const Image>(std::move(image)), {0, 0, 80, 60});
    }

    // What is chosen there is done once the message to the pin is over.
    void openPinMenu(SnipNumber snip) {
        app.openPinMenu(snip, {});
        app.doWaiting();
    }

    std::optional<Folder> picked;
    std::optional<std::wstring> place;     // that is chosen in the next window for saving
    std::vector<std::wstring> askedPlace;  // what that began with: the file before and the name
    std::vector<StartOrder::Give> given;
    bool canGive = true;
    std::vector<std::wstring> opened;
    int sounds = 0;
    // Chooses `wanted` in the next menu, if it is there.
    std::optional<std::size_t> choose(const std::vector<MenuLine>& lines) {
        offered.clear();
        std::ranges::transform(lines, std::back_inserter(offered), &MenuLine::words);
        // A folder that waits to be picked is reached through the last line of the list on the card.
        const std::wstring last = L"Choose a folder...";
        const std::wstring& next = picked && !lines.empty() && lines.back().words == last ? last : wanted;
        const auto found = std::ranges::find_if(lines, [&](const MenuLine& line) { return line.words.substr(0, line.words.find(L'\t')) == next; });
        return found == lines.end() ? std::nullopt : std::optional(static_cast<std::size_t>(found - lines.begin()));
    }
    std::vector<std::wstring> offered;  // in the last menu
    std::function<void()> whilePicking;
    std::wstring wanted;
    bool canRead = true;
    std::wstring written = L"Invoice 2026\r\n12.50";  // on each snip
    StartOrder::Snip drawing;
    std::vector<bool> inExplorer;
    std::optional<Settings> used;  // those with the shortcuts in use
    clipboard::MemoryBoard* board = nullptr;
    std::set<std::uint64_t> gone;  // recordings that can't be edited
    bool hasRecordings = true;     // or none of them can
    std::map<std::uint64_t, std::uint64_t> edits;  // what was kept for the next editor of a recording
    std::uint64_t openedWith = 0;                  // what the last one got of that
    std::map<std::uint64_t, bool> hiding;  // what the recorder was told last
    StartOrder::Gif fromFile;  // the last one that was opened like this
    std::vector<std::uint64_t> released;
    std::map<std::uint64_t, std::uint64_t> bytes;  // of a recording. The others have one
    std::uint64_t freeBytes = std::uint64_t{100} << 30;
    std::vector<std::uint64_t> undone;
    std::vector<std::uint64_t> forgotten;
    std::vector<TrayItem> trayLines;
    std::optional<int> chosenLine;
    App app;
};

void aSeriesAndThePrivateSnip() {
    // Journey B: 20 snips into a folder, then stop, then one that must not land there.
    const Place place(L"series");
    {
        Tested tested(place);
        CHECK(tested.shown() == L"nothing");
        tested.app.chooseFolder(place.at(L"Client work"));
        for (int i = 0; i < 20; ++i) {
            tested.snip();
        }
        CHECK(tested.waitForCard(L"20 saved to Client work [Stop saving] [Move to another folder] [Pin] [Draw]"));
        CHECK(place.count(L"Client work") == 20);
        CHECK(tested.app.trayState().chosen == L"Client work");
    }
    {
        Tested later(place);  // the app was started again, and still knows
        CHECK(later.app.saving().chosen() == place.at(L"Client work"));
        later.app.pressed(Button::StopSaving);
        CHECK(later.shown() == L"Saving stopped [Undo] [Open folder]");
        later.app.pressed(Button::OpenFolder);
        CHECK(later.opened == std::vector<std::wstring>{place.at(L"Client work").path});
        later.snip();
        CHECK(later.shown() == L"Copied. Saving is off. [Save this too] [Pin] [Draw]");
        later.app.cardClosed();
        later.snip();
        CHECK(later.shown() == L"Copied [Save to Client work] [Pin] [Draw]");
        later.app.pressed(Button::Pin);
        later.app.pressed(Button::Draw);
        CHECK(later.waitFor([&] { return later.opened.back() == L"draw"; }) && later.app.pins().count() == 1);
    }
    CHECK(place.count(L"Client work") == 20);
    CHECK(!Tested(place).app.saving().chosen());
}

void theFolderIsGoneInTheMiddle() {
    // Journey F, with a restart while the snips wait.
    const Place place(L"gone");
    const std::wstring moved = place.at(L"moved").path;
    {
        Tested tested(place);
        tested.app.chooseFolder(place.at(L"Client work"));
        tested.snip();
        CHECK(tested.waitForCard(L"Saved to Client work [Stop saving] [Move to another folder] [Pin] [Draw]"));
        moveFolder(place.at(L"Client work").path, moved);
        for (int i = 0; i < 3; ++i) {
            tested.snip();
        }
        CHECK(tested.waitForCard(
            L"Couldn't save to Client work. / The folder was moved or deleted. / 3 not saved yet [Choose a folder]"));
        CHECK(tested.app.trayState().waiting == 3);
        tested.app.cardClosed();
        CHECK(tested.shown() == L"nothing");
        tested.app.trayChosen({.what = TrayItem::Do::ShowWaiting});
        CHECK(tested.shown().starts_with(L"Couldn't save to Client work."));
    }
    {
        Tested later(place);
        CHECK(later.waitFor([&] { return later.app.trayState().waiting == 3; }));
        CHECK(later.app.recentLines().size() >= 3);
        later.snip();  // a number that none of the waiting ones has
        CHECK(later.waitFor([&] { return later.app.trayState().waiting == 4; }));
        moveFolder(moved, place.at(L"Client work").path);
        later.app.setAway(true);
        later.app.setAway(false);  // the person comes back, and with them the drive
        CHECK(later.waitFor([&] { return later.app.trayState().waiting == 0; }));
        CHECK(place.count(L"Client work") == 5);
    }
}

// Handles what comes as a menu or a window of Windows' own does while it is open. The app's loop stands
// still meanwhile.
bool windowsOwnLoop() {
    MsgWaitForMultipleObjectsEx(0, nullptr, 10, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return true;
}

void waitingSnipsGoWhereTheyBelong() {
    // Somebody moves the folder in the middle of a series. While the window for choosing another one is
    // open, it comes back.
    const Place place(L"back");
    Tested tested(place);
    tested.app.chooseFolder(place.at(L"Client work"));
    moveFolder(place.at(L"Client work").path, place.at(L"moved").path);
    for (int i = 0; i < 3; ++i) {
        tested.snip();
    }
    CHECK(tested.waitFor([&] { return tested.app.saving().waiting() == 3; }));
    CHECK(tested.shown().starts_with(L"Couldn't save to Client work."));
    constexpr wchar_t Saved[] = L"3 saved to Client work [Stop saving] [Move to another folder] [Pin] [Draw]";
    tested.whilePicking = [&] {
        moveFolder(place.at(L"moved").path, place.at(L"Client work").path);
        CHECK(test::waitFor([&] { return tested.app.saving().waiting() == 0; }, windowsOwnLoop, 20000));
        CHECK(tested.shown() == Saved && place.count(L"Client work") == 3);
    };
    tested.picked = place.at(L"Receipts");
    tested.app.pressed(Button::ChooseFolder);
    // There is nothing left that could go into the other one.
    CHECK(tested.shown() == Saved && place.count(L"Receipts") == 0 && tested.app.saving().chosen() == place.at(L"Client work"));
}

void goesOnUnderAWindowOfWindows() {
    const Place place(L"meanwhile");
    Tested tested(place);
    (void)tested.app.gifStopped(7, std::make_shared<const Image>(40, 30), {10, 10, 50, 40});
    CHECK(tested.shown() != L"Finishing the GIF");
    tested.whilePicking = [&] {
        CHECK(test::waitFor([&] { return tested.shown().starts_with(L"Finishing the GIF"); }, windowsOwnLoop));
        // And what is changed in the settings counts at once, also the second time.
        const SettingsStore other(place.places().registry);
        Settings off;
        off.explorerMenu = false;
        other.save(off, {});
        CHECK(test::waitFor([&] { return tested.inExplorer == std::vector{true, false}; }, windowsOwnLoop));
        other.save({}, off);
        CHECK(test::waitFor([&] { return tested.inExplorer == std::vector{true, false, true}; }, windowsOwnLoop));
    };
    tested.app.pressed(Button::Move);
    CHECK(tested.inExplorer.size() == 3);
}

void waitingSnipsGoElsewhereWhenAsked() {
    const Place place(L"else");
    Tested tested(place);
    tested.app.chooseFolder(Folder{.path = place.at(L"not there").path, .name = L"not there"});
    tested.snip();
    CHECK(tested.waitForCard(L"Couldn't save to not there. / The folder was moved or deleted. [Choose a folder]"));
    tested.app.pressed(Button::ChooseFolder);  // and then thinks better of it
    CHECK(tested.shown().starts_with(L"Couldn't save"));
    tested.picked = place.at(L"Receipts");
    tested.app.pressed(Button::ChooseFolder);
    CHECK(tested.waitForCard(L"Saved to Receipts [Stop saving] [Move to another folder] [Pin] [Draw]"));
    CHECK(place.count(L"Receipts") == 1);

    tested.picked = place.at(L"Client work");
    tested.app.pressed(Button::Move);
    CHECK(tested.waitFor([&] { return place.count(L"Client work") == 1 && place.count(L"Receipts") == 0; }));
    CHECK(tested.app.saving().chosen() == place.at(L"Receipts"));  // moving one changes nothing else
}

void savesOneElsewhere() {
    const Place place(L"elsewhere");
    Tested tested(place);
    tested.snip();
    tested.app.pressed(Button::SaveElsewhere);  // and then thinks better of it
    CHECK(tested.shown() == L"Copied [Save to Screenshots] [Pin] [Draw]");
    tested.picked = place.at(L"Receipts");
    tested.whilePicking = [&] {
        tested.whilePicking = {};
        tested.snip();  // that one isn't meant
    };
    tested.app.pressed(Button::SaveElsewhere);
    CHECK(tested.waitForCard(L"Saved to Receipts [Move to another folder] [Pin] [Draw]") && place.count(L"Receipts") == 1);
    CHECK(!tested.app.saving().chosen() && tested.app.trayState().folders.size() == 1);  // it has a number now
    tested.snip();
    CHECK(tested.shown() == L"Copied [Save to Receipts] [Pin] [Draw]");
    // And stands in the list that opens from now on.
    tested.wanted = L"Receipts";
    tested.app.pressed(Button::SaveElsewhere);
    CHECK(tested.waitForCard(L"Saved to Receipts [Move to another folder] [Pin] [Draw]") && place.count(L"Receipts") == 2);
    tested.app.pressed(Button::Move);  // where it is already isn't in there, so Windows' own window opens
    CHECK(place.count(L"Receipts") == 2);
    tested.picked = place.at(L"Client work");
    tested.app.pressed(Button::Move);
    tested.wanted = {};
    tested.app.pressed(Button::Move);  // the app hasn't heard yet that the file is there
    CHECK((tested.offered == std::vector<std::wstring>{L"Receipts", L"Choose a folder..."}));
    CHECK(tested.waitFor([&] { return place.count(L"Client work") == 1 && place.count(L"Receipts") == 1; }));
    tested.wanted = L"Receipts";
    tested.app.pressed(Button::Move);  // back, out of the list
    CHECK(tested.waitFor([&] { return place.count(L"Client work") == 0 && place.count(L"Receipts") == 2; }));
    CHECK(!tested.app.card()->showsButtons);
    tested.app.snipTaken(std::make_shared<const Image>(80, 60), {0, 0, 80, 60}, false, true);
    CHECK(tested.app.card()->showsButtons);  // with a finger, so nothing can point at them
}

void offersTheOtherFolderAgainWhenMovingFails() {
    const Place place(L"stays");
    Tested tested(place);
    tested.picked = place.at(L"Receipts");
    tested.snip();
    tested.app.pressed(Button::SaveElsewhere);
    CHECK(tested.waitForCard(L"Saved to Receipts [Move to another folder] [Pin] [Draw]"));
    tested.picked = place.at(L"not there");
    tested.app.pressed(Button::Move);
    CHECK(tested.waitForCard(L"Couldn't save to not there. / The folder was moved or deleted. [Choose a folder]"));
    tested.app.pressed(Button::Move);
    CHECK((tested.offered == std::vector<std::wstring>{L"not there", L"Choose a folder..."}));
}

void soundsLikeWindowsOwn() {
    const Place place(L"sounds");
    Tested tested(place);
    tested.snip();
    CHECK(tested.sounds == 1);
    tested.sounds = 0;
    tested.app.chooseFolder(Folder{.path = place.at(L"not there").path, .name = L"not there"});
    tested.snip();
    tested.snip();
    CHECK(tested.waitFor([&] { return tested.app.saving().waiting() == 2; }) && tested.sounds == 3);  // one for both that failed
    tested.sounds = 0;
    SettingsStore window(place.places().registry);
    Settings quiet;
    quiet.sound = false;
    window.save(quiet, {});
    CHECK(tested.waitFor([&] { return !tested.app.settings().sound; }));
    tested.snip();
    CHECK(tested.sounds == 0);
}

void followsTheSettings() {
    const Place place(L"settings");
    Tested tested(place);
    SettingsStore window(place.places().registry);  // stands for the settings window
    Settings after;
    applyLook(after, Look::LikeWindows);
    window.save(after, {});
    CHECK(tested.waitFor([&] { return !tested.app.settings().previewPin; }));
    tested.snip();
    CHECK(tested.shown() == L"Copied");
    FolderSettings folders;
    folders.numbered[2] = place.at(L"Receipts").path;
    window.saveFolders(folders, {});
    CHECK(tested.waitFor([&] { return tested.app.trayState().folders.size() == 1; }));
    CHECK(!tested.app.chooseNumber(1));  // nothing is there
    CHECK(!tested.app.saving().chosen());
    CHECK(tested.app.chooseNumber(3));
    CHECK(tested.app.saving().chosen() == place.at(L"Receipts") && tested.app.trayState().chosenNumber == 3);
    CHECK(tested.app.chooseNumber(0));
    CHECK(!tested.app.saving().chosen());

    // One that is picked in a menu stays there when it is not in use any more.
    tested.picked = place.at(L"Client work");
    tested.app.trayChosen({.what = TrayItem::Do::ChooseFolder});
    CHECK(tested.app.saving().chosen() == place.at(L"Client work") && tested.app.trayState().chosenNumber == 1);
    tested.app.trayChosen({.what = TrayItem::Do::ClipboardOnly});
    CHECK(!tested.app.saving().chosen() && tested.app.trayState().folders.size() == 2 && !tested.app.trayState().other);
    CHECK(window.loadFolders().numbered[0] == place.at(L"Client work").path);
    // So does one from File Explorer, without a number and before anything is saved there.
    tested.app.chooseFolder(place.at(L"Screenshots"));
    tested.app.trayChosen({.what = TrayItem::Do::Folder, .isChosen = true});
    CHECK(tested.app.saving().chosen() == place.at(L"Screenshots") && !tested.app.trayState().other);
    tested.app.trayChosen({.what = TrayItem::Do::ClipboardOnly});
    CHECK(tested.app.trayState().other == L"Screenshots");
    tested.app.trayChosen({.what = TrayItem::Do::Folder, .number = 1});
    CHECK(tested.app.trayState().other == L"Screenshots");  // also while one with a number is in use
    tested.app.trayChosen({.what = TrayItem::Do::Folder});
    CHECK(tested.app.saving().chosen() == place.at(L"Screenshots"));
    tested.app.trayChosen({.what = TrayItem::Do::ClipboardOnly});

    HWND app = Link::find(link::Role::App, place.name());
    const Link second(link::Role::Settings, [](const Message&, HWND) { return true; }, place.name());
    CHECK(second.send(app, {.what = What::ComeForward}));  // the app is started a second time
    CHECK(tested.waitFor([&] { return !tested.opened.empty(); }) && tested.opened[0] == L"settings");
    tested.app.trayChosen({.what = TrayItem::Do::Exit});
    CHECK(!tested.app.step(0));
}

// Stands for the GIF editor.
struct Editor {
    explicit Editor(const std::wstring& apart)
        : link(link::Role::Editor,
               [this](const Message& message, HWND) {
                   heard.push_back(message);
                   return true;
               },
               apart),
          app(Link::find(link::Role::App, apart)) {}
    std::vector<Message> heard;
    Link link;
    HWND app;
};

void savesWhatTheEditorHandsOver() {
    const Place place(L"editor");
    Message::Saved saved;
    {
        Tested tested(place);
        Editor editor(place.name());
        tested.app.gifTaken(42, place.gif("first"), nullptr, {});
        CHECK(tested.waitFor([&] { return tested.shown() == L"Copied [Save to Screenshots] [Pin] [Edit]"; }));
        tested.app.pressed(Button::Draw);
        CHECK(tested.opened.back() == L"editor 42");

        // It was never saved, so it goes where Save on the card would put it.
        CHECK(editor.link.send(editor.app, {.what = What::SaveGif, .recording = 42, .file = place.gif("second"), .edited = {1, 1}}));
        CHECK(tested.edits.empty());  // not before the GIF is safe
        CHECK(tested.waitFor([&] { return editor.heard.size() == 1; }));
        CHECK(editor.heard[0].what == What::GifSaved && editor.heard[0].recording == 42);
        saved = editor.heard[0].saved;
        CHECK(fs::path(saved.place).parent_path() == place.at(L"Screenshots").path && wordsIn(saved.place) == "second");
        CHECK(tested.edits.at(42) == 1);  // Edit goes on from there
        CHECK(!tested.app.saving().chosen());

        // The person moves it on the card. The editor doesn't know, and need not.
        tested.picked = place.at(L"Receipts");
        tested.app.pressed(Button::Move);
        CHECK(tested.waitFor([&] { return place.count(L"Receipts") == 1; }));
        Sleep(20);  // so that the time of the file is another one
        CHECK(editor.link.send(editor.app, {.what = What::SaveGif, .recording = 42, .file = place.gif("third"), .saved = saved}));
        CHECK(tested.waitFor([&] { return editor.heard.size() == 2; }));
        saved = editor.heard[1].saved;
        CHECK(fs::path(saved.place).parent_path() == place.at(L"Receipts").path && wordsIn(saved.place) == "third");
        CHECK(place.count(L"Receipts") == 1 && place.count(L"Screenshots") == 0);

        CHECK(editor.link.send(editor.app, {.what = What::CopyGif, .recording = 42, .saved = saved}));
        CHECK(tested.waitFor([&] { return editor.heard.size() == 3; }) && editor.heard[2].what == What::GifCopied);
        CHECK(!editor.link.send(editor.app, {.what = What::SaveGif, .recording = 42}));  // without a file
        CHECK(!editor.link.send(editor.app, {.what = What::GifSaved, .recording = 42}));
    }
    // The app is started again and knows nothing of the recording, but the editor does.
    Tested later(place);
    Editor editor(place.name());
    CHECK(editor.link.send(editor.app, {.what = What::CopyGif, .recording = 42, .saved = saved}));
    CHECK(later.waitFor([&] { return editor.heard.size() == 1; }) && editor.heard[0].what == What::GifCopied);
    Sleep(20);
    CHECK(editor.link.send(editor.app, {.what = What::SaveGif, .recording = 42, .file = place.gif("fourth"), .saved = saved}));
    CHECK(later.waitFor([&] { return editor.heard.size() == 2; }));
    CHECK(editor.heard[1].saved.place == saved.place && wordsIn(saved.place) == "fourth");
}

// Whatever an editor hands over is moved away, so the app may only take what an editor has put there.
void takesOnlyWhatAnEditorMade() {
    const Place place(L"foreign");
    Tested tested(place);
    Editor editor(place.name());
    const fs::path own = place.folder() / L"own";
    const fs::path recordings = own / RecordingsFolder;
    fs::create_directories(recordings / L"below");
    const auto takes = [&](const std::wstring& file, bool isSnip) {
        const std::size_t before = editor.heard.size();
        bool saves = false;
        for (const What what : {What::CopyGif, What::SaveGif}) {
            if (!fs::exists(file)) {
                std::ofstream(file, std::ios::binary) << "precious";
            }
            const bool taken = editor.link.send(editor.app, {.what = what, .recording = isSnip ? 7U : 42U, .isSnip = isSnip, .file = file});
            CHECK(what == What::CopyGif || taken == saves);
            saves = taken;
            CHECK(!taken || tested.waitFor([&] { return editor.heard.size() > before + (what == What::SaveGif ? 1U : 0U); }));
            CHECK(fs::exists(file) == !taken);
        }
        return saves;
    };
    const auto refuses = [&](const fs::path& file) { return !takes(file.wstring(), false) && !takes(file.wstring(), true); };
    CHECK(refuses(place.folder() / L"Client work" / L"precious.gif"));
    CHECK(refuses(place.folder() / L"Client work" / L"{1}.unfinished.gif") && refuses(place.folder() / L"Client work" / L"Drawing 1.png"));
    CHECK(refuses(recordings / L".." / L".." / L"Client work" / L"{2}.unfinished.gif") && refuses(own / L".." / L"Client work" / L"Drawing 2.png"));
    CHECK(refuses(recordings / L"below" / L"{3}.unfinished.gif") && refuses(recordings / L"precious.gif") && refuses(own / L"precious.png"));
    CHECK(refuses(own / L"{4}.unfinished.gif") && refuses(recordings / L"Drawing 4.png"));
    CHECK(!editor.link.send(editor.app, {.what = What::SaveGif, .recording = 42}) && editor.heard.empty());

    // What it really gives, however it is written.
    std::wstring folder = (own / L"." / RecordingsFolder / L".." / RecordingsFolder).wstring();
    std::ranges::transform(folder, folder.begin(), [](wchar_t letter) { return static_cast<wchar_t>(std::towupper(letter)); });
    CHECK(takes(folder + L"\\{5}.unfinished.gif", false));
    CHECK(takes((recordings / L"{6}.unfinished.gif").wstring(), false) && takes((own / L"Recordings" / L".." / L"Drawing 6.png").wstring(), true));
}

void saysWhatWentWrongWithAnEditedGif() {
    const Place place(L"trouble");
    Tested tested(place);
    {
        Editor editor(place.name());
        CHECK(editor.link.send(editor.app, {.what = What::GifNotSaved, .recording = 7, .why = SaveFailure::DiskFull}));
        CHECK(tested.waitForCard(L"Couldn't save the changes. / The disk is full. [Edit]"));
        tested.app.pressed(Button::EditAgain);
        CHECK(editor.heard.size() == 1 && editor.heard[0].what == What::ShowEditor && editor.heard[0].recording == 7);
        CHECK(tested.shown() == L"nothing");
        tested.app.cardClosed();  // of any other card
        CHECK(editor.heard.size() == 1);

        CHECK(editor.link.send(editor.app, {.what = What::GifNotSaved, .recording = 7, .why = SaveFailure::DiskFull}));
        CHECK(tested.waitForCard(L"Couldn't save the changes. / The disk is full. [Edit]"));
        tested.app.cardClosed();
        CHECK(editor.heard.size() == 2 && editor.heard[1].what == What::EndEditor);
        CHECK(editor.link.send(editor.app, {.what = What::GifNotSaved, .recording = 7, .why = SaveFailure::DiskFull}));
        CHECK(tested.waitForCard(L"Couldn't save the changes. / The disk is full. [Edit]"));
    }  // the editor crashes
    constexpr wchar_t Lost[] = L"Couldn't save the changes. / The GIF is as it was before.";
    CHECK(tested.shown() == Lost);
    tested.app.pressed(Button::EditAgain);  // the card on the screen may still have had its button
    CHECK(tested.shown() == Lost);
    tested.app.cardClosed();
    CHECK(tested.shown() == L"nothing");

    tested.app.editorEnded(8, false);
    CHECK(tested.shown() == L"nothing");
    tested.app.later([&] { tested.app.editorEnded(8, true); });
    CHECK(tested.waitForCard(Lost));
}

void worksWhileAFolderIsChosen() {
    const Place place(L"choosing");
    std::error_code ignored;
    fs::remove_all(place.at(L"Screenshots").path, ignored);
    Tested tested(place);
    tested.snip();
    tested.app.saveLast();  // no folder was ever used, and Windows hasn't made this one yet
    CHECK(tested.waitForCard(L"Saved to Screenshots [Move to another folder] [Pin] [Draw]") && place.count(L"Screenshots") == 1);

    // While the window for the folder is open, another snip is taken and the button is pressed again.
    int asked = 0;
    tested.whilePicking = [&] {
        ++asked;
        tested.snip();
        tested.app.pressed(Button::Move);
    };
    tested.picked = place.at(L"Receipts");
    tested.app.pressed(Button::Move);
    // For a moment it is in both, so that it is never in neither.
    CHECK(asked == 1 && tested.waitFor([&] { return place.count(L"Receipts") == 1 && place.count(L"Screenshots") == 0; }));
    CHECK(tested.app.saving().lastUsed() == place.at(L"Receipts"));
    CHECK(tested.shown().starts_with(L"Copied "));  // still about the newer one
}

// A picture in one color, as the window for drawing hands it over.
std::wstring drawnFile(const Place& place, std::uint8_t shade) {
    Image image(30, 20);
    std::ranges::fill(image.pixels(), std::byte{shade});
    const auto file = files::writeInto(place.at(L"own").path, L"Drawing 1", L".png", files::toPng(image),
                                       files::Moment::now().fileTime, files::writeNew);
    CHECK(file.error == ERROR_SUCCESS);
    return file.path;
}

// Says why, if there is no picture to be had from it.
int shadeOf(const std::wstring& path) {
    const auto bytes = files::readWhole(path);
    const auto image = bytes ? files::fromPng(*bytes) : std::nullopt;
    if (!image) {
        std::fprintf(stderr, "%ls: %s\n", path.c_str(), bytes ? "is no picture" : "can't be read");
    }
    return image ? std::to_integer<int>(image->pixels()[0]) : -1;
}

std::uint8_t shadeOf(const std::shared_ptr<const Image>& image) {
    return image ? std::to_integer<std::uint8_t>(image->pixels()[0]) : std::uint8_t{0};
}

// Save and Save as in the window for drawing, where the person has chosen the file.
void savesADrawingWhereItIsTold() {
    const Place place(L"save as");
    Tested tested(place);
    Editor window(place.name());
    tested.snip();
    tested.app.pressed(Button::Draw);
    CHECK(tested.waitFor([&] { return !tested.opened.empty(); }));
    const auto save = [&](std::uint8_t shade, const std::wstring& target) {
        const std::size_t before = window.heard.size();
        CHECK(window.link.send(window.app, {.what = What::SaveGif, .recording = tested.drawing.taken, .isSnip = true, .target = target,
                                            .file = drawnFile(place, shade)}));
        CHECK(tested.waitFor([&] { return window.heard.size() > before; }) && window.heard.back().what == What::GifSaved);
        return window.heard.back().saved.place;
    };
    const std::wstring mine = place.at(L"Receipts").path + L"\\Mine.png";
    CHECK(save(0x80, mine) == mine && shadeOf(mine) == 0x80);
    CHECK(tested.waitForCard(L"Saved to Receipts [Move to another folder] [Pin] [Draw]"));
    CHECK(place.count(L"Screenshots") == 0 && !tested.app.saving().chosen());
    CHECK(tested.app.saving().lastUsed() == place.at(L"Receipts"));  // so it is easy to go on there
    CHECK(save(0x90, {}) == mine && shadeOf(mine) == 0x90);  // Save again, over the same file
    const std::wstring other = place.at(L"Client work").path + L"\\Other.png";
    CHECK(save(0xA0, other) == other && shadeOf(other) == 0xA0 && shadeOf(mine) == 0x90);
    CHECK(save(0xB0, {}) == other && place.count(L"Receipts") == 1);
    // As another kind of picture, which it stays when it is saved again
    const auto isJpg = [](const std::wstring& path, int shade) {
        const auto bytes = files::readWhole(path);
        const int onWhite = 255 - shade * (255 - shade) / 255;  // these can be seen through as much as they are dark
        return bytes && bytes->size() > 2 && (*bytes)[0] == std::byte{0xFF} && (*bytes)[1] == std::byte{0xD8} && std::abs(shadeOf(path) - onWhite) < 3;
    };
    const std::wstring jpg = place.at(L"Client work").path + L"\\Third.JPG";
    CHECK(save(0xE0, jpg) == jpg && isJpg(jpg, 0xE0));
    CHECK(save(0x80, {}) == jpg && isJpg(jpg, 0x80));
    // Nothing else than a whole path to a picture
    for (const std::wstring& wrong : {std::wstring(L"Other.png"), place.at(L"Receipts").path, place.at(L"Receipts").path + L"\\a.exe",
                                      place.at(L"Receipts").path + L"\\.png", place.at(L"Receipts").path + L"\\.jpg"}) {
        CHECK(!window.link.send(window.app, {.what = What::SaveGif, .recording = tested.drawing.taken, .isSnip = true, .target = wrong,
                                             .file = drawnFile(place, 0xC0)}));
    }
}

// Windows' window begins with the file that is there, so that Enter means the same one.
void offersTheNameItHas() {
    const Place place(L"names");
    const auto offered = [&](FileKind kind, const std::wstring& before, Offers offers = Offers::AllFormats) {
        return choosePlace(place.places(), nullptr, kind, before, L"plan", offers).value_or(L"");
    };
    CHECK(offered(FileKind::Snip, L"D:\\plan.jpeg") == L"D:\\plan.jpeg" && offered(FileKind::Snip, L"D:\\plan.gif") == L"D:\\plan.gif");
    CHECK(offered(FileKind::Snip, {}) == place.at(L"Screenshots").path + L"\\plan.png");
    CHECK(offered(FileKind::Snip, L"D:\\plan.jpg", Offers::OnlyUsual) == L"D:\\plan.png" && offered(FileKind::Gif, L"D:\\plan.png") == L"D:\\plan.gif");
}

// Save and Copy are pressed right after each other, before anything has become of the first one.
void eachVersionGetsWhereItBelongs() {
    const Place place(L"quick");
    Tested tested(place);
    Editor window(place.name());
    tested.app.chooseFolder(place.at(L"Client work"));
    const SnipNumber snip = tested.snip();
    tested.app.pressed(Button::Pin);
    tested.app.pressed(Button::Draw);
    CHECK(tested.waitFor([&] { return !tested.opened.empty(); }));
    const auto send = [&](What what, std::uint8_t shade, int number) {
        const std::wstring file = drawnFile(place, shade);
        const std::wstring own = place.at(L"own").path + L"\\Drawing quick " + std::to_wstring(number) + L".png";
        CHECK(MoveFileW(file.c_str(), own.c_str()));
        CHECK(window.link.send(window.app, {.what = what, .recording = tested.drawing.taken, .isSnip = true, .file = own,
                                            .saved = tested.drawing.saved}));
    };
    send(What::SaveGif, 0x80, 1);
    send(What::CopyGif, 0x90, 2);
    CHECK(tested.waitFor([&] { return window.heard.size() == 2; }));
    CHECK(window.heard[0].what == What::GifSaved && window.heard[1].what == What::GifCopied);
    CHECK(shadeOf(window.heard[0].saved.place) == 0x80);  // the file as it was saved
    CHECK(shadeOf(tested.board->picture()) == 0x90 && shadeOf(tested.app.pins().find(snip)->picture()) == 0x90);

    send(What::SaveGif, 0xA0, 3);
    send(What::SaveGif, 0xB0, 4);
    CHECK(tested.waitFor([&] { return window.heard.size() == 4; }));
    CHECK(shadeOf(window.heard[3].saved.place) == 0xB0 && shadeOf(tested.board->picture()) == 0xB0);
    CHECK(shadeOf(tested.app.pins().find(snip)->picture()) == 0xB0);
    CHECK(place.count(L"Client work") == 1);  // each over the one before, however quick
}

// Pin in the window for drawing. The pin has a menu of its own, and what that does is about what the pin shows,
// also when something was hidden there.
void pinsWhatWasDrawn() {
    const Place place(L"pin drawn");
    Tested tested(place);
    Editor window(place.name());
    const SnipNumber snip = tested.snip();
    tested.app.pressed(Button::Draw);
    CHECK(tested.waitFor([&] { return !tested.opened.empty(); }));
    const std::uint64_t taken = tested.drawing.taken;
    const auto send = [&](What what, const std::wstring& file) {
        const std::size_t before = window.heard.size();
        CHECK(window.link.send(window.app, {.what = what, .recording = taken, .isSnip = true, .file = file}));
        CHECK(tested.waitFor([&] { return window.heard.size() > before; }) && window.heard.back().recording == taken);
        return window.heard.back();
    };
    // Something newer is on the clipboard meanwhile, and it stays there.
    const SnipNumber newer = tested.snip();
    CHECK(tested.waitFor([&] { return tested.board->holds() == newer; }));
    CHECK(send(What::PinSnip, drawnFile(place, 0x80)).what == What::SnipPinned);
    const auto* const pin = tested.app.pins().find(snip);
    CHECK(pin && shadeOf(pin->picture()) == 0x80 && tested.app.pins().count() == 1 && tested.board->holds() == newer);
    CHECK(place.count(L"Screenshots") == 0);  // it isn't saved by that

    const auto choose = [&](const std::wstring& words) {
        tested.wanted = words;
        tested.app.openPinMenu(snip, {});
    };
    choose(L"Copy");
    CHECK(tested.waitFor([&] { return tested.board->holds() == snip; }));
    CHECK(std::ranges::equal(tested.board->picture()->pixels(), pin->picture()->pixels()));
    choose(L"Draw");
    CHECK(shadeOf(tested.drawing.file) == 0x80 && tested.drawing.taken == taken);

    // Once more, and a copy right after it. Each gets where it belongs, and the pin shows the newest.
    for (const auto& [what, shade, number] : {std::tuple(What::PinSnip, 0x90, 1), std::tuple(What::CopyGif, 0xA0, 2)}) {
        const std::wstring file = drawnFile(place, static_cast<std::uint8_t>(shade));
        const std::wstring own = place.at(L"own").path + L"\\Drawing pin " + std::to_wstring(number) + L".png";
        CHECK(MoveFileW(file.c_str(), own.c_str()));
        CHECK(window.link.send(window.app, {.what = what, .recording = taken, .isSnip = true, .file = own}));
    }
    CHECK(tested.waitFor([&] { return window.heard.size() == 3; }));
    CHECK(window.heard[1].what == What::SnipPinned && window.heard[2].what == What::GifCopied);
    CHECK(tested.app.pins().count() == 1 && shadeOf(pin->picture()) == 0xA0 && shadeOf(tested.board->picture()) == 0xA0);

    // Only a file that our own window has made, and one that is there.
    for (const std::wstring& wrong : {std::wstring{}, place.at(L"Screenshots").path + L"\\Drawing 1.png", place.at(L"own").path + L"\\Other.png"}) {
        CHECK(!window.link.send(window.app, {.what = What::PinSnip, .recording = taken, .isSnip = true, .file = wrong}));
    }
    CHECK(!window.link.send(window.app, {.what = What::PinSnip, .recording = taken, .file = drawnFile(place, 0xB0)}));
    CHECK(send(What::PinSnip, place.at(L"own").path + L"\\Drawing nothing.png").what == What::SnipNotPinned);
    CHECK(shadeOf(pin->picture()) == 0xA0);
}

// New in the window for drawing. The snip gets a window of its own, and only then the other one may go.
void takesANewSnipForAWindow() {
    const Place place(L"new snip");
    Tested tested(place);
    Editor window(place.name());
    tested.snip();
    tested.app.pressed(Button::Draw);
    CHECK(tested.waitFor([&] { return !tested.opened.empty(); }));
    const std::uint64_t first = tested.drawing.taken;
    tested.app.editorOpened(first, true);
    tested.opened.clear();
    const auto ask = [&] {
        window.heard.clear();
        CHECK(window.link.send(window.app, {.what = What::TakeSnip, .recording = first, .isSnip = true}));
        CHECK(tested.waitFor([&] { return std::ranges::find(tested.opened, L"snip") != tested.opened.end(); }));
        tested.opened.clear();
    };
    const auto hears = [&](What what) {
        return tested.waitFor([&] { return !window.heard.empty(); }) && window.heard.size() == 1 && window.heard[0].what == what &&
               window.heard[0].recording == first && window.heard[0].isSnip;
    };
    ask();
    tested.app.setSnipping(true);
    CHECK(window.heard.empty());
    tested.app.setSnipping(false);  // with Esc
    CHECK(hears(What::NoSnipTaken) && tested.opened.empty());

    // After a few seconds, which the person has chosen while the screen was dimmed.
    ask();
    tested.app.setSnipping(true);
    tested.app.snipComesLater();
    tested.app.setSnipping(false);
    CHECK(window.heard.empty());
    tested.app.setSnipping(true);
    tested.snip();
    tested.app.setSnipping(false);
    CHECK(tested.waitFor([&] { return !tested.opened.empty(); }) && tested.opened.back() == L"draw" && tested.drawing.taken != first);
    CHECK(window.heard.empty());
    tested.app.editorOpened(tested.drawing.taken, true);
    CHECK(hears(What::SnipTaken));

    // One that gets no window leaves the one from before where it is.
    ask();
    tested.snip();
    tested.app.setSnipping(false);
    CHECK(tested.waitFor([&] { return !tested.opened.empty(); }));
    tested.app.editorEnded(tested.drawing.taken, false, true);
    CHECK(hears(What::NoSnipTaken));
    tested.snip();  // by the shortcut, so nobody has to hear of it
    tested.app.setSnipping(false);
    CHECK(window.heard.size() == 1);

    // While the view is open already, that snip is the one.
    tested.opened.clear();
    window.heard.clear();
    tested.app.setSnipping(true);
    CHECK(window.link.send(window.app, {.what = What::TakeSnip, .recording = first, .isSnip = true}));
    tested.app.doWaiting();
    CHECK(tested.opened.empty());
    tested.app.setSnipping(false);
    CHECK(hears(What::NoSnipTaken));
    CHECK(!window.link.send(window.app, {.what = What::TakeSnip, .isSnip = true}) && !window.link.send(window.app, {.what = What::TakeSnip, .recording = first}));
}

// After a change in the window for drawing, but never over something newer.
void renewsWhatIsOnTheClipboard() {
    const Place place(L"renew");
    Tested tested(place);
    Editor window(place.name());
    const SnipNumber snip = tested.snip();
    tested.app.pressed(Button::Draw);
    CHECK(tested.waitFor([&] { return !tested.opened.empty() && tested.board->holds() == snip; }));
    const std::uint64_t taken = tested.drawing.taken;
    const auto renew = [&](std::uint8_t shade) {
        return window.link.send(window.app, {.what = What::RenewCopy, .recording = taken, .isSnip = true, .file = drawnFile(place, shade)});
    };
    const auto isThere = [&] { return window.link.send(window.app, {.what = What::RenewCopy, .recording = taken, .isSnip = true}); };
    CHECK(isThere());
    CHECK(renew(0x80) && tested.waitFor([&] { return window.heard.size() == 1; }));
    CHECK(window.heard[0].what == What::GifCopied && tested.board->holds() == snip && shadeOf(tested.board->picture()) == 0x80);
    const SnipNumber newer = tested.snip();
    CHECK(tested.waitFor([&] { return tested.board->holds() == newer; }));
    CHECK(!isThere() && !renew(0x90) && tested.board->holds() == newer && window.heard.size() == 1);
}

// The snip itself gets to its folder only after its window has handed over a change. The window waits
// to hear of the change, and closes once that is safe.
void hearsOnlyOfItsOwnSave() {
    const Place place(L"ownsave");
    Tested tested(place);
    Editor window(place.name());
    tested.snip();
    tested.app.pressed(Button::Draw);
    CHECK(tested.waitFor([&] { return !tested.opened.empty(); }));
    const auto send = [&](What what, std::uint8_t shade) {
        CHECK(window.link.send(window.app, {.what = what, .recording = tested.drawing.taken, .isSnip = true, .file = drawnFile(place, shade)}));
    };
    send(What::SaveGif, 0x80);
    tested.app.saveLast();  // the snip is on its way before anything is done with the change
    send(What::CopyGif, 0x90);
    CHECK(tested.waitFor([&] { return window.heard.size() == 2; }));
    CHECK(window.heard[0].what == What::GifSaved && shadeOf(window.heard[0].saved.place) == 0x80);
    CHECK(window.heard[1].what == What::GifCopied && place.count(L"Screenshots") == 1);
}

// The folder is gone, and then the snip is drawn on and only copied. It still belongs there.
void aCopyDoesntMakeItForgetTheFolder() {
    const Place place(L"copyonly");
    {
        Tested tested(place);
        Editor window(place.name());
        tested.app.chooseFolder(place.at(L"Client work"));
        moveFolder(place.at(L"Client work").path, place.at(L"moved").path);
        tested.snip();
        CHECK(tested.waitFor([&] { return tested.app.saving().waiting() == 1; }));
        tested.app.cardClosed();
        tested.app.pressed(Button::Draw);
        CHECK(tested.waitFor([&] { return !tested.opened.empty(); }));
        CHECK(window.link.send(window.app, {.what = What::CopyGif, .recording = tested.drawing.taken, .isSnip = true,
                                            .file = drawnFile(place, 0x90)}));
        CHECK(tested.waitFor([&] { return window.heard.size() == 1; }) && window.heard[0].what == What::GifCopied);
        CHECK(tested.app.saving().waiting() == 1);
    }
    moveFolder(place.at(L"moved").path, place.at(L"Client work").path);
    Tested later(place);
    // Not as soon as there is a file, because that can be the half that is still being written.
    CHECK(later.waitFor([&] { return later.shown().starts_with(L"Saved to Client work"); }));
    CHECK(place.count(L"Client work") == 1);
    for (const auto& file : fs::directory_iterator(place.at(L"Client work").path)) {
        CHECK(shadeOf(file.path().wstring()) == 0xFF);  // the snip as it was taken
    }
}

void savesWhatWasDrawnOnASnip() {
    const Place place(L"drawing");
    SavedFile saved;
    std::uint64_t taken = 0;
    {
        Tested tested(place);
        Editor window(place.name());
        tested.snip();
        tested.app.pressed(Button::Draw);  // at once, while the file is still being written
        CHECK(tested.waitFor([&] { return !tested.opened.empty(); }) && tested.opened.back() == L"draw");
        taken = tested.drawing.taken;
        CHECK(taken != 0 && fs::exists(tested.drawing.file) && tested.drawing.saved.place.empty());

        // Only copied so far, so Save puts it where Save on the card would, under its own name.
        const auto send = [&](What what, std::uint8_t shade) {
            CHECK(window.link.send(window.app, {.what = what, .recording = taken, .isSnip = true,
                                                .file = drawnFile(place, shade), .saved = saved}));
            const std::size_t before = window.heard.size();
            CHECK(tested.waitFor([&] { return window.heard.size() == before + 1; }));
            CHECK(window.heard.back().isSnip && window.heard.back().recording == taken);
            return window.heard.back();
        };
        const Message first = send(What::SaveGif, 0x80);
        CHECK(first.what == What::GifSaved && shadeOf(first.saved.place) == 0x80);
        CHECK(fs::path(first.saved.place).parent_path() == place.at(L"Screenshots").path);
        CHECK(fs::path(first.saved.place).filename().wstring().starts_with(L"Screenshot "));
        CHECK(tested.waitForCard(L"Saved to Screenshots [Move to another folder] [Pin] [Draw]"));
        saved = first.saved;

        // Again, over the same file. Copying leaves that one alone.
        Sleep(20);
        const Message second = send(What::SaveGif, 0x90);
        CHECK(second.saved.place == saved.place && shadeOf(saved.place) == 0x90 && place.count(L"Screenshots") == 1);
        saved = second.saved;
        CHECK(!tested.drawing.isChanged);
        CHECK(send(What::CopyGif, 0xA0).what == What::GifCopied && shadeOf(saved.place) == 0x90);
        CHECK(shadeOf(tested.board->picture()) == 0xA0 && shadeOf(tested.board->file()) == 0xA0);

        // Drawing once more starts from what it looks like now, and knows that it isn't saved.
        tested.app.pressed(Button::Draw);
        CHECK(shadeOf(tested.drawing.file) == 0xA0 && tested.drawing.saved == saved && tested.drawing.taken == taken);
        CHECK(tested.drawing.isChanged);

        // Another program keeps the clipboard. Nobody may think that it worked.
        tested.board->isTaken = true;
        const Message busy = send(What::CopyGif, 0xA8);
        CHECK(busy.what == What::GifNotSaved && busy.isCopy && !busy.isLost && shadeOf(tested.board->picture()) == 0xA0);
        tested.board->isTaken = false;
        // And this one can't be taken at all, since it isn't there.
        CHECK(window.link.send(window.app, {.what = What::SaveGif, .recording = taken, .isSnip = true,
                                            .file = place.at(L"own").path + L"\\Drawing nothing.png", .saved = saved}));
        const std::size_t before = window.heard.size();
        CHECK(tested.waitFor([&] { return window.heard.size() == before + 1; }));
        CHECK(window.heard.back().what == What::GifNotSaved && window.heard.back().isLost && !window.heard.back().isCopy);
        CHECK(tested.app.saving().waiting() == 0 && shadeOf(saved.place) == 0x90);
    }
    // The app was started again, and the window for drawing is still open.
    Tested later(place);
    Editor window(place.name());
    CHECK(window.link.send(window.app, {.what = What::SaveGif, .recording = taken, .isSnip = true,
                                        .file = drawnFile(place, 0xB0), .saved = saved}));
    CHECK(later.waitFor([&] { return window.heard.size() == 1; }) && window.heard[0].what == What::GifSaved);
    CHECK(window.heard[0].saved.place == saved.place && shadeOf(saved.place) == 0xB0);
    later.app.editorEnded(taken, true, true);
    CHECK(later.shown() == L"Couldn't save the changes. / The snip is as it was before.");
}

void anOlderVersionDoesntComeBack() {
    // Saving fails, the snip is drawn on again and saved, and the app is started again. The first
    // version must not turn up beside the second then.
    const Place place(L"versions");
    {
        Tested tested(place);
        Editor window(place.name());
        tested.app.chooseFolder(place.at(L"Client work"));
        moveFolder(place.at(L"Client work").path, place.at(L"moved").path);
        tested.snip();
        CHECK(tested.waitFor([&] { return tested.shown().starts_with(L"Couldn't save to Client work."); }));
        tested.app.cardClosed();
        tested.opened.clear();
        tested.app.pressed(Button::Draw);
        CHECK(tested.waitFor([&] { return !tested.opened.empty(); }));
        CHECK(window.link.send(window.app, {.what = What::SaveGif, .recording = tested.drawing.taken, .isSnip = true,
                                            .file = drawnFile(place, 0x90)}));
        CHECK(tested.waitFor([&] { return window.heard.size() == 1; }) && window.heard[0].what == What::GifNotSaved);
        // Nothing is tried while the folder is still gone. Once it is back, the window hears of it.
        tested.app.setAway(true);
        tested.app.setAway(false);
        CHECK(!tested.waitFor([&] { return window.heard.size() != 1; }, 300) && tested.app.saving().waiting() == 1);
        moveFolder(place.at(L"moved").path, place.at(L"Client work").path);
        tested.app.setAway(true);
        tested.app.setAway(false);
        CHECK(tested.waitFor([&] { return window.heard.size() == 2; }) && window.heard[1].what == What::GifSaved);
        fs::remove(window.heard[1].saved.place);

        // The same once more, and this time the app ends before the folder is back.
        moveFolder(place.at(L"Client work").path, place.at(L"moved").path);
        tested.snip();
        CHECK(tested.waitFor([&] { return tested.app.saving().waiting() == 1; }));
        tested.opened.clear();
        tested.app.pressed(Button::Draw);
        CHECK(tested.waitFor([&] { return !tested.opened.empty(); }));
        CHECK(window.link.send(window.app, {.what = What::SaveGif, .recording = tested.drawing.taken, .isSnip = true,
                                            .file = drawnFile(place, 0x90)}));
        CHECK(tested.waitFor([&] { return window.heard.size() == 3; }));
    }
    moveFolder(place.at(L"moved").path, place.at(L"Client work").path);
    Tested later(place);
    CHECK(later.waitFor([&] { return later.shown().starts_with(L"Saved to Client work"); }));
    CHECK(place.count(L"Client work") == 1);
    for (const auto& file : fs::directory_iterator(place.at(L"Client work").path)) {
        CHECK(shadeOf(file.path().wstring()) == 0x90);
    }
}

std::shared_ptr<const Image> stillOf(std::uint8_t shade) {
    Image image(40, 30);
    std::ranges::fill(image.pixels(), std::byte{shade});
    for (std::size_t alpha = 3; alpha < image.pixels().size(); alpha += Image::BytesPerPixel) {
        image.pixels()[alpha] = std::byte{0xFF};
    }
    return std::make_shared<const Image>(std::move(image));
}

void finishesAGif() {
    const Place place(L"gif");
    Tested tested(place);
    const Rect where{10, 10, 50, 40};
    tested.gone.insert(7);  // there is nothing to edit before it is whole
    const SnipNumber gif = tested.app.gifStopped(7, stillOf(1), where, L"Stopped when the PC was locked.");
    CHECK(tested.shown() == L"Stopped when the PC was locked. [Save to Screenshots] [Pin]");
    CHECK(tested.waitForCard(L"Finishing the GIF / Stopped when the PC was locked. [Save to Screenshots] [Pin]"));  // after a second
    CHECK(!tested.board->holds());
    tested.gone.clear();
    tested.app.gifFinished(7, place.gif("whole"));
    CHECK(tested.waitForCard(L"Copied / Stopped when the PC was locked. [Save to Screenshots] [Pin] [Edit]"));
    CHECK(tested.waitFor([&] { return tested.board->holds() == gif && wordsIn(tested.board->file()) == "whole"; }));
    tested.app.pressed(Button::Draw);
    CHECK(tested.opened.back() == L"editor 7" && tested.released.empty());
    tested.app.cardClosed();
    CHECK(tested.released.empty());  // it can still come back from the recent ones

    // It is still being finished when a snip comes. The snip keeps the clipboard and the card.
    (void)tested.app.gifStopped(8, stillOf(2), where);
    const SnipNumber snip = tested.snip();
    tested.app.gifFinished(8, place.gif("late"));
    CHECK(tested.waitForCard(L"Copied [Save to Screenshots] [Pin] [Draw]"));
    CHECK(tested.board->holds() == snip);
    tested.app.cardClosed();
    CHECK(tested.shown() == L"GIF ready [Copy] [Save to Screenshots] [Pin] [Edit]");
    CHECK(std::ranges::find(tested.released, 8u) == tested.released.end());
    tested.app.pressed(Button::Copy);
    CHECK(tested.waitFor([&] { return wordsIn(tested.board->file()) == "late"; }));
    CHECK(tested.shown() == L"Copied [Save to Screenshots] [Pin] [Edit]");
    tested.app.pressed(Button::Pin);
    tested.app.pressed(Button::SaveTo);
    CHECK(tested.waitForCard(L"Saved to Screenshots [Move to another folder] [Pin] [Edit]") && place.count(L"Screenshots") == 1);
    tested.app.cardClosed();
    CHECK(std::ranges::find(tested.released, 8u) == tested.released.end());  // it is pinned
    tested.wanted = L"Close";
    tested.openPinMenu(tested.app.pins().find(gif + 1) ? gif + 1 : gif + 2);
    CHECK(tested.waitFor([&] { return tested.app.pins().count() == 0; }) && tested.released.empty());

    // Words are copied while one is being finished, and then the person asks for the GIF all the same.
    const SnipNumber asked = tested.app.gifStopped(9, stillOf(2), where);
    tested.board->someoneCopies();
    tested.wanted = L"Copy";
    tested.app.openMenu({});
    tested.app.pressed(Button::Pin);
    tested.app.gifFinished(9, place.gif("asked"));
    CHECK(tested.waitFor([&] { return tested.board->holds() == asked && wordsIn(tested.board->file()) == "asked"; }));
    // Another comes to nothing. Its pin can still be closed.
    (void)tested.app.gifStopped(10, stillOf(2), where);
    tested.app.pressed(Button::Pin);
    CHECK(tested.app.pins().count() == 2);
    tested.app.gifFailed(10, noticeCard(Text::CouldNotFinishGif, std::nullopt));
    tested.wanted = L"Close all pins";
    tested.openPinMenu(asked + 1);
    CHECK(tested.app.pins().count() == 0);

    // Something was copied in another program since.
    (void)tested.app.gifStopped(9, stillOf(3), where);
    tested.board->someoneCopies();
    tested.app.gifFinished(9, place.gif("not asked for"));
    CHECK(tested.waitForCard(L"GIF ready [Copy] [Save to Screenshots] [Pin] [Edit]") && !tested.board->holds());

    // Into the folder that was chosen at Stop
    tested.app.chooseFolder(place.at(L"Client work"));
    (void)tested.app.gifStopped(10, stillOf(4), where);
    tested.app.chooseFolder(std::nullopt);
    tested.app.gifFinished(10, place.gif("filed"));
    CHECK(tested.waitFor([&] { return place.count(L"Client work") == 1; }));
}

// A real one, each color for 40 ms
std::wstring gifOf(const Place& place, const std::vector<std::uint8_t>& shades, std::uint32_t width, std::uint32_t height) {
    const fs::path path = place.newGif();
    recorder::gif::EncodingThreads threads(1);
    recorder::GifFile file(path);
    recorder::gif::GifEncoder encoder(width, height, file, threads);
    int time = 0;
    for (const std::uint8_t shade : shades) {
        Image image(width, height);
        std::ranges::fill(image.pixels(), std::byte{shade});
        encoder.add(image, recorder::Hundredths(4 * time++));
    }
    encoder.finish(recorder::Hundredths(4 * time));
    return path.wstring();
}

// A file of the person's own, which is theirs: it gets a window, and that is all.
void opensAFileForAWindow() {
    const Place place(L"open file");
    Tested tested(place);
    Editor window(place.name());
    tested.snip();
    tested.app.pressed(Button::Draw);
    CHECK(tested.waitFor([&] { return !tested.opened.empty(); }));
    const std::uint64_t first = tested.drawing.taken;
    tested.app.editorOpened(first, true);
    tested.app.cardClosed();
    const auto lines = tested.app.recentLines().size();
    const auto open = [&](What what, const std::wstring& file) {
        tested.opened.clear();
        window.heard.clear();
        return window.link.send(window.app, {.what = what, .recording = first, .isSnip = true, .saved = {.place = file, .stamp = files::stampOf(file)}});
    };
    const auto hears = [&](What what) {
        return tested.waitFor([&] { return !window.heard.empty(); }) && window.heard.size() == 1 && window.heard[0].what == what && window.heard[0].recording == first;
    };
    const auto isOpened = [&] { return tested.waitFor([&] { return !tested.opened.empty(); }); };
    const std::wstring mine = place.at(L"Client work").path + L"\\Plan.png";
    CHECK(MoveFileW(drawnFile(place, 0x90).c_str(), mine.c_str()));

    CHECK(open(What::OpenPicture, mine) && isOpened() && tested.opened.back() == L"draw");
    CHECK(tested.drawing.taken != first && tested.drawing.saved.place == mine && !tested.drawing.isChanged && shadeOf(tested.drawing.file) == 0x90);
    CHECK(window.heard.empty() && tested.shown() == L"nothing" && tested.app.recentLines().size() == lines);
    const std::uint64_t second = tested.drawing.taken;
    const std::wstring ours = tested.drawing.file;
    tested.app.editorOpened(second, true);
    CHECK(hears(What::SnipTaken));

    // It is saved where it was.
    CHECK(window.link.send(window.app, {.what = What::SaveGif, .recording = second, .isSnip = true, .file = drawnFile(place, 0x40), .saved = tested.drawing.saved}));
    CHECK(tested.waitFor([&] { return window.heard.size() == 2; }) && window.heard[1].what == What::GifSaved && window.heard[1].saved.place == mine);
    CHECK(shadeOf(mine) == 0x40 && tested.shown() == L"nothing" && tested.app.recentLines().size() == lines);
    tested.app.editorEnded(second, false, true);
    CHECK(tested.waitFor([&] { return files::stampOf(ours) == 0; }));  // nobody needs ours any more
    CHECK(files::stampOf(mine) != 0);

    // One that moves goes to the editor.
    tested.hasRecordings = false;  // it was never recorded here
    const std::wstring moving = place.at(L"Client work").path + L"\\Steps.gif";
    CHECK(MoveFileW(gifOf(place, {0x10, 0x90}, 40, 30).c_str(), moving.c_str()));
    CHECK(open(What::OpenGif, moving) && isOpened() && tested.opened.back().starts_with(L"file ") && tested.fromFile.saved.place == moving);
    const std::uint64_t third = std::stoull(tested.opened.back().substr(5));
    tested.app.editorOpened(third, false);
    CHECK(hears(What::SnipTaken));
    tested.app.editorEnded(third, false, false);

    // Nothing that can be shown
    const std::wstring words = place.at(L"Client work").path + L"\\Words.gif";
    std::ofstream(fs::path(words)) << "no GIF";
    CHECK(open(What::OpenGif, words) && hears(What::NoSnipTaken) && tested.opened.empty());
    CHECK(open(What::OpenPicture, words) && hears(What::NoSnipTaken) && tested.opened.empty());
    CHECK(open(What::OpenPicture, mine + L" is gone") && hears(What::NoSnipTaken) && tested.opened.empty());
    CHECK(open(What::OpenPicture, mine) && isOpened());
    tested.app.editorEnded(tested.drawing.taken, false, true);  // without ever having had a window
    CHECK(hears(What::NoSnipTaken));
    CHECK(!open(What::OpenPicture, L"Plan.png") && !open(What::OpenPicture, {}));
}

void playsAGifOnItsCard() {
    const Place place(L"cardgif");
    Tested tested(place);
    const auto shade = [&] {
        const auto& preview = tested.app.preview();
        const Rect picture = preview.layout().picture;
        return test::pixelOf(test::drawnIn(preview.window()), picture.left + 1, picture.top + 1) & 0xFF;
    };
    const auto shows = [&](std::set<std::uint32_t> wanted) {
        return tested.waitFor([&] {
            wanted.erase(shade());
            return wanted.empty();
        });
    };
    fs::create_directories(place.folder() / L"own");
    (void)tested.app.gifStopped(7, stillOf(0x77), {10, 10, 50, 40});
    CHECK(shade() == 0x77);
    tested.app.gifFinished(7, gifOf(place, {0x10, 0x90, 0xE0}, 40, 30));
    if (readWindowsLook().animations) {
        CHECK(shows({0x10, 0x90, 0xE0}));
        // While an area is chosen the card is away, and then it goes on.
        tested.app.setSnipping(true);
        tested.app.setSnipping(false);
        CHECK(shows({0x10, 0x90, 0xE0}));
    } else {
        CHECK(shows({0x10}));
    }
    // A snip takes the card, and the GIF is over.
    const SnipNumber snip = tested.snip();
    CHECK(tested.waitFor([&] { return tested.board->holds() == snip; }));
    for (int i = 0; i < 20; ++i) {
        (void)tested.app.step(10);
        CHECK(shade() == 0xFF);
    }
}

void stepsAsideForItsEditor() {
    const Place place(L"aside");
    Tested tested(place);
    Editor window(place.name());
    tested.app.chooseFolder(place.at(L"Client work"));
    tested.snip();
    CHECK(tested.waitForCard(L"Saved to Client work [Stop saving] [Move to another folder] [Pin] [Draw]"));
    tested.app.pressed(Button::Draw);
    CHECK(tested.waitFor([&] { return !tested.opened.empty(); }) && tested.app.preview().isVisible());  // until its window is there
    const std::uint64_t first = tested.drawing.taken;
    tested.app.editorOpened(first, true);
    CHECK(!tested.app.preview().isVisible() && tested.app.card().has_value());
    CHECK(window.link.send(window.app, {.what = What::SaveGif, .recording = first, .isSnip = true, .file = drawnFile(place, 0x90)}));
    CHECK(tested.waitFor([&] { return window.heard.size() == 1; }) && !tested.app.preview().isVisible());
    tested.app.editorEnded(first, false, true);
    CHECK(tested.app.preview().isVisible() && tested.shown().starts_with(L"Saved to Client work"));

    // Only that one steps aside. The next snip has its card, whatever is still open.
    tested.app.editorOpened(first, true);
    CHECK(!tested.app.preview().isVisible());
    tested.snip();
    CHECK(tested.app.preview().isVisible());
    const SnipNumber gif = tested.app.gifTaken(9, place.gif("a"), std::make_shared<const Image>(40, 30), {10, 10, 50, 40});
    CHECK(tested.waitForCard(L"3 saved to Client work [Stop saving] [Move to another folder] [Pin] [Edit]") && gif != 0);
    tested.app.pressed(Button::Draw);
    tested.app.editorOpened(9, false);
    CHECK(!tested.app.preview().isVisible());
    tested.snip();
    CHECK(tested.app.preview().isVisible() && tested.waitForCard(L"4 saved to Client work [Stop saving] [Move to another folder] [Pin] [Draw]"));
    // And so has one that couldn't be saved.
    tested.app.bringBack(gif);
    tested.app.cardClosed();
    tested.app.chooseFolder(Folder{.path = place.at(L"not there").path, .name = L"not there"});
    const SnipNumber lost = tested.snip();
    CHECK(tested.waitFor([&] { return tested.shown().starts_with(L"Couldn't save to not there."); }) && lost != 0);
    tested.app.pressed(Button::Draw);
    tested.app.editorOpened(tested.drawing.taken, true);
    CHECK(tested.app.preview().isVisible());
    tested.app.cardClosed();
    tested.app.editorEnded(9, false, false);
    tested.app.editorEnded(first, true, true);
    CHECK(tested.shown().starts_with(L"Couldn't save the changes.") && tested.app.preview().isVisible());
}

void makesRoomForARecording() {
    const Place place(L"makesroom");
    Tested tested(place);
    tested.snip();
    CHECK(tested.app.card().has_value());
    // The next snip comes before the view says that it is closed, so the card never shows the last one again.
    tested.app.setSnipping(true);
    const auto last = tested.app.preview().picture();
    tested.snip();
    CHECK(!tested.app.preview().isVisible() && last && tested.app.preview().picture() != last);
    tested.app.setSnipping(false);
    CHECK(tested.app.preview().isVisible());
    tested.app.setSnipping(true);
    tested.app.recordingComes();
    tested.app.setSnipping(false);
    CHECK(!tested.app.card() && !tested.app.preview().isVisible());
    // One that couldn't be saved stays, or nobody would hear of it.
    tested.app.chooseFolder(place.at(L"Client work"));
    moveFolder(place.at(L"Client work").path, place.at(L"moved").path);
    tested.snip();
    CHECK(tested.waitFor([&] { return tested.app.saving().waiting() == 1; }));
    tested.app.recordingComes();
    CHECK(tested.app.card() && tested.app.card()->staysOpen);
}

void keepsAPictureOfEachGif() {
    const Place place(L"gifpicture");
    Tested tested(place);
    Editor window(place.name());
    fs::create_directories(place.folder() / L"own");
    const SnipNumber gif = tested.app.gifStopped(7, stillOf(0x77), {10, 10, 50, 40});
    tested.app.gifFinished(7, gifOf(place, {0x10, 0x90}, 40, 30));
    CHECK(tested.waitForCard(L"Copied [Save to Screenshots] [Pin] [Edit]"));
    // A snip takes its card, and nobody keeps a picture of the GIF any more. Then its editor saves.
    tested.snip();
    CHECK(window.link.send(window.app, {.what = What::SaveGif, .recording = 7, .file = gifOf(place, {0x30, 0x60}, 20, 10)}));
    CHECK(tested.waitForCard(L"Saved to Screenshots [Move to another folder] [Pin] [Edit]"));
    tested.app.pressed(Button::Pin);
    const auto* const pin = tested.app.pins().find(gif);
    CHECK(pin && pin->shape().area().width() == 20);
    // Its card goes, and then the pin, by a double click. Nobody needs the recording after that.
    tested.app.cardClosed();
    tested.freeBytes = 0;
    tested.app.recorderChanged();
    CHECK(tested.released.empty());
    if (pin) {
        SendMessageW(pin->window(), WM_LBUTTONDBLCLK, 0, 0);
    }
    CHECK(tested.waitFor([&] { return std::ranges::find(tested.released, 7u) != tested.released.end(); }));
}

// Edit is there again when a GIF comes back from the recent ones.
void keepsRecordingsForTheRecentOnes() {
    const Place place(L"kept");
    Tested tested(place);
    constexpr std::uint64_t Megabyte = std::uint64_t{1} << 20;
    const auto isLetGo = [&](std::uint64_t recording) { return std::ranges::find(tested.released, recording) != tested.released.end(); };
    const auto record = [&](std::uint64_t recording, std::uint64_t bytes) {
        tested.bytes[recording] = bytes;
        const SnipNumber gif = tested.app.gifTaken(recording, place.gif("a"), stillOf(1), {10, 10, 50, 40});
        CHECK(tested.waitFor([&] { return tested.shown().find(L"[Edit]") != std::wstring::npos && tested.board->holds() == gif; }));
        return gif;
    };
    const SnipNumber first = record(1, 400 * Megabyte);
    tested.app.cardClosed();
    CHECK(tested.shown() == L"nothing" && tested.released.empty());
    tested.app.bringBack(first);
    CHECK(tested.waitForCard(L"Copied [Save to Screenshots] [Pin] [Edit]"));
    tested.app.pressed(Button::Draw);
    CHECK(tested.opened.back() == L"editor 1");
    tested.app.cardClosed();

    // Together they get too large, and the oldest one goes. The one on the card doesn't count.
    (void)record(2, 500 * Megabyte);
    (void)record(3, 300 * Megabyte);
    CHECK(tested.released.empty());
    tested.app.cardClosed();
    CHECK(tested.released == std::vector<std::uint64_t>{1});
    // It comes back all the same. Nobody can read this one, so there is nothing to edit any more.
    tested.gone.insert(1);
    tested.app.bringBack(first);
    CHECK(tested.waitForCard(L"Copied [Save to Screenshots] [Pin]"));
    const SnipNumber readable = tested.app.gifTaken(11, gifOf(place, {0x10, 0x90}, 40, 30), stillOf(1), {10, 10, 50, 40});
    CHECK(tested.waitFor([&] { return tested.board->holds() == readable; }));
    tested.app.cardClosed();
    tested.gone.insert(11);
    tested.app.bringBack(readable);
    CHECK(tested.waitForCard(L"Copied [Save to Screenshots] [Pin] [Edit]"));
    tested.app.pressed(Button::Draw);
    CHECK(tested.opened.back() == L"file 11" && fs::exists(tested.fromFile.file));
    // From its pin too, long after its card.
    tested.app.pressed(Button::Pin);
    tested.app.cardClosed();
    tested.snip();
    tested.app.cardClosed();
    tested.opened.clear();
    tested.wanted = L"Edit";
    tested.openPinMenu(readable);
    CHECK(tested.opened == std::vector<std::wstring>{L"file 11"});
    tested.wanted = L"Close";
    tested.openPinMenu(readable);
    CHECK(tested.waitFor([&] { return tested.app.pins().count() == 0; }));

    // A deleted one goes at once, whether its card shows or not.
    tested.app.chooseFolder(place.at(L"Client work"));
    (void)record(4, Megabyte);
    CHECK(tested.waitForCard(L"Saved to Client work [Stop saving] [Move to another folder] [Pin] [Edit]") && !isLetGo(4));
    tested.wanted = L"Delete";
    tested.app.openMenu({});
    CHECK(isLetGo(4) && !isLetGo(3));

    // The disk gets full. What somebody is just looking at stays.
    (void)record(5, Megabyte);
    tested.freeBytes = 4096 * Megabyte;
    tested.app.recorderChanged();
    tested.app.recordingComes();
    const SnipNumber last = record(6, Megabyte);
    CHECK(isLetGo(2) && isLetGo(3) && isLetGo(5) && !isLetGo(6));
    tested.app.pressed(Button::Pin);
    tested.app.cardClosed();
    CHECK(!isLetGo(6) && tested.app.pins().find(last));
}

// Each one holds files open, however small it is, so nobody pays for those that can't come back any more.
void keepsRecordingsOnlyWhileTheyAreRemembered() {
    const Place place(L"keptfew");
    Tested tested(place);
    const auto snips = [&](std::size_t count) {
        for (std::size_t i = 0; i < count; ++i) {
            const SnipNumber snip = tested.snip();
            CHECK(tested.waitFor([&] {
                const auto lines = tested.app.recentLines();
                return !lines.empty() && lines.front().snip == snip;
            }));
        }
        tested.app.cardClosed();
    };
    const auto record = [&](std::uint64_t recording) {
        const SnipNumber gif = tested.app.gifTaken(recording, place.gif("a"), stillOf(1), {10, 10, 50, 40});
        CHECK(tested.waitFor([&] { return tested.shown().find(L"[Edit]") != std::wstring::npos && tested.board->holds() == gif; }));
        return gif;
    };
    (void)record(1);
    const SnipNumber pinned = record(2);
    tested.app.pressed(Button::Pin);
    snips(RecentRemembered - 2);
    CHECK(tested.released.empty());
    snips(1);
    CHECK(tested.released == std::vector<std::uint64_t>{1});
    // A pin stays on the screen, and Edit on it.
    snips(3);
    const auto* const pin = tested.app.pins().find(pinned);
    CHECK(pin && tested.released.size() == 1);
    if (pin) {
        SendMessageW(pin->window(), WM_LBUTTONDBLCLK, 0, 0);
    }
    CHECK(tested.waitFor([&] { return tested.released == std::vector<std::uint64_t>{1, 2}; }));
}

// Without our own copies only what lies in a folder of the person's can come back.
void keepsOnlySavedRecordingsWithoutCopies() {
    const Place place(L"keptsaved");
    Settings settings;
    settings.keepSnipsForADay = false;
    SettingsStore(place.places().registry).save(settings, {});
    Tested tested(place);
    (void)tested.app.gifTaken(1, place.gif("a"), stillOf(1), {10, 10, 50, 40});
    CHECK(tested.waitForCard(L"Copied [Save to Screenshots] [Pin] [Edit]"));
    tested.app.cardClosed();
    CHECK(tested.released == std::vector<std::uint64_t>{1});
    tested.app.chooseFolder(place.at(L"Client work"));
    (void)tested.app.gifTaken(2, place.gif("b"), stillOf(1), {10, 10, 50, 40});
    CHECK(tested.waitForCard(L"Saved to Client work [Stop saving] [Move to another folder] [Pin] [Edit]"));
    tested.app.cardClosed();
    CHECK(tested.released == std::vector<std::uint64_t>{1});
}

void aRecordingThatComesToNothing() {
    const Place place(L"nogif");
    Tested tested(place);
    tested.app.recordingCanceled(1, stillOf(1), {0, 0, 40, 30});
    CHECK(tested.shown() == L"Recording canceled [Undo]");
    tested.app.pressed(Button::UndoCancel);
    CHECK(tested.undone == std::vector<std::uint64_t>{1} && tested.forgotten.empty() && tested.shown() == L"nothing");

    tested.app.recordingCanceled(2, stillOf(1), {0, 0, 40, 30});
    tested.app.cardClosed();
    CHECK(tested.forgotten == std::vector<std::uint64_t>{2} && tested.shown() == L"nothing");
    // A snip takes the card, and Undo goes with it.
    tested.app.recordingCanceled(3, stillOf(1), {0, 0, 40, 30});
    tested.snip();
    CHECK(tested.forgotten.back() == 3 && tested.shown() == L"Copied [Save to Screenshots] [Pin] [Draw]");
    // What is behind such a card is still there after it.
    tested.app.gifFailed(4, noticeCard(Text::CouldNotRecord, SaveFailure::NoPermission));
    CHECK(tested.shown() == L"Couldn't start recording. / You don't have permission to save there.");
    tested.app.cardClosed();
    CHECK(tested.shown() == L"Copied [Save to Screenshots] [Pin] [Draw]");
    tested.app.cardClosed();

    (void)tested.app.gifStopped(5, stillOf(1), {0, 0, 40, 30});
    tested.app.gifFailed(5, noticeCard(Text::CouldNotFinishGif, SaveFailure::DiskFull));
    CHECK(tested.shown() == L"Couldn't finish the GIF. / The disk is full." && tested.app.card()->staysOpen);
    tested.app.gifFinished(5, place.gif("nobody waits for it"));
    tested.app.cardClosed();
    CHECK(tested.shown() == L"nothing" && !tested.app.saving().isFinishing(5));

    // Left by a crash, so there is only the GIF itself to edit
    tested.gone.insert(6);
    const auto before = tested.board->changes();
    tested.app.gifFound(6, place.gif("found"), stillOf(2), L"Stopped when the app closed unexpectedly.");
    CHECK(tested.shown() == L"Recording found / Stopped when the app closed unexpectedly. [Copy] [Save to Screenshots] [Pin]");
    // Edit comes with our own copy.
    CHECK(tested.waitForCard(L"Recording found / Stopped when the app closed unexpectedly. [Copy] [Save to Screenshots] [Pin] [Edit]"));
    tested.app.pressed(Button::Draw);
    CHECK(tested.opened == std::vector<std::wstring>{L"file 6"});
    CHECK(wordsIn(tested.fromFile.file) == "found" && tested.fromFile.saved.place.empty());
    tested.app.pressed(Button::SaveTo);
    CHECK(tested.waitFor([&] { return place.count(L"Screenshots") == 1; }) && tested.board->changes() == before);

    // The menu beside the clock
    tested.trayLines = {{.what = TrayItem::Do::Recording, .words = L"Stop recording", .number = 2}};
    CHECK(tested.app.trayState().recorder == tested.trayLines);
    tested.app.trayChosen(tested.trayLines[0]);
    CHECK(tested.chosenLine == 2);
}

void keepsNoCopyIfNotAsked() {
    const Place place(L"nocopy");
    Settings settings;
    settings.keepSnipsForADay = false;
    SettingsStore(place.places().registry).save(settings, {});
    Tested tested(place);
    const auto copies = [&] {
        const auto files = fs::directory_iterator(place.folder() / L"own");
        return std::count_if(begin(files), end(files), [](const auto& file) { return file.path().extension() == L".png"; });
    };
    tested.snip();
    CHECK(tested.waitFor([&] { return copies() == 1; }));
    tested.app.cardClosed();
    CHECK(!tested.waitFor([&] { return copies() == 0; }, 300));  // it is on the clipboard
    const SnipNumber second = tested.snip();
    CHECK(tested.waitFor([&] { return copies() == 2; }));  // the card may still save it
    tested.app.pressed(Button::Pin);
    tested.app.cardClosed();
    CHECK(tested.waitFor([&] { return copies() == 1; }));
    tested.board->someoneCopies();
    tested.app.cardClosed();
    CHECK(!tested.waitFor([&] { return copies() == 0; }, 300));  // it is pinned
    SendMessageW(tested.app.pins().find(second)->window(), WM_LBUTTONDBLCLK, 0, 0);
    CHECK(tested.waitFor([&] { return copies() == 0; }));
    // One that waits for its folder is never dropped.
    tested.app.chooseFolder(place.at(L"Client work"));
    moveFolder(place.at(L"Client work").path, place.at(L"moved").path);
    tested.snip();
    CHECK(tested.waitFor([&] { return tested.app.saving().waiting() == 1; }));
    tested.board->someoneCopies();
    tested.app.cardClosed();
    CHECK(!tested.waitFor([&] { return copies() == 0; }, 300));
}

void saysWhenAWindowForbidsIt() {
    const Place place(L"forbidden");
    Tested tested(place);
    tested.app.snipTaken(stillOf(0), {0, 0, 40, 30}, true);
    CHECK(tested.shown() == L"Copied / This window doesn't allow snips. [Save to Screenshots] [Pin] [Draw]");
    tested.snip();
    CHECK(tested.shown() == L"Copied [Save to Screenshots] [Pin] [Draw]");
}

void pinsSnips() {
    const Place place(L"pins");
    Tested tested(place);
    Editor window(place.name());
    const SnipNumber first = tested.snip();
    tested.app.pressed(Button::Pin);
    tested.app.pressed(Button::Pin);  // once is enough
    CHECK(tested.app.pins().count() == 1 && tested.app.pins().find(first));
    const SnipNumber second = tested.snip();
    tested.app.pressed(Button::Pin);
    CHECK(tested.app.pins().count() == 2);

    // Drawn on, it looks like that on its pin too.
    tested.wanted = L"Draw";
    tested.openPinMenu(second);
    CHECK(tested.waitFor([&] { return !tested.opened.empty(); }));
    const Rect before = tested.app.pins().find(second)->shape().area();
    CHECK(window.link.send(window.app, {.what = What::SaveGif, .recording = tested.drawing.taken, .isSnip = true,
                                        .file = drawnFile(place, 0x90)}));
    CHECK(tested.waitFor([&] { return window.heard.size() == 1; }));
    const Rect after = tested.app.pins().find(second)->shape().area();
    CHECK(after.left == before.left && after.width() == 30 && after.height() == 20);  // the size of that file

    SendMessageW(tested.app.pins().find(second)->window(), WM_LBUTTONDBLCLK, 0, 0);
    CHECK(tested.waitFor([&] { return tested.app.pins().count() == 1; }) && !tested.app.pins().find(second));
    // Pinned again it has the size that it was cropped to, at the same corner.
    tested.app.pressed(Button::Pin);
    CHECK(tested.app.pins().find(second)->shape().area() == after && tested.app.pins().find(second)->shape().isRealSize());
    SendMessageW(tested.app.pins().find(second)->window(), WM_LBUTTONDBLCLK, 0, 0);
    CHECK(tested.waitFor([&] { return tested.app.pins().count() == 1; }));
    tested.wanted = L"Close all pins";
    tested.openPinMenu(first);  // there is only one
    const SnipNumber gif = tested.app.gifTaken(9, place.gif("a"), std::make_shared<const Image>(40, 30), {10, 10, 50, 40});
    tested.app.pressed(Button::Pin);
    CHECK(tested.app.pins().count() == 2);
    CHECK(tested.app.pins().isPlaying(gif) && !tested.app.pins().isPlaying(first));
    const bool wasPlaying = *tested.app.pins().isPlaying(gif);  // not if Windows is set to move nothing
    tested.wanted = wasPlaying ? L"Pause" : L"Play";
    tested.openPinMenu(gif);
    CHECK(tested.app.pins().isPlaying(gif) == !wasPlaying);
    tested.wanted = L"Copy";
    tested.openPinMenu(gif);
    CHECK(tested.waitFor([&] { return tested.board->holds() == gif; }));
    tested.wanted = L"Edit";
    tested.openPinMenu(gif);
    CHECK(tested.opened.back() == L"editor 9");
    // What is around one is around all of them, and it is remembered.
    const auto edgeOf = [&](SnipNumber pin) {
        const ui::PinWindow& window = *tested.app.pins().find(pin);
        RECT outside{};
        GetWindowRect(window.window(), &outside);
        return window.shape().area().left - outside.left;
    };
    const auto thin = edgeOf(first);
    CHECK(tested.app.pins().find(first)->shadow() && tested.app.pins().find(gif)->shadow());
    tested.wanted = L"Thick";
    tested.openPinMenu(first);
    tested.wanted = L"Shadow";
    tested.openPinMenu(gif);
    CHECK(edgeOf(first) > thin && edgeOf(gif) == 0);  // that one can be seen through
    CHECK(!tested.app.pins().find(first)->shadow() && !tested.app.pins().find(gif)->shadow());
    const Settings kept = SettingsStore(place.places().registry).load();
    CHECK(kept.pinBorder == 3 && !kept.pinShadow);
    tested.wanted = L"Close all pins";
    tested.openPinMenu(first);
    CHECK(tested.waitFor([&] { return tested.app.pins().count() == 0; }));
}

void pinsTheLastOneByShortcut() {
    const Place place(L"pinlast");
    Tested tested(place);
    tested.app.pinLast();
    CHECK(tested.app.pins().count() == 0);  // there is none yet
    const SnipNumber snip = tested.snip();
    tested.app.cardClosed();
    CHECK(!tested.app.card());
    tested.app.pinLast();
    tested.app.pinLast();
    CHECK(tested.app.pins().count() == 1 && tested.app.pins().find(snip));
    const SnipNumber gif = tested.app.gifTaken(9, place.gif("a"), std::make_shared<const Image>(40, 30), {10, 10, 50, 40});
    tested.app.cardClosed();
    tested.app.setSnipping(true);
    tested.app.pinLast();
    CHECK(!tested.app.pins().find(gif));  // not in the way while an area is chosen
    tested.app.setSnipping(false);
    tested.app.pinLast();
    CHECK(tested.app.pins().find(gif));

    CHECK(tested.used == Settings{});
    SettingsStore other(place.places().registry);
    Settings changed;
    changed.pinKeys.isOn = false;
    other.save(changed, {});
    CHECK(tested.waitFor([&] { return tested.used == changed; }));
}

void looksAfterASavedSnip() {
    const Place place(L"menu");
    Tested tested(place);
    const auto choose = [&](const wchar_t* words) {
        tested.wanted = words;
        tested.app.openMenu({});
    };
    choose(L"Open folder");  // there is nothing yet
    choose(L"Settings");
    CHECK(tested.opened == std::vector<std::wstring>{L"settings"});

    tested.snip();
    choose(L"Delete");  // it is only copied, so there is nothing to delete
    CHECK(tested.shown().starts_with(L"Copied "));
    tested.app.saveLast();
    CHECK(tested.waitForCard(L"Saved to Screenshots [Move to another folder] [Pin] [Draw]") && place.count(L"Screenshots") == 1);
    choose(L"Open folder");
    CHECK(tested.opened.back() == place.at(L"Screenshots").path);
    choose(L"Delete");
    CHECK(place.count(L"Screenshots") == 0 && tested.shown() == L"nothing");
    choose(L"Delete");
    tested.snip();
    CHECK(tested.shown().starts_with(L"Copied "));
}

// What a pin's menu does with files is told on a card, over the one that is there.
void savesFromAPin() {
    const Place place(L"pin menu");
    Tested tested(place);
    const auto choose = [&](SnipNumber snip, const wchar_t* words) {
        tested.wanted = words;
        tested.openPinMenu(snip);
    };
    const auto isJpg = [](const std::wstring& path) {
        const auto bytes = files::readWhole(path);
        return bytes && bytes->size() > 2 && (*bytes)[0] == std::byte{0xFF} && (*bytes)[1] == std::byte{0xD8};
    };
    const SnipNumber first = tested.snip();
    tested.app.pressed(Button::Pin);
    const SnipNumber second = tested.snip();
    tested.app.pressed(Button::Pin);
    choose(first, L"Save to Screenshots");
    CHECK(tested.offered[0] == L"Copy\tCtrl+C" && tested.offered.back() == L"Close all pins");
    CHECK(tested.waitForCard(L"Saved to Screenshots [Move to another folder] [Pin] [Draw]") && place.count(L"Screenshots") == 1);
    tested.app.cardClosed();
    CHECK(tested.shown() == L"Copied [Save to Screenshots] [Pin] [Draw]");  // the one that was there, about the second

    // As another kind of picture, and the file before stays where it is.
    const std::wstring plan = place.at(L"Receipts").path + L"\\Plan.jpg";
    tested.place = plan;
    choose(first, L"Save as");
    CHECK(tested.waitForCard(L"Saved to Receipts [Move to another folder] [Pin] [Draw]") && isJpg(plan) && place.count(L"Screenshots") == 1);
    CHECK(tested.askedPlace[0].starts_with(place.at(L"Screenshots").path) && place.at(L"Screenshots").path + L"\\" + tested.askedPlace[1] + L".png" == tested.askedPlace[0]);
    CHECK(tested.app.saving().lastUsed() == place.at(L"Receipts") && !tested.app.saving().chosen());
    // Nothing is chosen, or something that isn't a picture.
    choose(second, L"Save as");
    tested.place = place.at(L"Receipts").path + L"\\Plan.exe";
    choose(second, L"Save as");
    CHECK(place.count(L"Receipts") == 1);

    // The other one takes its place. So deleting the first must not delete that file.
    tested.place = plan;
    choose(second, L"Save as");
    CHECK(tested.waitForCard(L"Saved to Receipts [Move to another folder] [Pin] [Draw]"));
    choose(first, L"Delete");
    CHECK(std::ranges::find(tested.offered, L"Save to Receipts") != tested.offered.end());  // it has no file any more
    CHECK(fs::exists(plan) && place.count(L"Receipts") == 1 && tested.app.pins().count() == 2);
    choose(second, L"Delete");
    CHECK(!fs::exists(plan) && tested.app.pins().count() == 1 && tested.app.pins().find(first));  // and its pin goes too

    // Into another folder, out of the list that is inside the menu
    tested.app.addFolder(place.at(L"Client work"));
    tested.app.chooseFolder({});
    tested.app.cardClosed();
    const SnipNumber third = tested.snip();
    tested.app.saveLast();
    CHECK(tested.waitForCard(L"Saved to Client work [Move to another folder] [Pin] [Draw]"));
    tested.app.pressed(Button::Pin);
    tested.app.cardClosed();
    tested.picked = place.at(L"Receipts");
    choose(third, L"Move to another folder");  // where it is already isn't in the list, so Windows' own window opens
    CHECK(std::ranges::find(tested.offered, L"Client work") == tested.offered.end());
    CHECK(tested.waitForCard(L"Saved to Receipts [Move to another folder] [Pin] [Draw]"));
    choose(third, L"Client work");  // the other one has a number now, so this one opens a list. The file may still be on its way
    CHECK(tested.waitFor([&] { return place.count(L"Client work") == 1 && place.count(L"Receipts") == 0; }));
}

// Somebody reaches the same file by another way, which can't be told from its path.
void deletesNoneOfAnother() {
    const Place place(L"two ways");
    Tested tested(place);
    const auto saveAs = [&](SnipNumber snip, const std::wstring& path) {
        tested.place = path;
        tested.wanted = L"Save as";
        tested.openPinMenu(snip);
        return tested.waitForCard(L"Saved to Receipts [Move to another folder] [Pin] [Draw]");
    };
    const SnipNumber first = tested.snip();
    tested.app.pressed(Button::Pin);
    CHECK(saveAs(first, place.at(L"Receipts").path + L"\\Plan.png"));
    tested.app.cardClosed();
    const SnipNumber second = tested.snip();
    tested.app.pressed(Button::Pin);
    Sleep(20);  // so that the files can be told apart
    CHECK(saveAs(second, place.at(L"Client work").path + L"\\..\\Receipts\\Plan.png") && place.count(L"Receipts") == 1);
    tested.wanted = L"Delete";
    tested.openPinMenu(first);
    CHECK(place.count(L"Receipts") == 1 && !tested.app.pins().find(first));
    tested.openPinMenu(second);
    CHECK(tested.waitFor([&] { return place.count(L"Receipts") == 0; }));
}

// What the person does while a menu or a window for files is open, or while something waits
void losesNothingMeanwhile() {
    const Place place(L"meanwhile");
    Settings noCopies;
    noCopies.keepSnipsForADay = false;
    SettingsStore(place.places().registry).save(noCopies, {});
    Tested tested(place);
    Editor window(place.name());
    // Nothing else needs our copy by the time that the place is chosen.
    const SnipNumber snip = tested.snip();
    CHECK(tested.waitFor([&] { return !tested.board->file().empty(); }));
    tested.place = place.at(L"Receipts").path + L"\\one.png";
    tested.whilePicking = [&] {
        tested.whilePicking = {};
        tested.app.cardClosed();
        tested.snip();
        CHECK(tested.waitFor([&] { return tested.board->holds() != snip; }));
        tested.app.cardClosed();
    };
    tested.wanted = L"Save as";
    tested.app.openMenu({});
    CHECK(tested.waitFor([&] { return place.count(L"Receipts") == 1; }));
    tested.app.cardClosed();

    // Drawn on and saved, but its folder is gone. What is given to others is what shows, and Delete ends the waiting.
    const fs::path gone = place.folder() / L"Gone";
    fs::create_directories(gone);
    const SnipNumber waits = tested.snip();
    tested.app.pressed(Button::Pin);
    tested.place = (gone / L"two.png").wstring();
    tested.app.openMenu({});
    CHECK(tested.waitForCard(L"Saved to Gone [Move to another folder] [Pin] [Draw]"));
    tested.app.pressed(Button::Draw);
    CHECK(tested.waitFor([&] { return !tested.opened.empty(); }));
    std::ofstream(gone / L"two.png", std::ios::binary | std::ios::app);
    const Handle inUse(CreateFileW((gone / L"two.png").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr));  // nobody may replace it
    CHECK(window.link.send(window.app, {.what = What::SaveGif, .recording = tested.drawing.taken, .isSnip = true, .file = drawnFile(place, 0x90)}));
    CHECK(tested.waitFor([&] { return tested.app.saving().isWaiting(waits) && tested.shown().starts_with(L"Couldn't save"); }));
    tested.wanted = L"Share";
    tested.openPinMenu(waits);
    CHECK(tested.waitFor([&] { return !tested.given.empty(); }) && shadeOf(tested.given[0].file) == 0x90);
}

void hearsKeysOnAPin() {
    const Place place(L"pin keys");
    Tested tested(place);
    const SnipNumber snip = tested.snip();
    tested.app.pressed(Button::Pin);
    const auto press = [&](char key, bool isShift = false) {
        const bool isHeard = tested.app.pressOnPin(snip, static_cast<std::uint8_t>(key), isShift);
        tested.app.doWaiting();
        return isHeard;
    };
    CHECK(!press('X') && !press('0') && press('C'));
    tested.place = place.at(L"Receipts").path + L"\\one.png";
    CHECK(press('S') && tested.waitForCard(L"Saved to Receipts [Move to another folder] [Pin] [Draw]"));  // nothing is chosen, so it asks
    tested.app.chooseFolder(place.at(L"Client work"));
    CHECK(place.count(L"Receipts") == 1 && !press('S'));  // it has a file
    tested.place = place.at(L"Receipts").path + L"\\two.gif";
    CHECK(press('S', true) && tested.waitFor([&] { return place.count(L"Receipts") == 2; }));
    CHECK(press('P') && tested.waitFor([&] { return tested.given.size() == 1; }) && tested.given[0].to == StartOrder::Give::To::Print);
    CHECK(!tested.app.pressOnPin(snip + 1, 'C', false));  // there is none
}

void givesToOtherPrograms() {
    using To = StartOrder::Give::To;
    const Place place(L"give");
    Tested tested(place);
    Editor window(place.name());
    const auto choose = [&](const wchar_t* words) {
        tested.given.clear();
        tested.wanted = words;
        tested.app.openMenu({});
        return tested.waitFor([&] { return !tested.given.empty(); }) ? tested.given[0] : StartOrder::Give{};
    };
    const fs::path opened = place.folder() / L"own" / files::GivenFolder;
    // Right after the snip, before our own copy is written. Nothing of it is saved, so the other program gets a copy.
    tested.snip();
    const StartOrder::Give shared = choose(L"Share");
    CHECK(shared.to == To::Share && fs::path(shared.file).parent_path() == opened && shared.window == reinterpret_cast<std::uintptr_t>(tested.app.preview().window()));
    CHECK(GetFileAttributesW(shared.file.c_str()) == FILE_ATTRIBUTE_READONLY && shadeOf(shared.file) == 0xFF);
    CHECK(choose(L"Print").to == To::Print && place.count(L"own\\Opened") == 1);  // the same one

    // The saved file itself, so that what Paint does with it isn't lost on a copy.
    tested.app.saveLast();
    CHECK(tested.waitForCard(L"Saved to Screenshots [Move to another folder] [Pin] [Draw]"));
    const StartOrder::Give saved = choose(L"Open with");
    CHECK(saved.to == To::OpenWith && fs::path(saved.file).parent_path() == place.at(L"Screenshots").path);
    // Drawn on and only copied, it shows more than that file.
    tested.app.pressed(Button::Draw);
    CHECK(tested.waitFor([&] { return !tested.opened.empty(); }));
    CHECK(window.link.send(window.app, {.what = What::CopyGif, .recording = tested.drawing.taken, .isSnip = true, .file = drawnFile(place, 0x90)}));
    CHECK(tested.waitFor([&] { return window.heard.size() == 1; }));
    const StartOrder::Give drawn = choose(L"Open with");
    CHECK(fs::path(drawn.file).parent_path() == opened && shadeOf(drawn.file) == 0x90);
    // Saved after that, something may be hidden in it. So what was given before only stays for as long as others may
    // still read it.
    const auto lasts = [&] {
        const auto bytes = files::readWhole((place.folder() / L"own" / (fs::path(shared.file).filename().wstring() + files::GivenNote)).wstring());
        std::wstring words(bytes ? bytes->size() / sizeof(wchar_t) : 0, L'\0');
        std::memcpy(words.data(), bytes ? bytes->data() : nullptr, words.size() * sizeof(wchar_t));
        std::wistringstream lines(words);
        std::wstring kind;
        std::uint64_t given = 0;
        std::uint64_t until = 0;
        std::getline(lines, kind);
        lines >> given >> until;
        return until - given;
    };
    CHECK(lasts() == files::Day);
    CHECK(window.link.send(window.app, {.what = What::SaveGif, .recording = tested.drawing.taken, .isSnip = true, .file = drawnFile(place, 0xA0)}));
    CHECK(tested.waitFor([&] { return window.heard.size() == 2 && lasts() == files::ShortestGiven; }));

    // Somebody else has changed the saved file since. That isn't what shows.
    std::ofstream(saved.file, std::ios::binary | std::ios::app) << "more";
    fs::last_write_time(saved.file, fs::file_time_type::clock::now() + std::chrono::hours(1));
    CHECK(fs::path(choose(L"Share").file).parent_path() == opened);

    // While an area is chosen nothing may come up, and if it doesn't work the card says so.
    tested.given.clear();
    tested.app.openMenu({});
    tested.app.setSnipping(true);
    CHECK(!tested.waitFor([&] { return !tested.given.empty(); }, 300));
    tested.app.setSnipping(false);
    tested.canGive = false;
    (void)choose(L"Print");
    CHECK(tested.waitForCard(L"Couldn't print the picture."));
}

void opensItsMenuFromTheCard() {
    const Place place(L"three dots");
    Tested tested(place);
    const SnipNumber snip = tested.snip();
    tested.wanted = L"Pin";
    tested.app.pressed(Button::More);
    CHECK(tested.app.pins().find(snip));
    CHECK((tested.offered[2] == L"Pin\tWin+Shift+D" && tested.offered[4] == L"Save to Screenshots\tWin+Shift+F"));
    // The shortcuts are about the newest one. Beside another they would say something wrong.
    tested.snip();
    tested.app.cardClosed();
    CHECK(tested.waitFor([&] { return tested.app.recentLines().size() == 2; }));
    tested.app.bringBack(snip);
    tested.app.pressed(Button::More);
    CHECK(tested.offered[4] == L"Save to Screenshots");
    Settings like;
    applyLook(like, Look::LikeWindows);
    SettingsStore(place.places().registry).save(like, {});
    const auto hasDots = [&] {
        const auto card = tested.app.card();
        return card && std::ranges::any_of(card->offers, [](const Card::Offer& offer) { return offer.button == Button::More; });
    };
    CHECK(hasDots() && tested.waitFor([&] { return !hasDots(); }));
}

void bringsBackWhatWasMissed() {
    const Place place(L"recent");
    std::wstring savedAt;
    {
        Tested tested(place);
        CHECK(tested.app.recentLines().empty());
        const SnipNumber first = tested.snip();
        CHECK(tested.waitFor([&] { return tested.app.recentLines().size() == 1; }));
        CHECK(tested.app.recentLines()[0].picture && tested.app.recentLines()[0].words.find(L':') != std::wstring::npos);
        tested.app.chooseFolder(place.at(L"Client work"));
        const SnipNumber second = tested.snip();
        CHECK(tested.waitForCard(L"Saved to Client work [Stop saving] [Move to another folder] [Pin] [Draw]"));
        const SnipNumber gif = tested.app.gifTaken(9, place.gif("a"), std::make_shared<const Image>(40, 30), {10, 10, 50, 40});
        CHECK(tested.waitForCard(L"2 saved to Client work [Stop saving] [Move to another folder] [Pin] [Edit]"));
        const auto lines = tested.app.recentLines();
        CHECK(lines.size() == 3 && lines[0].snip == gif && lines[1].snip == second && lines[2].snip == first);
        CHECK(lines[0].words.starts_with(L"GIF, "));

        // It says what it did, and leaves saving and the count alone.
        tested.app.trayChosen({.what = TrayItem::Do::Recent, .number = static_cast<int>(first)});
        CHECK(tested.shown() == L"Copied [Save to Client work] [Pin] [Draw]" && tested.board->holds() == first && tested.board->picture());
        CHECK(tested.app.saving().chosen() == place.at(L"Client work"));
        tested.app.pressed(Button::SaveTo);
        CHECK(tested.waitForCard(L"Saved to Client work [Move to another folder] [Pin] [Draw]") && place.count(L"Client work") == 3);
        tested.app.cardClosed();
        CHECK(tested.shown() == L"nothing");
        tested.app.bringBack(gif);
        CHECK(tested.shown() == L"Copied [Move to another folder] [Pin] [Edit]" && tested.board->holds() == gif && !tested.board->file().empty());
        tested.app.bringBack(77);  // there is none like that
        CHECK(tested.board->holds() == gif);

        tested.app.bringBack(second);
        savedAt = place.folder() / L"Client work";
        tested.wanted = L"Delete";
        tested.app.openMenu({});
        CHECK(place.count(L"Client work") == 2 && tested.app.recentLines().size() == 2);  // nobody wants that one back
        CHECK(tested.waitFor([&] { return fs::exists(place.folder() / L"own" / L"recent.list"); }));
    }
    {
        // The app was started again, and our own copies are gone.
        Tested later(place);
        const auto lines = later.app.recentLines();
        CHECK(lines.size() == 2 && lines[0].words.starts_with(L"GIF, ") && lines[1].picture);
        CHECK((later.app.areaBefore() == Rect{10, 10, 50, 40}));
        later.app.bringBack(lines[1].snip);
        CHECK(later.shown() == L"Copied [Move to another folder] [Pin] [Draw]" && later.board->picture());
        later.app.cardClosed();
        later.app.pinLast();
        CHECK(later.app.pins().count() == 1);
        for (const auto& file : fs::directory_iterator(place.folder() / L"own")) {
            if (file.path().extension() == L".png") {
                fs::remove(file.path());
            }
        }
        CHECK(later.app.recentLines().size() == 2);  // it is still in its folder
        later.app.bringBack(lines[1].snip);
        CHECK(later.waitForCard(L"Copied [Move to another folder] [Pin] [Draw]") && later.board->holds() == lines[1].snip);
        later.app.pressed(Button::Draw);
        CHECK(later.opened.back() == L"draw" && !later.drawing.isChanged && fs::exists(later.drawing.file));
        later.app.cardClosed();

        // And now that is gone too, right after the menu has opened.
        for (const auto& folder : {L"own", L"Client work"}) {
            for (const auto& file : fs::directory_iterator(place.folder() / folder)) {
                if (file.path().extension() == L".png") {
                    fs::remove(file.path());
                }
            }
        }
        later.app.bringBack(lines[1].snip);
        CHECK(later.waitForCard(L"Couldn't copy the snip."));
        CHECK(later.app.recentLines().size() == 1);
    }
}

void deletingLeavesNothingBehind() {
    const Place place(L"deleted");
    Tested tested(place);
    const auto copies = [&] {
        const auto files = fs::directory_iterator(place.folder() / L"own");
        return std::count_if(begin(files), end(files), [](const auto& file) { return file.path().extension() == L".png"; });
    };
    const auto deleteShown = [&] {
        tested.wanted = L"Delete";
        tested.app.openMenu({});
    };
    tested.app.chooseFolder(place.at(L"Client work"));
    tested.snip();
    CHECK(tested.waitForCard(L"Saved to Client work [Stop saving] [Move to another folder] [Pin] [Draw]") && copies() == 1);
    deleteShown();
    CHECK(tested.app.recentLines().empty() && place.count(L"Client work") == 0);
    CHECK(!tested.waitFor([&] { return copies() == 0; }, 300));  // someone may still paste it
    tested.board->someoneCopies();
    CHECK(tested.waitFor([&] { return copies() == 0; }));

    // The same if another snip takes its place there, and if it is pinned. Each version goes.
    const SnipNumber second = tested.snip();
    CHECK(tested.waitForCard(L"Saved to Client work [Stop saving] [Move to another folder] [Pin] [Draw]"));
    Editor window(place.name());
    tested.app.pressed(Button::Draw);
    CHECK(tested.waitFor([&] { return !tested.opened.empty(); }));
    const std::uint64_t taken = tested.drawing.taken;
    CHECK(window.link.send(window.app, {.what = What::SaveGif, .recording = taken, .isSnip = true, .file = drawnFile(place, 0x90)}));
    CHECK(tested.waitFor([&] { return window.heard.size() == 1; }));
    CHECK(tested.waitFor([&] { return copies() == 1; }));  // of the one before it was drawn on nothing is left
    tested.app.pressed(Button::Pin);
    deleteShown();
    tested.snip();
    CHECK(tested.waitForCard(L"Saved to Client work [Stop saving] [Move to another folder] [Pin] [Draw]") && copies() == 2);
    SendMessageW(tested.app.pins().find(second)->window(), WM_LBUTTONDBLCLK, 0, 0);
    CHECK(!tested.waitFor([&] { return copies() == 1; }, 300));  // the window for drawing still has it
    tested.app.editorEnded(taken, false, true);
    CHECK(tested.waitFor([&] { return copies() == 1; }));
    CHECK(tested.app.recentLines().size() == 1);

    // It is still on the clipboard when the app ends, and nobody would delete it later.
    deleteShown();
    CHECK(copies() == 1);
    tested.app.finish();
    CHECK(copies() == 0);
}

void copiesWhatIsWritten() {
    const Place place(L"read");
    Tested tested(place);
    const auto choose = [&] {
        tested.wanted = L"Copy text";
        tested.app.openMenu({});
    };
    tested.app.chooseFolder(place.at(L"Client work"));
    tested.snip();
    CHECK(tested.waitForCard(L"Saved to Client work [Stop saving] [Move to another folder] [Pin] [Draw]"));
    choose();
    CHECK(tested.waitForCard(L"Text copied [Stop saving] [Move to another folder] [Pin] [Draw]") && tested.board->words() == L"Invoice 2026\r\n12.50");
    tested.snip();  // said once
    CHECK(tested.waitForCard(L"2 saved to Client work [Stop saving] [Move to another folder] [Pin] [Draw]"));
    tested.written.clear();
    choose();
    CHECK(tested.waitForCard(L"No text found [Stop saving] [Move to another folder] [Pin] [Draw]") && tested.board->picture());  // the snip is still there
    tested.app.pressed(Button::StopSaving);
    CHECK(tested.shown() == L"Saving stopped [Undo] [Open folder]");

    // The card may be closed before Windows is done.
    tested.app.cardClosed();
    tested.snip();
    tested.written = L"Late";
    choose();
    tested.app.cardClosed();
    CHECK(tested.waitForCard(L"Text copied") && tested.board->words() == L"Late" && tested.app.preview().isVisible());
    tested.app.cardClosed();

    // What somebody copied elsewhere meanwhile is newer than what was asked for before.
    tested.snip();
    tested.written = L"Too late";
    choose();
    tested.board->someoneCopies();
    CHECK(!tested.waitFor([&] { return !tested.board->words().empty(); }, 300));
    // A newer snip stays on the clipboard, however long Windows takes.
    const SnipNumber older = tested.snip();
    tested.written = L"Too late";
    choose();
    const SnipNumber newer = tested.snip();
    CHECK(!tested.waitFor([&] { return !tested.board->words().empty(); }, 300) && tested.board->holds() == newer && newer != older);

    tested.canRead = false;
    tested.snip();
    tested.board->someoneCopies();
    choose();  // it isn't in the menu then
    CHECK(!tested.waitFor([&] { return !tested.board->words().empty(); }, 200));
    tested.canRead = true;
    (void)tested.app.gifTaken(9, place.gif("a"), std::make_shared<const Image>(40, 30), {10, 10, 50, 40});
    tested.board->someoneCopies();
    choose();  // nor for a GIF
    CHECK(!tested.waitFor([&] { return !tested.board->words().empty(); }, 200));
}

// What was seen in a review of the first version of all this.
void aSlowOneDoesntTakeOver() {
    const Place place(L"slow");
    Settings settings;
    settings.keepSnipsForADay = false;
    SettingsStore(place.places().registry).save(settings, {});
    Tested tested(place);
    tested.app.chooseFolder(place.at(L"Client work"));
    const SnipNumber old = tested.snip();
    CHECK(tested.waitForCard(L"Saved to Client work [Stop saving] [Move to another folder] [Pin] [Draw]"));
    tested.app.chooseFolder(std::nullopt);
    tested.board->someoneCopies();
    tested.app.cardClosed();
    CHECK(tested.waitFor([&] { return fs::is_empty(place.folder() / L"own") || place.count(L"own") == 1; }));  // only the list
    tested.app.bringBack(old);  // its file has to be fetched, and before it comes there is a new snip
    const SnipNumber now = tested.snip();
    CHECK(!tested.waitFor([&] { return tested.board->holds() != now; }, 400));
    CHECK(tested.shown() == L"Copied [Save to Client work] [Pin] [Draw]");
    tested.app.saveLast();
    CHECK(tested.waitForCard(L"Saved to Client work [Move to another folder] [Pin] [Draw]") && place.count(L"Client work") == 2);
}

void theCardActsOnItsOwnSnip() {
    const Place place(L"own card");
    Tested tested(place);
    Editor window(place.name());
    const auto draws = [&] {
        const std::size_t before = tested.opened.size();
        tested.app.pressed(Button::Draw);
        CHECK(tested.waitFor([&] { return tested.opened.size() > before; }));
        return tested.drawing.taken;
    };
    const SnipNumber older = tested.snip();
    const std::uint64_t olderTaken = draws();
    const SnipNumber newer = tested.snip();
    const std::uint64_t newerTaken = draws();
    tested.app.bringBack(older);
    // The other one is saved in its window, under this card.
    CHECK(window.link.send(window.app, {.what = What::SaveGif, .recording = newerTaken, .isSnip = true, .file = drawnFile(place, 0x90)}));
    CHECK(tested.waitFor([&] { return window.heard.size() == 1; }));
    CHECK(tested.shown().starts_with(L"Copied ") && draws() == olderTaken && tested.app.preview().isVisible());
    tested.app.cardClosed();
    CHECK(tested.shown() == L"Saved to Screenshots [Move to another folder] [Pin] [Draw]" && draws() == newerTaken);
    tested.app.pressed(Button::Pin);
    CHECK(tested.app.pins().find(newer) && !tested.app.pins().find(older));
}

void theFailureCardIsAboutItsSnip() {
    const Place place(L"own failure");
    {
        Tested tested(place);
        tested.app.chooseFolder(Folder{.path = place.at(L"not there").path, .name = L"not there"});
        tested.snip();
        CHECK(tested.waitFor([&] { return tested.shown().starts_with(L"Couldn't save to not there."); }));
        tested.app.chooseFolder(place.at(L"Client work"));
        tested.snip();
        CHECK(tested.waitFor([&] { return place.count(L"Client work") == 1; }));
        // Another failure card can lie over it all, but the shortcut still pins the last snip.
        tested.app.pinLast();
        CHECK(tested.app.pins().count() == 1);
        CHECK(tested.waitFor([&] { return tested.app.recentLines().size() == 2; }));
    }
    Tested later(place);
    CHECK((later.app.areaBefore() == Rect{0, 0, 80, 60}));  // also if that one still waits
    CHECK(later.waitFor([&] { return later.shown().starts_with(L"Couldn't save to not there."); }));
    later.wanted = L"Delete";
    later.app.openMenu({});  // it has no file that could be deleted
    CHECK(place.count(L"Client work") == 1 && later.shown().starts_with(L"Couldn't save to not there."));
}

void deletesThroughTheMenuToo() {
    const Place place(L"menus");
    Tested tested(place);
    const auto copies = [&] {
        const auto files = fs::directory_iterator(place.folder() / L"own");
        return std::count_if(begin(files), end(files), [](const auto& file) { return file.path().extension() == L".png"; });
    };
    tested.app.chooseFolder(place.at(L"Client work"));
    const SnipNumber snip = tested.snip();
    CHECK(tested.waitForCard(L"Saved to Client work [Stop saving] [Move to another folder] [Pin] [Draw]"));
    tested.app.pressed(Button::Pin);
    tested.wanted = L"Delete";
    tested.app.openMenu({});
    tested.board->someoneCopies();
    CHECK(!tested.waitFor([&] { return copies() == 0; }, 200));

    // Drawn on from the pin and saved once more, it isn't deleted any more.
    Editor window(place.name());
    tested.wanted = L"Draw";
    tested.openPinMenu(snip);
    CHECK(tested.waitFor([&] { return !tested.opened.empty(); }));
    CHECK(window.link.send(window.app, {.what = What::SaveGif, .recording = tested.drawing.taken, .isSnip = true, .file = drawnFile(place, 0x90)}));
    CHECK(tested.waitFor([&] { return window.heard.size() == 1; }) && tested.app.recentLines().size() == 1);
    tested.app.editorEnded(tested.drawing.taken, false, true);
    tested.wanted = L"Close";
    tested.openPinMenu(snip);
    CHECK(tested.waitFor([&] { return tested.app.pins().count() == 0; }));
    CHECK(tested.waitFor([&] { return copies() == 1; }));  // the version from before goes a moment later
    CHECK(!tested.waitFor([&] { return copies() == 0; }, 200));

    // And now for good, with the menu of the pin.
    tested.app.pressed(Button::Pin);
    tested.wanted = L"Delete";
    tested.app.openMenu({});
    tested.board->someoneCopies();
    tested.wanted = L"Close";
    tested.openPinMenu(snip);
    CHECK(tested.waitFor([&] { return copies() == 0; }));
}

void remembersWhatComesAtTheEnd() {
    const Place place(L"end");
    {
        Tested tested(place);
        tested.snip();
        (void)tested.app.gifTaken(9, place.gif("a"), std::make_shared<const Image>(40, 30), {10, 10, 50, 40});
        tested.app.close();  // right away, as when Exit ends the recording
        tested.app.run();
    }
    {
        Tested later(place);
        CHECK(later.app.recentLines().size() == 2);
        later.snip();
        later.app.finish();  // as when Windows signs out
    }
    Tested last(place);
    CHECK(last.app.recentLines().size() == 3);
}

void forgetsNoVersion() {
    // Something was hidden and only copied, and then the app was started again.
    const Place place(L"versions");
    const auto copies = [&] {
        const auto files = fs::directory_iterator(place.folder() / L"own");
        return std::count_if(begin(files), end(files), [](const auto& file) { return file.path().extension() == L".png"; });
    };
    {
        Tested tested(place);
        Editor window(place.name());
        tested.snip();
        tested.app.pressed(Button::Draw);
        CHECK(tested.waitFor([&] { return !tested.opened.empty(); }));
        CHECK(window.link.send(window.app, {.what = What::CopyGif, .recording = tested.drawing.taken, .isSnip = true, .file = drawnFile(place, 0x90)}));
        CHECK(tested.waitFor([&] { return window.heard.size() == 1; }) && copies() == 2);
        tested.app.finish();
    }
    Tested later(place);
    const auto lines = later.app.recentLines();
    CHECK(lines.size() == 1);
    later.app.bringBack(lines.at(0).snip);
    later.app.pressed(Button::SaveTo);
    CHECK(later.waitForCard(L"Saved to Screenshots [Move to another folder] [Pin] [Draw]") && later.waitFor([&] { return copies() == 1; }));
}

void copiesWords() {
    const Place place(L"words");
    Tested tested(place);
    tested.app.copyText(L"#1A2B3C");
    CHECK(tested.board->words() == L"#1A2B3C" && !tested.waitFor([&] { return tested.shown() != L"nothing"; }, 100));
    tested.board->isTaken = true;
    tested.app.copyText(L"#000000");
    CHECK(tested.waitForCard(L"Couldn't copy. Another app is using the clipboard."));
}

void bringsBackUnderAFailure() {
    const Place place(L"recentfailure");
    Tested tested(place);
    const SnipNumber first = tested.snip();
    tested.app.chooseFolder(Folder{.path = place.at(L"not there").path, .name = L"not there"});
    const SnipNumber second = tested.snip();
    CHECK(tested.waitFor([&] { return tested.shown().starts_with(L"Couldn't save to not there."); }));
    tested.app.bringBack(first);
    CHECK(tested.shown().starts_with(L"Copied [Save to") && tested.board->holds() == first);
    tested.app.cardClosed();
    CHECK(tested.shown().starts_with(L"Couldn't save to not there."));
    tested.wanted = L"Copy";
    tested.app.openMenu({});
    CHECK(tested.board->holds() == second);  // the card is about that one again
    tested.app.pinLast();
    CHECK(tested.app.pins().find(first));  // and that was the last one anybody asked for
}

void followsFileExplorer() {
    const Place place(L"explorer");
    Tested tested(place);
    CHECK(tested.inExplorer == std::vector{true});
    HWND const app = Link::find(link::Role::App, place.name());
    CHECK(!Link::tell(app, {.what = What::UseFolder}));
    CHECK(Link::tell(app, {.what = What::UseFolder, .file = place.at(L"Client work").path}));
    CHECK(tested.waitFor([&] { return tested.app.saving().chosen() == place.at(L"Client work"); }));

    const SettingsStore other(place.places().registry);
    Settings off;
    off.explorerMenu = false;
    other.save(off, {});
    CHECK(tested.waitFor([&] { return tested.inExplorer == std::vector{true, false}; }));
}

// Some cards say something that has nothing to do with the snip before them.
void isntAlwaysAboutTheLastSnip() {
    const Place place(L"about");
    Tested tested(place);
    const auto click = [&] {
        const Rect& picture = tested.app.preview().layout().picture;
        const LPARAM middle = MAKELPARAM((picture.left + picture.right) / 2, (picture.top + picture.bottom) / 2);
        SendMessageW(tested.app.preview().window(), WM_LBUTTONDOWN, MK_LBUTTON, middle);
        SendMessageW(tested.app.preview().window(), WM_LBUTTONUP, 0, middle);
    };
    // Large enough that its middle isn't below a button
    (void)tested.app.snipTaken(std::make_shared<const Image>(400, 300), {0, 0, 400, 300});
    click();
    CHECK(tested.waitFor([&] { return tested.opened == std::vector<std::wstring>{L"draw"}; }));
    const std::uint64_t drawn = tested.drawing.taken;
    tested.app.dragOut();
    CHECK(tested.opened.size() == 2);

    tested.app.recordingCanceled(3, stillOf(1), {0, 0, 40, 30});
    click();
    tested.app.dragOut();
    CHECK(tested.opened.size() == 2 && tested.shown() == L"Recording canceled [Undo]");
    tested.app.cardClosed();

    // The window for the first one ends by a fault, and its card shows that one.
    (void)tested.app.snipTaken(std::make_shared<const Image>(40, 30), {0, 0, 40, 30});
    CHECK(tested.app.preview().picture()->width() == 40);
    tested.app.editorEnded(drawn, true, true);
    CHECK(tested.shown().starts_with(L"Couldn't save the changes.") && tested.app.preview().picture()->width() == 400);
    tested.app.cardClosed();
    CHECK(tested.shown().starts_with(L"Copied") && tested.app.preview().picture()->width() == 40);
}

void copiesTheGifThatIsMeant() {
    // A frame is deleted and the GIF copied. Then that is undone, and it is copied again.
    const Place place(L"copies");
    Tested tested(place);
    Editor editor(place.name());
    const auto send = [&](Message message) {
        message.recording = 42;
        const std::size_t before = editor.heard.size();
        CHECK(editor.link.send(editor.app, message));
        CHECK(tested.waitFor([&] { return editor.heard.size() == before + 1; }));
    };
    // What would be dragged out is what was copied last.
    const auto dragged = [&] {
        tested.opened.clear();
        tested.app.dragOut();
        return tested.opened.empty() ? std::string{} : wordsIn(tested.opened.back());
    };
    tested.app.gifTaken(42, place.gif("as recorded"), nullptr, {});
    CHECK(tested.waitFor([&] { return dragged() == "as recorded"; }));
    send({.what = What::CopyGif, .file = place.gif("shorter")});
    CHECK(dragged() == "shorter");
    send({.what = What::CopyGif});
    CHECK(dragged() == "as recorded");

    send({.what = What::SaveGif, .file = place.gif("saved"), .edited = {1, 1}});
    const Message::Saved saved = editor.heard.back().saved;
    CHECK(tested.edits.at(42) == 1);
    send({.what = What::CopyGif, .file = place.gif("shorter again"), .saved = saved, .edited = {1, 2}});
    CHECK(tested.edits.at(42) == 1);  // the GIF in the folder is still the one before
    send({.what = What::SaveGif, .file = place.newGif().wstring(), .saved = saved, .edited = {1, 3}});
    CHECK(editor.heard.back().isLost && tested.edits.at(42) == 1);  // there was no such GIF
    CHECK(dragged() == "shorter again");
    send({.what = What::CopyGif, .saved = saved});
    CHECK(dragged() == "saved" && wordsIn(saved.place) == "saved");
}

// The editor ends right after it has saved, and Edit is pressed before the app has everything.
void editsWhatWasSavedLast() {
    const Place place(L"editlast");
    Tested tested(place);
    Editor editor(place.name());
    fs::create_directories(place.folder() / L"own");
    const auto opened = [&] { return std::ranges::find(tested.opened, L"editor 42") != tested.opened.end(); };
    tested.app.gifTaken(42, gifOf(place, {0x10}, 40, 30), stillOf(0x10), {10, 10, 50, 40});
    CHECK(tested.waitForCard(L"Copied [Save to Screenshots] [Pin] [Edit]"));
    for (const bool isThere : {true, false}) {
        tested.opened.clear();
        const std::wstring file = isThere ? gifOf(place, {0x20}, 40, 30) : place.newGif().wstring();
        CHECK(editor.link.send(editor.app, {.what = What::SaveGif, .recording = 42, .file = file, .edited = {1, isThere ? 5U : 6U}}));
        tested.app.later([&] { tested.app.pressed(Button::Draw); });  // right after it has heard of the GIF
        // If the GIF couldn't be taken, the version before is the last one.
        CHECK(tested.waitFor(opened) && tested.openedWith == 5);
    }
}

void showsTheGifThatIsMeant() {
    // Cut to a smaller size and copied. Then that is undone, and it is copied as it was.
    const Place place(L"backagain");
    Tested tested(place);
    Editor editor(place.name());
    fs::create_directories(place.folder() / L"own");
    const SnipNumber gif = tested.app.gifTaken(42, gifOf(place, {0x10}, 40, 30), std::make_shared<const Image>(40, 30), {10, 10, 50, 40});
    CHECK(tested.waitFor([&] { return tested.board->holds() == gif; }));
    for (const std::wstring& file : {gifOf(place, {0x10}, 20, 30), std::wstring{}}) {
        const std::size_t before = editor.heard.size();
        CHECK(editor.link.send(editor.app, {.what = What::CopyGif, .recording = 42, .file = file}));
        CHECK(tested.waitFor([&] { return editor.heard.size() == before + 1; }));
    }
    tested.app.cardClosed();
    tested.app.bringBack(gif);
    CHECK(tested.app.preview().picture()->width() == 40);
}

// A GIF was copied and pinned before something in it was hidden. Once that is saved, what it was
// before must be nowhere of ours.
void keepsNothingThatWasHidden() {
    const Place place(L"hidden");
    Tested tested(place);
    Editor editor(place.name());
    fs::create_directories(place.folder() / L"own");
    const auto ours = [&] {
        const auto files = fs::directory_iterator(place.folder() / L"own");
        return std::count_if(begin(files), end(files), [](const auto& file) { return file.path().extension() == L".gif"; });
    };
    const auto send = [&](Message message) {
        message.recording = 42;
        const std::size_t before = editor.heard.size();
        CHECK(editor.link.send(editor.app, message));
        CHECK(tested.waitFor([&] { return editor.heard.size() == before + 1; }));
        return editor.heard.back();
    };
    // Its first picture, wherever we have one.
    const SnipNumber gif = tested.app.gifTaken(42, gifOf(place, {0x10}, 40, 30), stillOf(0x10), {10, 10, 50, 40});
    const auto looksLike = [&](std::uint8_t shade) {
        return tested.waitFor([&] {
            const auto lines = tested.app.recentLines();
            const auto* const pin = tested.app.pins().find(gif);
            return shadeOf(tested.app.preview().picture()) == shade && pin && shadeOf(pin->picture()) == shade &&
                   lines.size() == 1 && shadeOf(lines[0].picture) == shade;
        });
    };
    CHECK(tested.waitFor([&] { return tested.board->holds() == gif; }));
    tested.app.pressed(Button::Pin);
    CHECK(looksLike(0x10));
    tested.app.editorOpened(42, false);
    const Message first = send({.what = What::SaveGif, .file = gifOf(place, {0x20}, 40, 30)});
    CHECK(first.what == What::GifSaved && !tested.hiding[42]);
    CHECK(looksLike(0x20) && tested.waitFor([&] { return ours() == 1; }));

    // As long as it isn't saved everything stays.
    {
        const Handle open(CreateFileW(first.saved.place.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr));
        CHECK(send({.what = What::SaveGif, .hides = true, .file = gifOf(place, {0x80}, 40, 30)}).what == What::GifNotSaved);
        CHECK(!tested.hiding[42] && ours() == 2);
    }
    tested.app.setAway(true);
    tested.app.setAway(false);
    CHECK(tested.waitFor([&] { return editor.heard.back().what == What::GifSaved; }) && tested.hiding[42]);
    CHECK(tested.waitFor([&] { return ours() == 1; }) && looksLike(0x80));
    CHECK(tested.board->holds() == gif && fs::exists(tested.board->file()));

    // Undo in the same editor, and saved like that: it is a GIF like any other again.
    CHECK(send({.what = What::SaveGif, .file = gifOf(place, {0x30}, 40, 30)}).what == What::GifSaved && !tested.hiding[42]);
    // Hidden after all, while another program has the clipboard. What lies there goes as soon as it can.
    tested.board->isTaken = true;
    CHECK(send({.what = What::SaveGif, .hides = true, .file = gifOf(place, {0x90}, 40, 30)}).what == What::GifSaved);
    CHECK(tested.hiding[42] && !tested.waitFor([&] { return ours() < 2; }, 200));
    tested.board->isTaken = false;
    tested.app.editorEnded(42, false, false);
    CHECK(!tested.waitFor([&] { return ours() < 2; }, 200));
    tested.board->someoneCopies();
    CHECK(tested.waitFor([&] { return ours() == 1; }) && looksLike(0x90));

    // Once more without, and only copied. It stays on the clipboard as somebody wanted, but no longer.
    tested.app.editorOpened(42, false);
    CHECK(send({.what = What::CopyGif, .file = gifOf(place, {0x40}, 40, 30)}).what == What::GifCopied);
    CHECK(looksLike(0x40) && ours() == 2);
    tested.app.editorEnded(42, false, false);
    CHECK(!tested.waitFor([&] { return ours() < 2; }, 200));
    tested.board->someoneCopies();
    CHECK(tested.waitFor([&] { return ours() == 1; }) && looksLike(0x90) && tested.hiding[42]);
}

void saysThatALateSaveFailed() {
    // The GIF was saved, and another snip was taken since. Then its editor saves it again, and
    // someone has the file open.
    const Place place(L"late");
    Tested tested(place);
    Editor editor(place.name());
    tested.app.gifTaken(42, place.gif("first"), nullptr, {});
    CHECK(editor.link.send(editor.app, {.what = What::SaveGif, .recording = 42, .file = place.gif("second")}));
    CHECK(tested.waitFor([&] { return editor.heard.size() == 1; }));
    tested.snip();
    tested.snip();
    const std::wstring before = tested.shown();
    const std::wstring path = editor.heard[0].saved.place;
    {
        const Handle open(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr));
        CHECK(editor.link.send(editor.app, {.what = What::SaveGif, .recording = 42, .file = place.gif("third"), .edited = {1, 3}}));
        CHECK(tested.waitFor([&] { return editor.heard.size() == 2; }) && editor.heard[1].what == What::GifNotSaved);
        CHECK(tested.edits.at(42) == 3);  // the app has it and tries again, so Edit has to show it
        CHECK(tested.shown().starts_with(L"Couldn't save to Screenshots. / Another app is using this file."));
    }
    tested.app.setAway(true);
    tested.app.setAway(false);
    CHECK(tested.waitFor([&] { return editor.heard.size() == 3; }) && editor.heard[2].what == What::GifSaved);
    CHECK(wordsIn(editor.heard[2].saved.place) == "third" && wordsIn(path) == "second");  // a name of its own beside it
    CHECK(before != tested.shown() && tested.app.saving().waiting() == 0);
}

void looksAfterTwoEditorsInTrouble() {
    const Place place(L"two");
    Tested tested(place);
    constexpr wchar_t Trouble[] = L"Couldn't save the changes. / The disk is full. [Edit]";
    Editor first(place.name());
    Editor second(place.name());
    CHECK(first.link.send(first.app, {.what = What::GifNotSaved, .recording = 7, .why = SaveFailure::DiskFull}));
    CHECK(second.link.send(first.app, {.what = What::GifNotSaved, .recording = 8, .why = SaveFailure::DiskFull}));
    CHECK(first.link.send(first.app, {.what = What::GifNotSaved, .recording = 7, .why = SaveFailure::DiskFull}));  // tried again
    CHECK(tested.waitForCard(Trouble));
    tested.app.pressed(Button::EditAgain);
    CHECK(first.heard.size() == 1 && first.heard[0].what == What::ShowEditor && second.heard.empty());
    CHECK(tested.shown() == Trouble);  // now about the other one
    tested.app.cardClosed();
    CHECK(second.heard.size() == 1 && second.heard[0].what == What::EndEditor && first.heard.size() == 1);
    CHECK(tested.shown() == L"nothing");
}

void namesFolders() {
    CHECK(folderName(L"D:\\Client work") == L"Client work" && folderName(L"D:\\Client work\\") == L"Client work");
    CHECK(folderName(L"D:\\") == L"D:\\" && folderName(L"\\\\server\\share") == L"share" && folderName(L"").empty());
}

// ---- for someone new

void welcomesSomeoneNew() {
    const Place place(L"welcome");
    {
        Tested known(place);  // the app was there before it had any hints
        CHECK(!known.app.welcome());
        known.snip();
        CHECK(known.app.card()->atRest.empty());
        known.app.pressed(Button::Pin);
        CHECK(known.app.pins().count() == 1 && !known.app.pins().hint());
    }
    Tested tested(place);
    tested.app.startHintsOver();
    CHECK(tested.app.welcome());
    CHECK(tested.shown() == L"Press Win+Shift+S to take a snip / It's on the clipboard right away. [Take a snip] [Settings]");
    CHECK(tested.app.card()->isFromApp && tested.app.card()->staysOpen && !tested.app.preview().picture() && tested.sounds == 0);
    CHECK(!tested.app.preview().layout().appIcon.empty() && IsWindowVisible(tested.app.preview().window()));
    tested.app.pressed(Button::TakeSnip);
    CHECK(tested.opened == std::vector<std::wstring>{L"snip"} && tested.shown() == L"nothing");
    CHECK(!tested.app.welcome());  // once

    tested.app.startHintsOver();  // installed again
    CHECK(tested.app.welcome());
    tested.app.pressed(Button::Settings);
    CHECK(tested.opened.back() == L"settings" && tested.shown() == L"nothing");

    tested.app.startHintsOver();
    CHECK(tested.app.welcome());
    tested.app.cardClosed();
    CHECK(tested.opened.size() == 2 && tested.shown() == L"nothing");

    // Whoever knows the keys already just takes one, and its own card comes.
    tested.app.startHintsOver();
    CHECK(tested.app.welcome());
    tested.snip();
    CHECK(tested.shown() == L"Copied [Save to Screenshots] [Pin] [Draw]");
    tested.app.cardClosed();
    CHECK(tested.shown() == L"nothing");

    SettingsStore window(place.places().registry);
    Settings off;
    off.hints = false;
    window.save(off, {});
    CHECK(tested.waitFor([&] { return !tested.app.settings().hints; }));
    tested.app.startHintsOver();
    CHECK(!tested.app.welcome() && tested.shown() == L"nothing");
}

void saysMoreAboutTheFirstSnip() {
    constexpr wchar_t More[] = L"Copied. Point here to save, pin or draw.";
    const Place place(L"first");
    const auto atRest = [](const Tested& tested) { return tested.app.card() ? tested.app.card()->atRest : L"nothing"; };
    {
        Tested tested(place);
        tested.app.startHintsOver();
        (void)tested.app.snipTaken(std::make_shared<const Image>(40, 30), {0, 0, 40, 30}, true);
        CHECK(atRest(tested).empty());  // another matter
        (void)tested.app.snipTaken(std::make_shared<const Image>(40, 30), {0, 0, 40, 30}, false, true);
        CHECK(atRest(tested).empty());  // after a finger its buttons are there
        tested.app.chooseFolder(place.at(L"Receipts"));
        tested.snip();
        CHECK(atRest(tested).empty());  // it says where that one went
        tested.app.pressed(Button::StopSaving);
        tested.snip();
        CHECK(atRest(tested).empty() && tested.shown().starts_with(L"Copied. Saving is off."));
        // Too quick to be read, a few times over
        for (int i = 0; i < Hints::Glimpses; ++i) {
            tested.app.cardClosed();
            tested.snip();
            CHECK(atRest(tested) == More && tested.shown().starts_with(L"Copied "));
        }
        tested.app.cardClosed();
        tested.snip();
        CHECK(atRest(tested).empty());
    }
    {
        Tested later(place);  // remembered
        later.snip();
        CHECK(atRest(later).empty());
        later.app.startHintsOver();
        later.snip();
        CHECK(atRest(later) == More);
        later.app.pressed(Button::Pin);  // found
        CHECK(atRest(later).empty() && later.app.pins().hint() && later.shown().starts_with(L"Copied "));
        // That was the first pin as well, and the second one needs no words.
        const HWND hint = later.app.pins().hint()->window();
        later.snip();
        CHECK(atRest(later).empty());
        later.app.pressed(Button::Pin);
        CHECK(later.app.pins().count() == 2 && later.app.pins().hint()->window() == hint);
    }
    Tested read(place);
    read.app.startHintsOver();
    read.snip();
    CHECK(atRest(read) == More);
    Sleep(3000);  // time to read it
    read.app.cardClosed();
    read.snip();
    CHECK(atRest(read).empty());
}

void offersAFolderAfterAFew() {
    const Place place(L"several");
    Tested tested(place);  // news for those who had the app before, too
    for (int i = 0; i < Hints::InARow; ++i) {
        CHECK(!tested.app.seriesUntil());
        tested.snip();
    }
    CHECK(tested.app.seriesUntil() > now());
    tested.app.hintShown(Hint::Folder, false);
    CHECK(tested.app.seriesUntil().has_value());
    tested.app.hintShown(Hint::Folder, true);
    CHECK(!tested.app.seriesUntil());

    tested.app.startHintsOver();
    CHECK(tested.app.seriesUntil().has_value());
    tested.app.chooseFolder(place.at(L"Receipts"));
    tested.app.trayChosen({.what = TrayItem::Do::ClipboardOnly});
    CHECK(!tested.app.seriesUntil());  // whoever has chosen one knows about them
    for (int i = 0; i < Hints::InARow; ++i) {
        tested.snip();
    }
    CHECK(!tested.app.seriesUntil());
}

}  // namespace

int main() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) {
        return 1;
    }
    namesFolders();
    aSeriesAndThePrivateSnip();
    theFolderIsGoneInTheMiddle();
    waitingSnipsGoWhereTheyBelong();
    goesOnUnderAWindowOfWindows();
    waitingSnipsGoElsewhereWhenAsked();
    savesOneElsewhere();
    offersTheOtherFolderAgainWhenMovingFails();
    soundsLikeWindowsOwn();
    followsTheSettings();
    savesWhatTheEditorHandsOver();
    takesOnlyWhatAnEditorMade();
    saysWhatWentWrongWithAnEditedGif();
    copiesTheGifThatIsMeant();
    editsWhatWasSavedLast();
    showsTheGifThatIsMeant();
    keepsNothingThatWasHidden();
    isntAlwaysAboutTheLastSnip();
    saysThatALateSaveFailed();
    looksAfterTwoEditorsInTrouble();
    worksWhileAFolderIsChosen();
    savesWhatWasDrawnOnASnip();
    savesADrawingWhereItIsTold();
    offersTheNameItHas();
    eachVersionGetsWhereItBelongs();
    hearsOnlyOfItsOwnSave();
    pinsWhatWasDrawn();
    takesANewSnipForAWindow();
    opensAFileForAWindow();
    renewsWhatIsOnTheClipboard();
    aCopyDoesntMakeItForgetTheFolder();
    anOlderVersionDoesntComeBack();
    finishesAGif();
    playsAGifOnItsCard();
    keepsAPictureOfEachGif();
    stepsAsideForItsEditor();
    makesRoomForARecording();
    keepsRecordingsForTheRecentOnes();
    keepsRecordingsOnlyWhileTheyAreRemembered();
    keepsOnlySavedRecordingsWithoutCopies();
    aRecordingThatComesToNothing();
    keepsNoCopyIfNotAsked();
    saysWhenAWindowForbidsIt();
    pinsSnips();
    pinsTheLastOneByShortcut();
    looksAfterASavedSnip();
    savesFromAPin();
    deletesNoneOfAnother();
    losesNothingMeanwhile();
    hearsKeysOnAPin();
    givesToOtherPrograms();
    opensItsMenuFromTheCard();
    bringsBackWhatWasMissed();
    bringsBackUnderAFailure();
    deletingLeavesNothingBehind();
    copiesWhatIsWritten();
    aSlowOneDoesntTakeOver();
    theCardActsOnItsOwnSnip();
    theFailureCardIsAboutItsSnip();
    deletesThroughTheMenuToo();
    remembersWhatComesAtTheEnd();
    forgetsNoVersion();
    copiesWords();
    followsFileExplorer();
    welcomesSomeoneNew();
    saysMoreAboutTheFirstSnip();
    offersAFolderAfterAFew();
    return test::checkResult();
}

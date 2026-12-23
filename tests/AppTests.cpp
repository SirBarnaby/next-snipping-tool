// The whole way of a snip and of a GIF, with real files and real messages between windows. Nothing
// reaches the screen or the clipboard. Files, registry and messages are in places of their own.

#include "Check.h"
#include "app/App.h"

#include <objbase.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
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
    explicit Place(const wchar_t* name)
        : name_(L"SnippingTest" + std::to_wstring(GetCurrentProcessId()) + name), folder_(fs::temp_directory_path() / name_) {
        fs::create_directories(folder_ / L"Client work");
        fs::create_directories(folder_ / L"Receipts");
        fs::create_directories(folder_ / L"Screenshots");
    }
    ~Place() {
        std::error_code ignored;
        fs::remove_all(folder_, ignored);
        RegDeleteTreeW(HKEY_CURRENT_USER, (L"Software\\" + name_).c_str());
    }
    Place(const Place&) = delete;
    Place& operator=(const Place&) = delete;

    [[nodiscard]] Folder at(const wchar_t* name) const { return {.path = (folder_ / name).wstring(), .name = name}; }
    [[nodiscard]] App::Places places() const {
        return {.ownFolder = (folder_ / L"own").wstring(),
                .registry = L"Software\\" + name_,
                .usualFolder = at(L"Screenshots"),
                .apart = name_,
                .isTest = true};
    }
    [[nodiscard]] std::size_t count(const wchar_t* name) const {
        const auto files = fs::directory_iterator(folder_ / name);
        return static_cast<std::size_t>(std::count_if(begin(files), end(files), [](const auto&) { return true; }));
    }
    [[nodiscard]] std::wstring gif(const std::string& words) const {
        fs::create_directories(folder_ / L"own");
        const fs::path path = folder_ / (L"finished " + std::to_wstring(++gifs_) + L".gif");
        std::ofstream(path, std::ios::binary) << words;
        return path.wstring();
    }
    [[nodiscard]] fs::path folder() const { return folder_; }
    [[nodiscard]] const std::wstring& name() const { return name_; }

private:
    std::wstring name_;
    fs::path folder_;
    mutable int gifs_ = 0;
};

std::string wordsIn(const std::wstring& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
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
                               .openFolder = [this](const std::wstring& path) { opened.push_back(path); },
                               .recycle = [](const std::wstring& path) { return DeleteFileW(path.c_str()) != FALSE; },
                               .dragOut = [this](const std::wstring& path) { opened.push_back(path); },
                               .showMenu = [this](POINT, const std::vector<MenuLine>& lines) { return choose(lines); },
                               .showInExplorer = [this](bool shown) { inExplorer.push_back(shown); },
                               .openSettings = [this] { opened.emplace_back(L"settings"); },
                               .startSnip = [this] { opened.emplace_back(L"snip"); },
                               .openEditor = [this](std::uint64_t recording) { opened.push_back(L"editor " + std::to_wstring(recording)); },
                               .draw = [this](SnipNumber snip) { opened.push_back(L"draw " + std::to_wstring(snip)); },
                               .pin = [this](SnipNumber snip) { opened.push_back(L"pin " + std::to_wstring(snip)); },
                               .end = [this] { app.close(); }}) {}

    template <typename Holds>
    bool waitFor(Holds holds) {
        const ULONGLONG end = GetTickCount64() + 5000;
        while (!holds()) {
            if (GetTickCount64() > end || !app.step(10)) {
                return holds();
            }
        }
        return true;
    }
    [[nodiscard]] std::wstring shown() const {
        const auto card = app.card();
        std::wstring result;
        for (const std::wstring& line : card ? card->lines : std::vector<std::wstring>{L"nothing"}) {
            result += (result.empty() ? L"" : L" / ") + line;
        }
        for (const auto& offer : card ? card->offers : std::vector<Card::Offer>{}) {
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
    void snip() {
        Image image(80, 60);
        std::ranges::fill(image.pixels(), std::byte{0xFF});
        app.snipTaken(std::make_shared<const Image>(std::move(image)), {0, 0, 80, 60});
    }

    std::optional<Folder> picked;
    std::vector<std::wstring> opened;
    // Chooses `wanted` in the next menu, if it is there.
    std::optional<std::size_t> choose(const std::vector<MenuLine>& lines) {
        const auto found = std::ranges::find(lines, wanted, &MenuLine::words);
        return found == lines.end() ? std::nullopt : std::optional(static_cast<std::size_t>(found - lines.begin()));
    }
    std::function<void()> whilePicking;
    std::wstring wanted;
    std::vector<bool> inExplorer;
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
        CHECK(tested.waitForCard(L"20 saved to Client work [Stop saving] [Pin] [Draw] [Move]"));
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
        CHECK(later.opened.back().starts_with(L"draw ") && later.opened[1].starts_with(L"pin "));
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
        CHECK(tested.waitForCard(L"Saved to Client work [Stop saving] [Pin] [Draw] [Move]"));
        fs::rename(place.at(L"Client work").path, moved);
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
        later.snip();  // a number that none of the waiting ones has
        CHECK(later.waitFor([&] { return later.app.trayState().waiting == 4; }));
        fs::rename(moved, place.at(L"Client work").path);
        later.app.setAway(true);
        later.app.setAway(false);  // the person comes back, and with them the drive
        CHECK(later.waitFor([&] { return later.app.trayState().waiting == 0; }));
        CHECK(place.count(L"Client work") == 5);
    }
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
    CHECK(tested.waitForCard(L"Saved to Receipts [Stop saving] [Pin] [Draw] [Move]"));
    CHECK(place.count(L"Receipts") == 1);

    tested.picked = place.at(L"Client work");
    tested.app.pressed(Button::Move);
    CHECK(tested.waitFor([&] { return place.count(L"Client work") == 1 && place.count(L"Receipts") == 0; }));
    CHECK(tested.app.saving().chosen() == place.at(L"Receipts"));  // moving one changes nothing else
}

void followsTheSettings() {
    const Place place(L"settings");
    Tested tested(place);
    SettingsStore window(L"Software\\" + place.name());  // stands for the settings window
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
    tested.app.chooseNumber(1);  // nothing is there
    CHECK(!tested.app.saving().chosen());
    tested.app.chooseNumber(3);
    CHECK(tested.app.saving().chosen() == place.at(L"Receipts") && tested.app.trayState().chosenNumber == 3);
    tested.app.chooseNumber(0);
    CHECK(!tested.app.saving().chosen());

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
        CHECK(tested.waitFor([&] { return tested.shown() == L"Copied [Save to Screenshots] [Pin] [Draw]"; }));
        tested.app.pressed(Button::Draw);
        CHECK(tested.opened.back() == L"editor 42");

        // It was never saved, so it goes where Save on the card would put it.
        CHECK(editor.link.send(editor.app, {.what = What::SaveGif, .recording = 42, .file = place.gif("second")}));
        CHECK(tested.waitFor([&] { return editor.heard.size() == 1; }));
        CHECK(editor.heard[0].what == What::GifSaved && editor.heard[0].recording == 42);
        saved = editor.heard[0].saved;
        CHECK(fs::path(saved.place).parent_path() == place.at(L"Screenshots").path && wordsIn(saved.place) == "second");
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
    CHECK(tested.waitForCard(L"Saved to Screenshots [Pin] [Draw] [Move]") && place.count(L"Screenshots") == 1);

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
    CHECK(tested.waitForCard(L"Saved to Screenshots [Pin] [Draw] [Move]") && place.count(L"Screenshots") == 1);
    choose(L"Open folder");
    CHECK(tested.opened.back() == place.at(L"Screenshots").path + L"\\");
    choose(L"Delete");
    CHECK(place.count(L"Screenshots") == 0 && tested.shown() == L"nothing");
    choose(L"Delete");
    tested.snip();
    CHECK(tested.shown().starts_with(L"Copied "));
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

void namesFolders() {
    CHECK(folderName(L"D:\\Client work") == L"Client work" && folderName(L"D:\\Client work\\") == L"Client work");
    CHECK(folderName(L"D:\\") == L"D:\\" && folderName(L"\\\\server\\share") == L"share" && folderName(L"").empty());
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
    waitingSnipsGoElsewhereWhenAsked();
    followsTheSettings();
    savesWhatTheEditorHandsOver();
    saysWhatWentWrongWithAnEditedGif();
    worksWhileAFolderIsChosen();
    looksAfterASavedSnip();
    followsFileExplorer();
    return test::checkResult();
}

#include "Check.h"
#include "core/Settings.h"
#include "core/StartOrder.h"
#include "core/PreviewMenu.h"
#include "core/TrayMenu.h"
#include "core/ViewMenus.h"

#include <string>
#include <utility>
#include <vector>

using namespace snip;
using Do = TrayItem::Do;

namespace {

// "New snip | *Clipboard only, Choose a folder... | Settings, Exit": a star for what is chosen, a
// bar where a line parts the groups.
std::wstring shown(const TrayState& state) {
    std::wstring result;
    for (const TrayItem& item : trayMenu(state)) {
        result += item.startsGroup ? L" | " : result.empty() ? L"" : L", ";
        result += (item.isChosen ? L"*" : L"") + item.words;
    }
    return result;
}

void saysWhereSnipsGo() {
    TrayState state;
    CHECK(shown(state) == L"New snip | *Clipboard only, Choose a folder... | Settings, Exit");
    state.folders = {{1, L"Client work"}, {3, L"R&D"}};
    state.chosen = L"R&D";
    state.chosenNumber = 3;
    CHECK(shown(state) == L"New snip | Clipboard only, Client work, *R&D, Choose a folder... | Settings, Exit");
    CHECK(trayMenu(state)[3].number == 3 && trayMenu(state)[3].what == Do::Folder);
    CHECK(trayTip(state).ends_with(L"\nSaving to R&D"));

    state.chosen = L"Downloads";  // from File Explorer, so it has no number
    state.chosenNumber.reset();
    CHECK(shown(state) ==
          L"New snip | Clipboard only, Client work, R&D, *Downloads, Choose a folder... | Settings, Exit");
    state.other = std::exchange(state.chosen, std::nullopt);  // and back to the clipboard only
    CHECK(shown(state) ==
          L"New snip | *Clipboard only, Client work, R&D, Downloads, Choose a folder... | Settings, Exit");
    CHECK(trayMenu(state)[4].what == Do::Folder && trayMenu(state)[4].number == 0);
}

void looksAfterWhatGoesOn() {
    TrayState state;
    state.waiting = 5;
    CHECK(shown(state).starts_with(L"5 not saved yet | New snip"));
    CHECK(trayTip(state).ends_with(L"\n5 not saved yet"));
    state.recorder = {{.what = Do::Recording, .words = L"Stop", .number = 1},
                      {.what = Do::Recording, .words = L"Cancel", .number = 2}};
    state.waiting = 1;
    CHECK(shown(state).starts_with(L"Stop, Cancel | 1 not saved yet | New snip"));
}

void opensTheRecentOnes() {
    const auto small = std::make_shared<const Image>(4, 3);
    TrayState state;
    state.recent = {{.snip = 12, .words = L"9:15 PM", .picture = small}, {.snip = 3, .words = L"GIF, 9:02 PM", .picture = {}}};
    CHECK(shown(state) == L"New snip | *Clipboard only, Choose a folder... | Recent snips, 9:15 PM, GIF, 9:02 PM, Settings, Exit");
    const auto items = trayMenu(state);
    CHECK(items[3].what == Do::Recent && items[3].number == 0 && !items[3].isInside);
    CHECK(items[4].what == Do::Recent && items[4].number == 12 && items[4].isInside && items[4].picture == small);
    CHECK(items[5].number == 3 && items[5].isInside && !items[6].isInside);
}

void showsItselfWhenNeeded() {
    Settings settings;
    CHECK(showsTrayIcon(settings, {}));
    settings.trayIcon = false;
    TrayState state;
    CHECK(!showsTrayIcon(settings, state));
    state.chosen = L"Client work";
    CHECK(!showsTrayIcon(settings, state));  // the toolbar and the preview say it
    state.waiting = 1;
    CHECK(showsTrayIcon(settings, state));
    state.waiting = 0;
    state.recorder.push_back({.what = Do::Recording, .words = L"Stop"});
    CHECK(showsTrayIcon(settings, state));
}

StartOrder read(const std::vector<std::wstring>& words) {
    return readStartOrder(words);
}

void understandsHowItIsStarted() {
    using As = StartOrder::As;
    CHECK(read({}) == StartOrder{});
    CHECK((read({L"--quiet"}) == StartOrder{.isQuiet = true}));
    CHECK((read({L"--settings"}) == StartOrder{.as = As::Settings}));
    CHECK((read({L"--installed"}) == StartOrder{.isNew = true, .isFromSetup = true}));
    CHECK((read({L"--installed", L"--quiet"}) == StartOrder{.isQuiet = true, .isNew = true, .isFromSetup = true}));
    CHECK((read({L"--updated"}) == StartOrder{.isQuiet = true, .isFromSetup = true}));
    CHECK((read({L"--save-rest"}) == StartOrder{.as = As::SaveRest}));
    CHECK((read({L"--end"}) == StartOrder{.as = As::End}) && (read({L"--clean-up"}) == StartOrder{.as = As::CleanUp}));
    CHECK((read({L"--edit", L"42"}) == StartOrder{.as = As::Editor, .recording = 42}));
    CHECK((read({L"--edit", L"42", L"8", L"12"}) == StartOrder{.as = As::Editor, .recording = 42, .handles = {8, 12}}));
    CHECK((read({L"--edit", L"42", L"8", L"12", L"16", L"20", L"--quiet"}) ==
           StartOrder{.as = As::Editor, .recording = 42, .handles = {8, 12, 16, 20}, .isQuiet = true}));
    for (const auto& wrong : std::vector<std::vector<std::wstring>>{
             {L"--edit"}, {L"--edit", L"0"}, {L"--edit", L"-1"}, {L"--edit", L"4x"}, {L"--edit", L""},
             {L"--edit", std::wstring(40, L'9')}, {L"--unknown"}, {L"C:\\picture.png"}}) {
        CHECK(read(wrong) == StartOrder{});
    }
    // Without its recorded pictures, from the GIF itself
    const StartOrder::Gif gif{.file = L"C:\\Own\\a b.gif", .saved = {L"D:\\Work\\a.gif", 5}};
    CHECK((read({L"--edit", L"42", L"C:\\Own\\a b.gif", L"5", L"D:\\Work\\a.gif"}) ==
           StartOrder{.as = As::Editor, .recording = 42, .gif = gif}));
    CHECK((read({L"--edit", L"42", L"C:\\Own\\a b.gif", L"--quiet"}) ==
           StartOrder{.as = As::Editor, .recording = 42, .gif = {.file = L"C:\\Own\\a b.gif", .saved = {}}, .isQuiet = true}));
    CHECK(wordsFor(42, gif) == L"--edit 42 \"C:\\Own\\a b.gif\" 5 \"D:\\Work\\a.gif\"");
    CHECK(wordsFor(42, {.file = L"C:\\a.gif", .saved = {}}) == L"--edit 42 \"C:\\a.gif\"");
    CHECK((read({L"--edit", L"999999999999999999"}).recording == 999'999'999'999'999'999ull));
    CHECK((read({L"--save-here", L"D:\\Client work"}) == StartOrder{.isQuiet = true, .folder = L"D:\\Client work"}));
    CHECK(read({L"--save-here", L"D:\""}).folder == L"D:\\");  // what becomes of "D:\" on a command line
    const StartOrder::Snip snip{.taken = 77, .file = L"C:\\Own\\a b.png", .saved = {L"D:\\Work\\a.png", 5}};
    CHECK((read({L"--draw", L"77", L"C:\\Own\\a b.png", L"5", L"D:\\Work\\a.png"}) ==
           StartOrder{.as = As::Drawing, .snip = snip}));
    CHECK(wordsFor(snip) == L"--draw 77 \"C:\\Own\\a b.png\" 5 \"D:\\Work\\a.png\"");
    StartOrder::Snip changed = snip;
    changed.isChanged = true;
    CHECK(wordsFor(changed) == wordsFor(snip) + L" --changed");
    CHECK(read({L"--draw", L"77", snip.file, L"5", snip.saved.place, L"--changed"}).snip == changed);
    CHECK(read({L"--draw", L"77", L"a.png"}).snip.saved.place.empty() && read({L"--draw", L"0", L"a.png"}) == StartOrder{});
    for (const auto& [word, to] : {std::pair{L"--share", StartOrder::Give::To::Share}, {L"--print", StartOrder::Give::To::Print},
                                   {L"--open-with", StartOrder::Give::To::OpenWith}}) {
        const StartOrder::Give give{.to = to, .file = L"C:\\Own\\a b.png", .window = 131'402};
        CHECK((read({word, L"C:\\Own\\a b.png", L"131402"}) == StartOrder{.as = As::Give, .give = give}));
        CHECK(wordsFor(give) == std::wstring(word) + L" \"C:\\Own\\a b.png\" 131402");
        CHECK(read({word, L"a.png"}).give.window == 0 && read({word, L"a.png", L"--quiet"}).isQuiet);
        CHECK(read({word}) == StartOrder{} && read({word, L""}) == StartOrder{} && read({word, L"--quiet"}) == StartOrder{.isQuiet = true});
    }
    CHECK(read({L"--save-here"}) == StartOrder{} && read({L"--save-here", L""}) == StartOrder{});
}

void offersWhatCanBeDone() {
    using What = PreviewItem::Do;
    const auto kinds = [](const std::vector<PreviewItem>& items) {
        std::vector<What> result;
        for (const auto& item : items) {
            result.push_back(item.what);
        }
        return result;
    };
    CHECK((kinds(previewMenu(true, true, true)) == std::vector{What::OpenFolder, What::Copy, What::CopyText, What::Delete, What::Settings}));
    CHECK((kinds(previewMenu(true, false, false)) == std::vector{What::Copy, What::Settings}));
    CHECK(kinds(previewMenu(false, false, true)) == std::vector{What::Settings});
    CHECK(previewMenu(true, false, false).back().startsGroup && !previewMenu(false, false, false).back().startsGroup);
}

void saysTheSameWhileAnAreaIsChosen() {
    using ViewDo = ViewItem::Do;
    const TrayState state{.folders = {{1, L"Client work"}, {4, L"Receipts"}}, .chosen = L"Receipts", .chosenNumber = 4};
    const auto items = folderMenu(state, true);
    CHECK(items.size() == 5 && items[0].words == L"Clipboard only\t0" && !items[0].isChosen);
    CHECK(items[1].words == L"Client work\t1" && items[1].startsGroup && !items[1].isChosen);
    CHECK(items[2].what == ViewDo::Folder && items[2].number == 4 && items[2].isChosen && !items[2].startsGroup);
    CHECK(items[3].words == L"Folder open in File Explorer\tE" && items[3].startsGroup && items[4].what == ViewDo::ChooseFolder);
    const auto elsewhere = folderMenu({.folders = {}, .chosen = L"Holiday"}, true);
    CHECK(elsewhere.size() == 4 && elsewhere[1].words == L"Holiday" && elsewhere[1].isChosen && elsewhere[1].number == 0);
    const auto wayBack = folderMenu({.folders = {}, .other = L"Holiday"}, true);
    CHECK(wayBack.size() == 4 && wayBack[0].isChosen && wayBack[1].what == ViewDo::Folder && wayBack[1].words == L"Holiday");
    CHECK(wayBack[1].startsGroup && !wayBack[1].isChosen && wayBack[1].number == 0);
    const auto withoutExplorer = folderMenu({}, false);
    CHECK(withoutExplorer.size() == 2 && withoutExplorer[0].isChosen);
    CHECK(withoutExplorer[1].what == ViewDo::ChooseFolder && withoutExplorer[1].startsGroup && !items[4].startsGroup);
    CHECK(delayMenu(false)[0].words == L"Snip in 3 seconds" && delayMenu(false).back().number == 10);
    CHECK(delayMenu(true)[1].words == L"Choose an area in 5 seconds" && delayMenu(true)[1].number == 5 && delayMenu(true).size() == 3);
    CHECK(toolbarMenu({}).size() == 1 && toolbarMenu({})[0].what == ViewDo::Settings);
    const auto withRecent = toolbarMenu({{.snip = 7, .words = L"9:15 PM", .picture = {}}});
    CHECK(withRecent.size() == 3 && withRecent[0].words == L"Recent snips" && !withRecent[0].isInside);
    CHECK(withRecent[1].what == ViewDo::Recent && withRecent[1].number == 7 && withRecent[1].isInside && !withRecent[2].isInside);
}

}  // namespace

int main() {
    offersWhatCanBeDone();
    saysWhereSnipsGo();
    looksAfterWhatGoesOn();
    opensTheRecentOnes();
    showsItselfWhenNeeded();
    understandsHowItIsStarted();
    saysTheSameWhileAnAreaIsChosen();
    return snip::test::checkResult();
}

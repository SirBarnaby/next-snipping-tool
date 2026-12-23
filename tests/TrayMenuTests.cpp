#include "Check.h"
#include "core/Settings.h"
#include "core/StartOrder.h"
#include "core/TrayMenu.h"

#include <string>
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
    CHECK((read({L"--edit", L"42"}) == StartOrder{.as = As::Editor, .recording = 42}));
    for (const auto& wrong : std::vector<std::vector<std::wstring>>{
             {L"--edit"}, {L"--edit", L"0"}, {L"--edit", L"-1"}, {L"--edit", L"4x"}, {L"--edit", L""},
             {L"--edit", std::wstring(40, L'9')}, {L"--unknown"}, {L"C:\\picture.png"}}) {
        CHECK(read(wrong) == StartOrder{});
    }
    CHECK((read({L"--edit", L"999999999999999999"}).recording == 999'999'999'999'999'999ull));
}

}  // namespace

int main() {
    saysWhereSnipsGo();
    looksAfterWhatGoesOn();
    showsItselfWhenNeeded();
    understandsHowItIsStarted();
    return snip::test::checkResult();
}

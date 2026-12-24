// The real settings window with Windows' own controls, which never reaches the screen here. Its
// registry place is its own and is removed again.

#include "Check.h"
#include "OnWindows.h"
#include "settings/SettingsWindow.h"

#include <winrt/Windows.UI.Xaml.Automation.Peers.h>
#include <winrt/Windows.UI.Xaml.Automation.Provider.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <string>
#include <vector>

using namespace snip;
using namespace snip::controls;

namespace {

struct Tested {
    template <typename Holds>
    bool waitFor(Holds holds) {
        return test::waitFor(holds, [&] { return window.window().step(10); });
    }
    static void press(const xaml::Controls::Button& button) {
        xaml::Automation::Peers::ButtonAutomationPeer(button).Invoke();
    }
    // Those with these words on them, from top to bottom.
    [[nodiscard]] std::vector<xaml::Controls::Button> buttons(Text words) const {
        std::vector<xaml::Controls::Button> found;
        for (const auto& button : window.buttons()) {
            if (winrt::unbox_value<winrt::hstring>(button.Content()) == text(words)) {
                found.push_back(button);
            }
        }
        return found;
    }
    void press(Text words) {
        const auto found = buttons(words);
        CHECK(found.size() == 1);
        press(found.at(0));
        handle();
    }
    void reset() { press(Text::ResetPage); }
    // A press is only carried out once the window handles its messages.
    void handle() {
        for (int i = 0; i < 5; ++i) {
            window.window().step(10);
        }
    }

    test::OwnKey key{L"Window"};
    SettingsStore other{key.name()};  // stands for the app, which has the same settings open
    bool startsAtSignIn = true;
    std::optional<std::wstring> picked;
    std::wstring copied;
    SettingsWindow::Doors::Pressed pressKeys;  // only while the window listens
    Shortcut taken{.key = 'E', .win = true};    // by Windows
    SettingsWindow window{{.pickFolder = [this] { return picked; },
                           .startsAtSignIn = [this] { return startsAtSignIn; },
                           .startAtSignIn = [this](bool on) { startsAtSignIn = on; },
                           .copyDetails = [this](const std::wstring& details) { copied = details; },
                           .listenForKeys = [this](SettingsWindow::Doors::Pressed heard) -> std::shared_ptr<void> {
                               pressKeys = std::move(heard);
                               return {nullptr, [this](void*) { pressKeys = {}; }};
                           },
                           .isFree = [this](const Shortcut& keys) { return keys != taken; },
                           .gifPage = {}},
                          key.name(),
                          {.unseen = true}};
};

void everySwitchDoesWhatItSays(Tested& tested) {
    int count = 0;
    for (std::size_t i = 0; i < SettingsPages; ++i) {
        const auto page = static_cast<SettingsPage>(i);
        tested.window.showPage(page);
        for (const PageRow& row : rowsOf(page)) {
            if (row.kind != PageRow::Kind::Switch) {
                continue;
            }
            const auto toggle = tested.window.switchOf(row.value);
            CHECK(toggle != nullptr);
            const bool atFirst = Settings{}.*row.value;
            for (const bool on : {!atFirst, atFirst}) {
                toggle.IsOn(on);
                CHECK(tested.other.load().*row.value == on);  // stored at once
            }
            ++count;
        }
    }
    CHECK(count == static_cast<int>(settingSwitches().size()) - 1);  // one of them is a choice of two
    CHECK(tested.other.load() == Settings{});
}

void showsWhatOthersChange(Tested& tested) {
    tested.window.showPage(SettingsPage::Panel);
    tested.handle();
    const auto lines = tested.window.switchOf(&Settings::guideLines);
    const auto magnifier = tested.window.switchOf(&Settings::panelMagnifier);
    CHECK(lines.IsOn() && magnifier.IsEnabled());
    Settings after;
    after.guideLines = after.showPanel = false;
    tested.other.save(after, {});
    CHECK(tested.waitFor([&] { return !lines.IsOn(); }));
    CHECK(!tested.window.switchOf(&Settings::showPanel).IsOn());
    CHECK(magnifier.IsOn() && !magnifier.IsEnabled());  // it means nothing while the panel is off
    tested.reset();
    CHECK(tested.window.settings() == Settings{} && lines.IsOn() && magnifier.IsEnabled());
    CHECK(tested.other.load() == Settings{});
}

void changesTheLookInOneClick(Tested& tested) {
    tested.window.showPage(SettingsPage::General);
    const auto looks = tested.window.looks();
    CHECK(looks.size() == 3 && looks[1].IsChecked().Value());
    looks[0].IsChecked(true);
    CHECK(lookOf(tested.other.load()) == Look::LikeWindows);
    CHECK(!tested.window.switchOf(&Settings::gifButton).IsOn());
    tested.window.switchOf(&Settings::delayButton).IsOn(true);
    CHECK(looks[2].IsChecked().Value() && !looks[0].IsChecked().Value());  // that makes it Custom
    looks[1].IsChecked(true);
    CHECK(tested.other.load() == Settings{});
    looks[2].IsChecked(true);  // what was put together before comes back
    const Settings custom = tested.other.load();
    CHECK(custom.delayButton && !custom.gifButton && !custom.showPanel && looks[2].IsChecked().Value());
    looks[1].IsChecked(true);

    const auto start = tested.window.window().root();
    CHECK(start != nullptr && tested.startsAtSignIn);
}

void looksAfterFolders(Tested& tested) {
    tested.window.showPage(SettingsPage::Folders);
    const auto add = [&](const wchar_t* path) {
        tested.picked = path;
        tested.press(Text::AddFolder);
    };
    CHECK(tested.window.lists().empty());
    add(L"C:\\Windows");
    add(L"C:\\Not there");
    add(L"C:\\");
    add(L"C:\\Windows");  // it is there already
    CHECK(tested.other.loadFolders().numbered[0] == L"C:\\Windows" && tested.other.loadFolders().numbered[2] == L"C:\\");
    CHECK(tested.window.lists().size() == 3 && tested.other.loadFolders().numbered[3].empty());

    // The second is removed, and the third keeps its number.
    const auto removes = tested.buttons(Text::RemoveFolder);
    CHECK(removes.size() == 3);
    CHECK(xaml::Automation::AutomationProperties::GetName(removes[1]) == L"Remove Not there");
    Tested::press(removes[1]);
    tested.handle();
    auto folders = tested.other.loadFolders();
    CHECK(folders.numbered[1].empty() && folders.numbered[2] == L"C:\\" && tested.window.lists().size() == 2);

    tested.window.lists()[0].SelectedIndex(2);  // 1 becomes 3, so 3 becomes 1
    tested.handle();
    folders = tested.other.loadFolders();
    CHECK(folders.numbered[2] == L"C:\\Windows" && folders.numbered[0] == L"C:\\");

    tested.window.switchOf(&Settings::keepSnipsForADay).IsOn(false);
    tested.reset();
    CHECK(tested.other.load().keepSnipsForADay && tested.other.loadFolders() == folders);  // never touches folders

    CHECK(tested.buttons(Text::AddFolder).at(0).IsEnabled());
    for (int i = 0; i < 7; ++i) {
        add((L"C:\\Folder " + std::to_wstring(i)).c_str());
    }
    CHECK(!tested.buttons(Text::AddFolder).at(0).IsEnabled());  // there is no tenth number key
    CHECK(std::ranges::none_of(tested.other.loadFolders().numbered, &std::wstring::empty));
    CHECK(tested.other.loadFolders().numbered[1] == L"C:\\Folder 0" && tested.window.lists().size() == 9);
}

void changesShortcuts(Tested& tested) {
    tested.window.showPage(SettingsPage::Shortcuts);
    const auto rows = tested.window.shortcuts();
    CHECK(rows.size() == 4 && !tested.pressKeys);
    const auto& pin = rows.at(1);
    const auto onIt = [&] { return winrt::unbox_value<winrt::hstring>(pin.keys.Content()); };
    const auto pressed = [&](std::optional<Shortcut> keys) {
        tested.pressKeys(keys);
        tested.handle();
    };
    CHECK(onIt() == L"Win+Shift+D" && pin.below.Text().empty());

    Tested::press(pin.keys);
    tested.handle();
    CHECK(tested.pressKeys && onIt() == text(Text::PressNewKeys));
    pressed(std::nullopt);  // Esc
    CHECK(!tested.pressKeys && onIt() == L"Win+Shift+D");

    // It says why some can't be, and waits for others.
    Tested::press(pin.keys);
    tested.handle();
    pressed(Shortcut{.key = 'P', .ctrl = true});
    CHECK(pin.below.Text() == text(Text::KeysTooFew) && tested.pressKeys);
    pressed(tested.taken);
    CHECK(pin.below.Text() == text(Text::KeysTaken) && tested.pressKeys);
    pressed(Settings{}.saveKeys);
    CHECK(pin.below.Text() == text(Text::KeysInUse, {text(Text::SaveLastSnip)}) && tested.pressKeys);
    const Shortcut wanted{.key = 'P', .win = true, .alt = true};
    pressed(wanted);
    CHECK(!tested.pressKeys && pin.below.Text().empty() && onIt() == L"Win+Alt+P");
    CHECK(tested.other.load().pinKeys == wanted);

    // Off, it keeps its keys. Another one may use them meanwhile.
    pin.toggle.IsOn(false);
    CHECK(!tested.other.load().pinKeys.isOn && !pin.keys.IsEnabled() && onIt() == L"Win+Alt+P");
    Tested::press(rows.at(2).keys);
    tested.handle();
    pressed(wanted);
    CHECK(tested.other.load().saveKeys == wanted);
    pin.toggle.IsOn(true);
    CHECK(!pin.toggle.IsOn() && !tested.other.load().pinKeys.isOn);
    CHECK(pin.below.Text() == text(Text::KeysInUse, {text(Text::SaveLastSnip)}));

    tested.reset();
    CHECK(tested.other.load() == Settings{} && pin.toggle.IsOn() && onIt() == L"Win+Shift+D");
    // The app says that another one has them.
    tested.other.noteShortcut(&Settings::pinKeys, false);
    CHECK(tested.waitFor([&] { return pin.below.Text() == text(Text::KeysTaken); }));
    tested.other.noteShortcut(&Settings::pinKeys, true);
    CHECK(tested.waitFor([&] { return pin.below.Text().empty(); }));
    // Another page ends it.
    Tested::press(pin.keys);
    tested.handle();
    CHECK(tested.pressKeys != nullptr);
    tested.window.showPage(SettingsPage::About);
    CHECK(!tested.pressKeys);
}

void theRest(Tested& tested) {
    tested.window.showPage(SettingsPage::Gif);
    tested.window.lists()[0].SelectedIndex(3);
    CHECK(tested.other.load().gifFramesPerSecond == 50);
    tested.reset();
    CHECK(tested.other.load().gifFramesPerSecond == 20 && tested.window.lists()[0].SelectedIndex() == 1);

    tested.window.showPage(SettingsPage::About);
    CHECK(tested.buttons(Text::ResetPage).empty());
    tested.press(Text::CopyDetails);
    std::printf("details for support:\n%ls\n", tested.copied.c_str());
    CHECK(tested.copied.starts_with(std::wstring(text(Text::AppName)) + L" ") && tested.copied.find(L"\\") == std::wstring::npos);
    wchar_t user[256]{};
    DWORD size = 256;
    GetUserNameW(user, &size);
    CHECK(tested.copied.find(user) == std::wstring::npos);
}

}  // namespace

int main() {
    try {
        const Controls controls;
        {
            const auto start = std::chrono::steady_clock::now();
            Tested tested;
            tested.window.window().show();
            tested.handle();
            const std::chrono::duration<double, std::milli> took = std::chrono::steady_clock::now() - start;
            std::printf("window with its first page: %.0f ms\n", took.count());
            everySwitchDoesWhatItSays(tested);
            showsWhatOthersChange(tested);
            changesTheLookInOneClick(tested);
            looksAfterFolders(tested);
            changesShortcuts(tested);
            theRest(tested);
        }  // removes its registry place
        Controls::endProcess(snip::test::checkResult());
    } catch (const winrt::hresult_error& error) {
        std::fprintf(stderr, "0x%08X %ls\n", static_cast<unsigned>(error.code().value), error.message().c_str());
        return 1;
    }
}

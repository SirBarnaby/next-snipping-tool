#pragma once

#include "controls/ControlsWindow.h"
#include "core/Card.h"
#include "core/Settings.h"
#include "settings/PageRows.h"
#include "settings/SettingsStore.h"
#include "ui/Canvas.h"

#include <array>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace snip {

// The settings window, made of Windows' own controls. Every change is stored at once, and the
// app hears of it there. A change made elsewhere shows here at once too.
class SettingsWindow {
public:
    // What it can't do by itself. The program gives the real ones, and a test its own.
    struct Doors {
        std::function<std::optional<std::wstring>()> pickFolder;
        std::function<bool()> startsAtSignIn;
        std::function<void(bool on)> startAtSignIn;
        std::function<void(const std::wstring& details)> copyDetails;
        // The recorder's own page, or nothing for the usual one.
        std::function<controls::xaml::UIElement()> gifPage;
    };

    SettingsWindow(Doors doors, const std::wstring& registry, const controls::ControlsWindow::Options& options);

    [[nodiscard]] controls::ControlsWindow& window() noexcept { return window_; }
    void showPage(SettingsPage page);

    // For tests: the control of each switch on the page that shows.
    [[nodiscard]] controls::xaml::Controls::ToggleSwitch switchOf(bool Settings::* value) const;
    [[nodiscard]] const std::vector<controls::xaml::Controls::RadioButton>& looks() const noexcept { return looks_; }
    [[nodiscard]] const std::vector<controls::xaml::Controls::Button>& buttons() const noexcept { return buttons_; }
    [[nodiscard]] const std::vector<controls::xaml::Controls::ComboBox>& lists() const noexcept { return lists_; }
    [[nodiscard]] const Settings& settings() const noexcept { return settings_; }
    [[nodiscard]] const FolderSettings& folders() const noexcept { return folders_; }

private:
    using Panel = controls::xaml::Controls::StackPanel;

    void change(const std::function<void(Settings&)>& how);
    void changeFolders(const std::function<void(FolderSettings&)>& how);
    void chooseLook(Look look);
    void readAgain();
    void refresh();

    void add(const Panel& page, const PageRow& row);
    void addSwitch(const Panel& page, const PageRow& row);
    void addTwoChoices(const Panel& page, const PageRow& row);
    void addLooks(const Panel& page);
    void addGifRate(const Panel& page, const PageRow& row);
    void addShortcut(const Panel& page, const PageRow& row);
    void addFolders(const Panel& page);
    void addLive(const Panel& page, bool preview);
    [[nodiscard]] static Card sampleCard();
    void addAbout(const Panel& page);
    [[nodiscard]] controls::xaml::Controls::Button addButton(const Panel& page, const std::wstring& words,
                                                             std::function<void()> pressed);
    void listFolders(const Panel& list);

    Doors doors_;
    SettingsStore store_;
    SettingsStore lastCustom_;  // what Custom was, before another look was chosen
    Settings settings_;
    FolderSettings folders_;
    controls::ControlsWindow window_;
    ui::Fonts fonts_;

    controls::xaml::Controls::NavigationView view_{nullptr};
    SettingsPage page_ = SettingsPage::General;
    std::vector<std::function<void()>> refreshers_;  // of the page that shows
    std::vector<std::pair<bool Settings::*, controls::xaml::Controls::ToggleSwitch>> switches_;
    std::vector<controls::xaml::Controls::RadioButton> looks_;
    std::vector<controls::xaml::Controls::Button> buttons_;
    std::vector<controls::xaml::Controls::ComboBox> lists_;
};

// For someone who asks for help: the version, Windows and the screens. No names and no paths.
[[nodiscard]] std::wstring supportDetails();
inline constexpr wchar_t AppVersion[] = L"" SNIP_VERSION;  // from CMakeLists.txt

}  // namespace snip

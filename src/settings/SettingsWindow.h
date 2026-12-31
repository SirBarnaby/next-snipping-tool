#pragma once

#include "controls/ControlsWindow.h"
#include "core/Settings.h"
#include "settings/PageRows.h"
#include "settings/SettingsStore.h"
#include "ui/Canvas.h"

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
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
        // Hears what is pressed, and nobody else does, until what it returns is gone. It tells
        // nothing if the person has changed their mind.
        using Pressed = std::function<void(std::optional<Shortcut> keys)>;
        std::function<std::shared_ptr<void>(Pressed pressed)> listenForKeys;
        std::function<bool(const Shortcut& keys)> isFree;  // whether no other app has them
        // The recorder's own page, or nothing for the usual one.
        std::function<controls::xaml::UIElement()> gifPage;
    };

    SettingsWindow(Doors doors, const std::wstring& registry, const controls::ControlsWindow::Options& options);

    [[nodiscard]] controls::ControlsWindow& window() noexcept { return window_; }
    void showPage(SettingsPage page);

    // For tests: the control of each switch on the page that shows.
    [[nodiscard]] controls::xaml::Controls::ToggleSwitch switchOf(bool Settings::* value) const;
    struct ShortcutRow {
        Shortcut Settings::* which;
        controls::xaml::Controls::ToggleSwitch toggle;
        controls::xaml::Controls::Button keys;
        controls::xaml::Controls::TextBlock below;
    };
    [[nodiscard]] const std::vector<ShortcutRow>& shortcuts() const noexcept { return shortcuts_; }
    [[nodiscard]] const std::vector<controls::xaml::Controls::RadioButton>& looks() const noexcept { return looks_; }
    [[nodiscard]] const std::vector<controls::xaml::Controls::Button>& buttons() const noexcept { return buttons_; }
    [[nodiscard]] const std::vector<controls::xaml::Controls::ComboBox>& lists() const noexcept { return lists_; }
    // The last one that was shown
    [[nodiscard]] const controls::xaml::FrameworkElement& example() const noexcept { return example_; }
    [[nodiscard]] const Settings& settings() const noexcept { return settings_; }
    [[nodiscard]] const FolderSettings& folders() const noexcept { return folders_; }

private:
    using Panel = controls::xaml::Controls::StackPanel;

    void change(const std::function<void(Settings&)>& how);
    void changeFolders(const std::function<void(FolderSettings&)>& how);
    void chooseLook(Look look);
    void readAgain();
    void refresh();
    void colorIcons() const;

    [[nodiscard]] static controls::xaml::UIElement pageOf(const Panel& head, const Panel& content);
    void add(const Panel& page, const PageRow& row);
    void addSwitch(const Panel& page, const PageRow& row);
    void addTwoChoices(const Panel& page, const PageRow& row);
    void addLooks(const Panel& page);
    void addNumbers(const Panel& page, const PageRow& row, int Settings::* value, std::span<const int> allowed);
    void addChoice(const Panel& page, const PageRow& row, int Settings::* value, std::span<const int> allowed,
                   const std::vector<std::wstring>& names);
    void addShortcut(const Panel& page, const PageRow& row);
    void refreshShortcut(const ShortcutRow& row, std::optional<Text> help) const;
    void switchShortcut(Shortcut Settings::* which, bool on);
    void chooseKeys(Shortcut Settings::* which);
    void stopChoosing();
    void keysPressed(const std::optional<Shortcut>& keys);
    [[nodiscard]] std::optional<std::wstring> whyNot(Shortcut Settings::* which, const Shortcut& keys) const;
    void addFolders(const Panel& page);
    void addLive(const Panel& page, bool preview);
    void addAbout(const Panel& page);
    [[nodiscard]] controls::xaml::Controls::Button addButton(const Panel& page, Text words,
                                                             std::function<void()> pressed);
    void listFolders(const Panel& list);

    Doors doors_;
    SettingsStore store_;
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
    std::vector<ShortcutRow> shortcuts_;
    controls::xaml::FrameworkElement example_{nullptr};
    Shortcut Settings::* problemWith_ = nullptr;  // and why, until something else is tried
    std::wstring problem_;
    Shortcut Settings::* choosing_ = nullptr;  // waits for its new keys
    std::shared_ptr<void> listener_;           // only as long
};

// For someone who asks for help: the version, Windows and the screens. No names and no paths.
[[nodiscard]] std::wstring supportDetails();
inline constexpr wchar_t AppVersion[] = L"" SNIP_VERSION;  // from CMakeLists.txt

}  // namespace snip

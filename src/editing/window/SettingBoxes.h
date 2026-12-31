#pragma once

#include "controls/ControlsWindow.h"
#include "editing/Settings.h"
#include "editing/window/Markup.h"
#include "editing/window/Xaml.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

namespace snip::editing {

// Everything with a number or a choice, beside the picture and above it: boxes to type in, sliders and lists.
class SettingBoxes {
public:
    // A part of the panel that can be closed, by the name that it has in the markup.
    struct Group {
        const wchar_t* name = nullptr;
        Text title{};
    };
    struct Parts {
        std::span<const SettingPart> settings;
        std::span<const Group> groups;
        std::span<const wchar_t* const> otherRows;  // of the panel, that have more than one box, or none
    };
    struct Doors {
        Change change;
        std::function<void()> leave;               // gives the keys back to the picture
        std::function<void(Setting)> typing = {};  // somebody is about to
        std::function<void()> folded = {};         // a group was opened or closed
    };

    // Works on the parts of the window that have these names, see Markup.h.
    SettingBoxes(const xaml::FrameworkElement& content, const controls::ControlsWindow& window, Settings& model, const Parts& parts, Doors doors);
    virtual ~SettingBoxes() = default;
    SettingBoxes(const SettingBoxes&) = delete;
    SettingBoxes& operator=(const SettingBoxes&) = delete;

    // Shows what the model says now.
    virtual void refresh();
    // What was typed but not confirmed counts too.
    void settle();
    void focus(Setting setting);
    // A key for a box, before it gets the key itself. Says whether it was used.
    bool press(Setting setting, winrt::Windows::System::VirtualKey key);
    // How large Windows shows text, in percent.
    virtual void fit(int textPercent);
    // How wide the settings beside the picture are then.
    [[nodiscard]] static double panelWidthFor(int textPercent) noexcept;

    void open(const Group& group, bool isOpen) const;
    [[nodiscard]] bool isOpen(const Group& group) const;

protected:
    // One step up or down, from what is typed now.
    void nudge(Setting setting, bool isUp);
    [[nodiscard]] const xaml::FrameworkElement& content() const noexcept { return content_; }
    [[nodiscard]] const controls::ControlsWindow& window() const noexcept { return window_; }

private:
    struct Row {
        const SettingPart* part = nullptr;
        xaml::Controls::TextBox box{nullptr};
        xaml::Controls::Slider slider{nullptr};
        xaml::Controls::ComboBox list{nullptr};
        winrt::hstring shown;  // in the box, unless somebody has typed something else
    };

    void bindBox(Setting setting, const xaml::Controls::TextBox& box);
    void bindSlider(const SettingPart& part, const xaml::Controls::Slider& slider);
    void bindList(Setting setting, const xaml::Controls::ComboBox& list);
    void bindGroups();

    [[nodiscard]] Row& rowOf(Setting setting) noexcept;
    void show(Row& row);
    void set(Setting setting, std::int32_t value);
    void take(Row& row);
    void openUsual(Setting setting);

    xaml::FrameworkElement content_;
    const controls::ControlsWindow& window_;
    Settings& model_;
    Parts parts_;
    Doors doors_;
    std::vector<Row> rows_;
    xaml::Controls::MenuFlyout usual_{nullptr};  // open now, or the last one that was
    bool isShowing_ = false;                     // so what a control says about it is no news
};

}  // namespace snip::editing

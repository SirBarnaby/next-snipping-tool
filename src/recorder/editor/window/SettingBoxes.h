#pragma once

#include "controls/ControlsWindow.h"
#include "recorder/editor/EditorModel.h"
#include "recorder/editor/window/Markup.h"
#include "recorder/editor/window/Xaml.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace snip::recorder::editor {

// Everything with a number or a choice, beside the picture and above it: boxes to type in, sliders and lists.
class SettingBoxes {
public:
    // Works on the parts of the window named in Markup.h. `leave` gives the keys back to the picture.
    SettingBoxes(const xaml::FrameworkElement& content, const controls::ControlsWindow& window, EditorModel& model, Change change,
                 std::function<void()> leave);
    SettingBoxes(const SettingBoxes&) = delete;
    SettingBoxes& operator=(const SettingBoxes&) = delete;

    // Shows what the model says now.
    void refresh();
    // What was typed but not confirmed counts too.
    void settle();
    void focus(Setting setting);
    // A key for a box, before it gets the key itself. Says whether it was used.
    bool press(Setting setting, winrt::Windows::System::VirtualKey key);
    // How large Windows shows text, in percent.
    void fit(int textPercent);
    // How wide the settings beside the picture are then.
    [[nodiscard]] static double panelWidthFor(int textPercent) noexcept;

private:
    struct Row {
        const SettingPart* part = nullptr;
        xaml::Controls::TextBox box{nullptr};
        xaml::Controls::Slider slider{nullptr};
        xaml::Controls::ComboBox list{nullptr};
        winrt::hstring shown;  // in the box, unless somebody has typed something else
    };

    void bindBox(Setting setting, const xaml::Controls::TextBox& box);
    void bindSlider(Setting setting, const xaml::Controls::Slider& slider);
    void bindList(Setting setting, const xaml::Controls::ComboBox& list);
    void bindGroups();
    void bindSteps();
    void name(const xaml::FrameworkElement& control, const std::wstring& words) const;

    [[nodiscard]] Row& rowOf(Setting setting) noexcept;
    void show(Row& row);
    void set(Setting setting, std::int32_t value);
    void nudge(Setting setting, bool isUp);
    void take(Row& row);
    void openUsual(Setting setting);

    xaml::FrameworkElement content_;
    const controls::ControlsWindow& window_;
    EditorModel& model_;
    Change change_;
    std::function<void()> leave_;
    std::vector<Row> rows_;
    xaml::Controls::MenuFlyout usual_{nullptr};  // open now, or the last one that was
    bool isShowing_ = false;                     // so what a control says about it is no news
};

}  // namespace snip::recorder::editor

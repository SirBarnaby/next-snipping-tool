#pragma once

#include "controls/ControlsWindow.h"
#include "recorder/editor/EditorModel.h"
#include "recorder/editor/window/PictureView.h"
#include "recorder/editor/window/Xaml.h"

#include <functional>
#include <optional>
#include <string>

namespace snip::recorder::editor {

// The tools beside the picture, and the row above it with what belongs to the one that is chosen. Its boxes for
// numbers are among the SettingBoxes.
class ToolOptions {
public:
    // Works on the parts of the window named in Markup.h. `leave` gives the keys back to the picture.
    ToolOptions(const xaml::FrameworkElement& content, const controls::ControlsWindow& window, EditorModel& model, PictureView& picture,
                Change change, std::function<void()> leave);
    ToolOptions(const ToolOptions&) = delete;
    ToolOptions& operator=(const ToolOptions&) = delete;

    void choose(Tool tool);
    // Shows what the model says now.
    void refresh();
    // The same for the size at which the picture shows.
    void showZoom();
    // A color that was typed but not confirmed counts too.
    void settle();
    // How large Windows shows text, in percent.
    void fit(int textPercent);

private:
    void bindTools();
    void bindZoom();
    void bindColor();
    void showTool();
    void openZooms(const xaml::FrameworkElement& at);
    [[nodiscard]] std::wstring helpWords() const;

    xaml::FrameworkElement content_;
    const controls::ControlsWindow& window_;
    EditorModel& model_;
    PictureView& picture_;
    Change change_;
    std::function<void()> leave_;
    xaml::Controls::TextBox color_;
    winrt::hstring colorShown_;
    std::optional<Tool> shown_;
    xaml::Controls::MenuFlyout zooms_{nullptr};  // open now, or the last one that was
};

}  // namespace snip::recorder::editor

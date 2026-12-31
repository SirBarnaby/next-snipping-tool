#pragma once

#include "controls/ControlsWindow.h"
#include "recorder/editor/EditorModel.h"
#include "recorder/editor/window/ColorBox.h"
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
    struct Doors {
        Change change;
        std::function<void()> settle;  // what was begun counts, before another tool is chosen
        std::function<void()> leave;   // gives the keys back to the picture
    };

    // Works on the parts of the window named in Markup.h.
    ToolOptions(const xaml::FrameworkElement& content, const controls::ControlsWindow& window, EditorModel& model, PictureView& picture,
                const Doors& doors);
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
    void fit(int textPercent) const;
    // As many groups beside each other as there is room for, and the others below them.
    void standIn(double room) const;
    // Another number when others show.
    [[nodiscard]] std::size_t groups() const noexcept { return groups_; }

    [[nodiscard]] ColorBox& color() noexcept { return color_; }

private:
    void bindTools();
    void bindZoom();
    void showTool(Tool tool);
    void openZooms(const xaml::FrameworkElement& at);
    [[nodiscard]] std::wstring helpWords() const;

    xaml::FrameworkElement content_;
    const controls::ControlsWindow& window_;
    EditorModel& model_;
    PictureView& picture_;
    Doors doors_;
    ColorBox color_;
    ColorBox ground_;
    std::optional<Tool> shown_;
    std::size_t groups_ = 0;
    xaml::Controls::MenuFlyout zooms_{nullptr};  // open now, or the last one that was
};

}  // namespace snip::recorder::editor

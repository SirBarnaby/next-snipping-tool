#pragma once

#include "editing/window/SettingBoxes.h"
#include "editing/window/ToolOptions.h"
#include "recorder/editor/EditorModel.h"
#include "recorder/editor/window/Xaml.h"

namespace snip::recorder::editor {

// What belongs to the tools that only a GIF has.
class GifOptions final : public editing::ToolOptions {
public:
    GifOptions(const xaml::FrameworkElement& content, const controls::ControlsWindow& window, EditorModel& model, editing::PictureRoom& picture,
               Doors doors);
    void fit(int textPercent) const override;

private:
    void showOthers() override;
    [[nodiscard]] bool showsColor() const override;

    const EditorModel& model_;
};

// The panel: when each frame shows, how large the GIF is, and its colors.
class GifBoxes final : public editing::SettingBoxes {
public:
    GifBoxes(const xaml::FrameworkElement& content, const controls::ControlsWindow& window, EditorModel& model, const Change& change,
             std::function<void()> leave);
    void refresh() override;
    void fit(int textPercent) override;

private:
    const EditorModel& model_;
};

}  // namespace snip::recorder::editor

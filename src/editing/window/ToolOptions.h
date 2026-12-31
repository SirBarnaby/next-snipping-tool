#pragma once

#include "controls/ControlsWindow.h"
#include "editing/Model.h"
#include "editing/window/ColorBox.h"
#include "editing/window/Markup.h"
#include "editing/window/PictureRoom.h"
#include "editing/window/Xaml.h"

#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>

namespace snip::editing {

// The tools beside the picture, and the row above it with what belongs to the one that is chosen. Its boxes for
// numbers are among the SettingBoxes. Each editor adds what only its own tools have.
class ToolOptions {
public:
    struct Doors {
        Change change;
        std::function<void()> settle;  // what was begun counts, before another tool is chosen
        std::function<void()> leave;   // gives the keys back to the picture
    };

    // Works on the parts of the window named in Markup.h.
    ToolOptions(const xaml::FrameworkElement& content, const controls::ControlsWindow& window, Model& model, PictureRoom& picture,
                std::span<const ToolPart> tools, Doors doors);
    virtual ~ToolOptions() = default;
    ToolOptions(const ToolOptions&) = delete;
    ToolOptions& operator=(const ToolOptions&) = delete;

    void choose(Tool tool);
    // Shows what the model says now.
    virtual void refresh();
    // The same for the size at which the picture shows.
    void showZoom();
    // A color that was typed but not confirmed counts too.
    virtual void settle();
    // How large Windows shows text, in percent.
    virtual void fit(int textPercent) const;
    // As many groups beside each other as there is room for, and the others below them. With `isFolded` those are
    // left out.
    void standIn(double room, bool isFolded = false);
    // Another number when others show.
    [[nodiscard]] std::size_t groups() const noexcept { return groups_; }

    [[nodiscard]] ColorBox& color() noexcept { return color_; }

protected:
    // Where it stands is up to standIn(), and whether it has room.
    void show(const wchar_t* group, bool shows);
    [[nodiscard]] const xaml::FrameworkElement& content() const noexcept { return content_; }
    [[nodiscard]] virtual Text help() const;
    // What stands before all of them.
    [[nodiscard]] virtual std::wstring title(Tool tool) const { return model_.look(tool).words; }

private:
    virtual void showOthers() {}  // groups that only this editor has
    [[nodiscard]] virtual bool showsColor() const { return model_.isOn(Setting::Color); }

    void bindTools();
    void bindZoom();
    void openZooms(const xaml::FrameworkElement& at);

    xaml::FrameworkElement content_;
    const controls::ControlsWindow& window_;
    Model& model_;
    PictureRoom& picture_;
    std::span<const ToolPart> tools_;
    Doors doors_;
    ColorBox color_;
    ColorBox ground_;
    std::optional<Tool> shown_;
    std::map<std::wstring, bool, std::less<>> wanted_;  // the groups by their names, and whether they are about what is in hand
    std::size_t groups_ = 0;
    xaml::Controls::MenuFlyout zooms_{nullptr};  // open now, or the last one that was
};

}  // namespace snip::editing

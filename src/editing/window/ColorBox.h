#pragma once

#include "controls/ControlsWindow.h"
#include "editing/Settings.h"
#include "editing/window/Xaml.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace snip::editing {

// A color above the picture: a button that offers the usual ones, and a box to type any other. That box is among
// the usual ones if the row has no place for it. The row can have the most usual ones too, each with one click.
class ColorBox {
public:
    struct Doors {
        Change change;
        std::function<void()> leave;  // gives the keys back to the picture
        std::function<void()> pick;   // from the picture. Null if this one can't be
    };

    // Works on the parts of the window that have this name, see Markup.h.
    ColorBox(const xaml::FrameworkElement& content, const controls::ControlsWindow& window, Settings& model, Setting setting, const std::wstring& name,
             Doors doors);
    ColorBox(const ColorBox&) = delete;
    ColorBox& operator=(const ColorBox&) = delete;

    // Shows what the model says now.
    void refresh();
    // A color that was typed but not confirmed counts too.
    void settle();
    // How large Windows shows text, in percent.
    void fit(int textPercent) const;

    // The usual ones, for tests.
    void open();
    [[nodiscard]] const xaml::Controls::Flyout& choices() const noexcept { return choices_; }
    [[nodiscard]] const xaml::Controls::Panel& row() const noexcept { return row_; }

private:
    struct Patch {
        std::int32_t color = 0;
        xaml::Controls::Primitives::ToggleButton button;
        xaml::Controls::Border frame;  // around it
    };

    void paint(Patch& patch, std::int32_t color) const;
    void bindBox(const xaml::Controls::TextBox& box);
    void makeRow();
    void showRow(std::optional<std::int32_t> value);
    void set(std::int32_t color);
    [[nodiscard]] xaml::Controls::Button choice(const std::wstring& name, const xaml::UIElement& look, std::function<void()> act) const;
    [[nodiscard]] xaml::UIElement usualOnes();

    const controls::ControlsWindow& window_;
    Settings& model_;
    Setting setting_;
    Doors doors_;
    xaml::Style style_;  // of a button without anything around it
    xaml::Style boxStyle_;
    xaml::Controls::Button button_;
    // Null where the row doesn't have it, and the box also until the usual ones have been offered.
    xaml::Controls::Border shown_;
    xaml::UIElement none_;  // the line through one that isn't there
    xaml::Controls::TextBlock written_;
    xaml::Controls::TextBox box_;
    xaml::FrameworkElement place_{nullptr};  // of the box, as wide as it
    xaml::Controls::Panel row_;
    std::vector<Patch> patches_;  // the last one is for a color that isn't among them
    winrt::hstring words_;  // in the box, unless somebody has typed something else
    xaml::Controls::Flyout choices_{nullptr};  // open now, or the last one that was
};

}  // namespace snip::editing

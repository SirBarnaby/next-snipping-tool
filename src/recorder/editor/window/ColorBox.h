#pragma once

#include "controls/ControlsWindow.h"
#include "recorder/editor/EditorModel.h"
#include "recorder/editor/window/Xaml.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>

namespace snip::recorder::editor {

// A color above the picture: a button that offers the usual ones, and a box to type any other.
class ColorBox {
public:
    struct Doors {
        Change change;
        std::function<void()> leave;  // gives the keys back to the picture
        std::function<void()> pick;   // from the picture. Null if this one can't be
    };

    // Works on the parts of the window that have this name, see Markup.cpp.
    ColorBox(const xaml::FrameworkElement& content, const controls::ControlsWindow& window, EditorModel& model, Setting setting, const std::wstring& name,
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

private:
    void set(std::int32_t color);
    [[nodiscard]] xaml::Controls::Button choice(const std::wstring& name, const xaml::UIElement& look, std::function<void()> act) const;
    [[nodiscard]] xaml::UIElement usualOnes();

    const controls::ControlsWindow& window_;
    EditorModel& model_;
    Setting setting_;
    Doors doors_;
    xaml::Style style_;  // of a button without anything around it
    xaml::Controls::Button button_;
    xaml::Controls::Border shown_;
    xaml::UIElement none_;  // the line through one that isn't there
    xaml::Controls::TextBox box_;
    xaml::FrameworkElement place_{nullptr};  // of the box, as wide as it
    winrt::hstring words_;  // in the box, unless somebody has typed something else
    xaml::Controls::Flyout choices_{nullptr};  // open now, or the last one that was
};

}  // namespace snip::recorder::editor

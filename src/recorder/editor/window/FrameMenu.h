#pragma once

#include "recorder/editor/EditorModel.h"
#include "recorder/editor/window/Xaml.h"

#include <functional>

namespace snip::recorder::editor {

// What there is to do with the chosen frames, with the right mouse button on one of them or on the picture.
class FrameMenu {
public:
    // Inside the window if that is unseen, since it has a window of its own otherwise.
    FrameMenu(EditorModel& model, bool isInside, Change change, std::function<void(Command)> run);
    FrameMenu(const FrameMenu&) = delete;
    FrameMenu& operator=(const FrameMenu&) = delete;

    // `at` is a place on that element.
    void open(const xaml::UIElement& on, winrt::Windows::Foundation::Point at);

    // For tests: the one that is open, or was last.
    [[nodiscard]] const xaml::Controls::MenuFlyout& menu() const noexcept { return menu_; }

private:
    void add(Command command);
    void addTimes();

    EditorModel& model_;
    bool isInside_;
    Change change_;
    std::function<void(Command)> run_;
    xaml::Controls::MenuFlyout menu_{nullptr};
};

}  // namespace snip::recorder::editor

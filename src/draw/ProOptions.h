#pragma once

#include "draw/DrawModel.h"
#include "editing/window/ColorBox.h"
#include "editing/window/ToolOptions.h"

#include <string>

namespace snip::draw {

// The second row in Pro mode: what belongs to the tool in hand or to the marks that are chosen, and to the picture
// itself if there is nothing else.
class ProOptions final : public editing::ToolOptions {
public:
    ProOptions(const editing::xaml::FrameworkElement& content, const controls::ControlsWindow& window, DrawModel& model, editing::PictureRoom& picture, Doors doors);

    void refresh() override;
    void settle() override;
    void fit(int textPercent) const override;

private:
    [[nodiscard]] Text help() const override;
    [[nodiscard]] std::wstring title(Tool tool) const override;
    void showOthers() override;
    [[nodiscard]] bool isAboutPicture() const;

    const DrawModel& model_;
    editing::ColorBox borderColor_;
};

}  // namespace snip::draw

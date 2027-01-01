#include "draw/ProOptions.h"

#include "draw/ProMarkup.h"
#include "text/Text.h"

#include <utility>

namespace snip::draw {

ProOptions::ProOptions(const editing::xaml::FrameworkElement& content, const controls::ControlsWindow& window, DrawModel& model, editing::PictureRoom& picture,
                       Doors doors)
    : ToolOptions(content, window, model, picture, toolParts(), doors),
      model_(model),
      borderColor_(content, window, model, Setting::BorderColor, L"BorderColor", {.change = doors.change, .leave = doors.leave, .pick = nullptr}) {}

void ProOptions::refresh() {
    ToolOptions::refresh();
    borderColor_.refresh();
}

void ProOptions::settle() {
    ToolOptions::settle();
    borderColor_.settle();
}

void ProOptions::fit(int textPercent) const {
    ToolOptions::fit(textPercent);
    borderColor_.fit(textPercent);
}

bool ProOptions::isAboutPicture() const { return model_.tool() == Tool::Select && !model_.shownTool() && model_.hand().chosen().empty(); }

void ProOptions::showOthers() {
    const bool isPicture = isAboutPicture();
    show(L"PictureOptions", isPicture);
    show(L"BorderOptions", isPicture);
    show(L"BorderColorOptions", isPicture && model_.isOn(Setting::BorderColor));
    show(L"RotateOptions", isPicture);
    show(L"PlaceOptions", model_.isOn(Setting::MarkLeft));
    show(L"SizeOptions", model_.isOn(Setting::MarkWidth));
    show(L"MarkCommands", !model_.hand().chosen().empty());
}

std::wstring ProOptions::title(Tool tool) const {
    if (isAboutPicture()) {
        return std::wstring(text(Text::PictureGroup));
    }
    // Of several kinds there is no name for all of them.
    return tool == Tool::Select ? text(Text::ChosenMarks, {std::to_wstring(model_.hand().chosen().size())}) : ToolOptions::title(tool);
}

Text ProOptions::help() const {
    return model_.tool() == Tool::Select && !model_.hand().chosen().empty() ? ToolOptions::help() : draw::helpOf(model_.tool());
}

}  // namespace snip::draw

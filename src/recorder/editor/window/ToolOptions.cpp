#include "recorder/editor/window/ToolOptions.h"

#include "recorder/editor/EditorKeys.h"
#include "recorder/editor/EditorWords.h"
#include "recorder/editor/window/Dense.h"
#include "recorder/editor/window/Icons.h"
#include "recorder/editor/window/Markup.h"
#include "text/Text.h"

#include <limits>
#include <tuple>
#include <utility>

namespace snip::recorder::editor {

ToolOptions::ToolOptions(const xaml::FrameworkElement& content, const controls::ControlsWindow& window, EditorModel& model, PictureView& picture,
                         const Doors& doors)
    : content_(content),
      window_(window),
      model_(model),
      picture_(picture),
      doors_(doors),
      color_(content, window, model, Setting::Color, L"Color", {.change = doors.change, .leave = doors.leave, .pick = [this] { choose(Tool::PickColor); }}),
      ground_(content, window, model, Setting::Ground, L"Fill", {.change = doors.change, .leave = doors.leave, .pick = nullptr}) {
    bindTools();
    bindZoom();
}

void ToolOptions::bindTools() {
    for (const auto& [tool, name] : toolParts()) {
        const auto button = part<xaml::Controls::Primitives::ToggleButton>(content_, name);
        const std::wstring words = model_.look(tool).name;
        const std::wstring keys = keyWords(tool);
        AutomationProperties::SetName(button, words);
        AutomationProperties::SetAcceleratorKey(button, keys);
        window_.setTip(button, tipWords(words, keys));
        button.Click([this, which = tool](const auto&, const auto&) { choose(which); });
    }
}

void ToolOptions::bindZoom() {
    const auto bind = [this](const wchar_t* name, const std::wstring& words, const std::wstring& key, auto act) {
        const auto button = part<xaml::Controls::Button>(content_, name);
        AutomationProperties::SetName(button, words);
        window_.setTip(button, tipWords(words, key.empty() ? key : text(Text::CtrlKey, {key})));
        button.Click([act](const auto&, const auto&) { act(); });
    };
    part<xaml::Controls::TextBlock>(content_, L"ZoomFitWords").Text(text(Text::ZoomFit));
    part<xaml::Controls::TextBlock>(content_, L"ZoomRealWords").Text(text(Text::PercentValue, {L"100"}));
    bind(L"ZoomFit", std::wstring(text(Text::ZoomFitName)), L"0", [this] { picture_.zoomTo(Zoom::Fit); });
    bind(L"ZoomReal", std::wstring(text(Text::ActualSize)), L"1", [this] { picture_.zoomTo(100); });
    bind(L"ZoomIn", std::wstring(text(Text::ZoomIn)), L"+", [this] { picture_.zoomBy(true); });
    bind(L"ZoomOut", std::wstring(text(Text::ZoomOut)), L"-", [this] { picture_.zoomBy(false); });
    const auto percent = part<xaml::Controls::Button>(content_, L"ZoomPercent");
    percent.Click([this, percent](const auto&, const auto&) { openZooms(percent); });
}

void ToolOptions::choose(Tool tool) {
    doors_.settle();
    doors_.change([&] { model_.choose(tool); });
}

void ToolOptions::settle() {
    color_.settle();
    ground_.settle();
}

// ---- What shows ----

void ToolOptions::refresh() {
    const Tool tool = model_.tool();
    for (const auto& [each, name] : toolParts()) {
        const CommandLook look = model_.look(each);
        const auto button = part<xaml::Controls::Primitives::ToggleButton>(content_, name);
        button.IsChecked(look.isChecked);
        button.IsEnabled(look.isOn);
    }
    // Of a mark that is chosen, the one that made it.
    if (const Tool shown = model_.marks().shownTool().value_or(tool); shown_ != shown) {
        showTool(shown);
    }
    groups_ = 0;
    const auto show = [this](const wchar_t* group, bool shows) {
        part<xaml::UIElement>(content_, group).Visibility(visibleIf(shows));
        groups_ = groups_ * 2 + (shows ? 1 : 0);
    };
    show(L"ZoomOptions", tool == Tool::Zoom || tool == Tool::Hand);
    for (const wchar_t* const group : {L"CropPlaceOptions", L"CropSizeOptions", L"CropOptions"}) {
        show(group, tool == Tool::Crop);
    }
    show(L"BrushOptions", tool == Tool::Freeze);
    show(L"KeptOptions", tool == Tool::Freeze && model_.isOn(Setting::KeptPicture));
    show(L"ColorOptions", tool == Tool::Fill || tool == Tool::PickColor || model_.marks().isOn(Setting::Color));
    show(L"GroundOptions", model_.isOn(Setting::Ground));
    show(L"ThicknessOptions", model_.isOn(Setting::Thickness));
    show(L"TextSizeOptions", model_.isOn(Setting::TextSize));
    show(L"OpacityOptions", model_.isOn(Setting::Opacity));
    show(L"CornerOptions", model_.isOn(Setting::Corner));
    show(L"ChosenOptions", model_.look(Command::OnlyChosen).isOn);
    part<xaml::Controls::TextBlock>(content_, L"ToolHelp").Text(helpWords());
    color_.refresh();
    ground_.refresh();
}

void ToolOptions::showTool(Tool tool) {
    shown_ = tool;
    part<xaml::Controls::ContentControl>(content_, L"ToolIcon").Content(elementOf(iconOf(tool)));
    part<xaml::Controls::TextBlock>(content_, L"ToolWords").Text(model_.look(tool).words);
}

std::wstring ToolOptions::helpWords() const {
    const auto words = [](Text what) { return std::wstring(text(what)); };
    switch (model_.tool()) {
        case Tool::Select: return words(model_.marks().hasChosen() ? Text::ChosenHelp : Text::SelectHelp);
        case Tool::Hand: return words(Text::HandHelp);
        case Tool::Zoom: return words(Text::ZoomHelp);
        case Tool::PickColor: return words(Text::PickColorHelp);
        case Tool::Freeze: return words(Text::FreezeHelp);
        case Tool::Blur:
        case Tool::Fill: return words(Text::HideHelp);
        case Tool::Words: return words(Text::TextHelp);
        case Tool::Pen:
        case Tool::Highlighter: return words(Text::PenHelp);
        case Tool::Line:
        case Tool::Arrow: return words(Text::LineHelp);
        case Tool::Box:
        case Tool::Ellipse: return words(Text::BoxHelp);
        case Tool::Step: return words(Text::NumbersHelp);
        case Tool::Crop: break;
    }
    return words(Text::CropHelp);
}

void ToolOptions::showZoom() {
    const std::wstring percent = std::to_wstring(picture_.percent());
    const auto button = part<xaml::Controls::Button>(content_, L"ZoomPercent");
    const std::wstring name = text(Text::ZoomValueName, {percent});
    if (AutomationProperties::GetName(button) != name) {
        button.Content(winrt::box_value(winrt::hstring(text(Text::PercentValue, {percent}))));
        AutomationProperties::SetName(button, name);
        window_.setTip(button, name);
    }
}

void ToolOptions::openZooms(const xaml::FrameworkElement& at) {
    zooms_ = xaml::Controls::MenuFlyout();
    zooms_.ShouldConstrainToRootBounds(window_.isUnseen());  // otherwise it has a window of its own
    zooms_.Placement(xaml::Controls::Primitives::FlyoutPlacementMode::TopEdgeAlignedRight);
    const auto add = [this](const std::wstring& words, std::uint32_t percent) {
        const xaml::Controls::ToggleMenuFlyoutItem item;
        item.Text(words);
        item.IsChecked(picture_.zoom().percent == percent);
        item.Click([this, percent](const auto&, const auto&) { picture_.zoomTo(percent); });
        makeDense(item);
        zooms_.Items().Append(item);
    };
    add(std::wstring(text(Text::ZoomFit)), Zoom::Fit);
    for (const std::uint32_t percent : Zoom::Steps) {
        add(text(Text::PercentValue, {std::to_wstring(percent)}), percent);
    }
    zooms_.ShowAt(at);
}

void ToolOptions::fit(int textPercent) const {
    color_.fit(textPercent);
    ground_.fit(textPercent);
    fitWords(part<xaml::Controls::CheckBox>(content_, L"OnlyChosen"), textPercent);
}

// By their margins, since a part that was taken out and put back somewhere else would lose the keys.
void ToolOptions::standIn(double room) const {
    constexpr float Unlimited = std::numeric_limits<float>::infinity();
    constexpr double Between = 10;
    constexpr double AboveRow = 4;
    constexpr double AroundRows = 3;
    const auto all = part<xaml::Controls::Grid>(content_, L"Options");
    const int last = static_cast<int>(all.RowDefinitions().Size()) - 1;
    int row = 0;
    double right = 0;
    for (const auto& child : all.Children()) {
        const auto group = child.as<xaml::FrameworkElement>();
        if (group.Visibility() == xaml::Visibility::Collapsed) {
            continue;
        }
        group.Margin({});
        group.Measure({Unlimited, Unlimited});
        const double width = group.DesiredSize().Width;
        const bool startsRow = right > 0 && right + Between + width > room && row < last;
        row += startsRow ? 1 : 0;
        double left = right > 0 && !startsRow ? right + Between : 0;
        // What divides it from the group before it has nothing to divide at the start of a row.
        if (const auto parts = group.try_as<xaml::Controls::StackPanel>()) {
            if (const auto line = parts.Children().GetAt(0).try_as<xaml::Shapes::Rectangle>()) {
                line.Opacity(startsRow ? 0 : 1);
                left -= startsRow ? line.DesiredSize().Width + parts.Spacing() : 0;
            }
        }
        group.Margin({left, row > 0 ? AboveRow : 0, 0, 0});
        xaml::Controls::Grid::SetRow(group, row);
        right = left + width;
    }
    const double around = row > 0 ? AroundRows : 0;
    all.Margin({0, around, 0, around});
}

}  // namespace snip::recorder::editor

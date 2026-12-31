#include "editing/window/ToolOptions.h"

#include "editing/window/Common.h"
#include "text/Text.h"

#include <limits>
#include <utility>

namespace snip::editing {

ToolOptions::ToolOptions(const xaml::FrameworkElement& content, const controls::ControlsWindow& window, Model& model, PictureRoom& picture,
                         std::span<const ToolPart> tools, Doors doors)
    : content_(content),
      window_(window),
      model_(model),
      picture_(picture),
      tools_(tools),
      doors_(std::move(doors)),
      color_(content, window, model, Setting::Color, L"Color", {.change = doors_.change, .leave = doors_.leave, .pick = [this] { choose(Tool::PickColor); }}),
      ground_(content, window, model, Setting::Ground, L"Fill", {.change = doors_.change, .leave = doors_.leave, .pick = nullptr}) {
    bindTools();
    bindZoom();
}

void ToolOptions::bindTools() {
    for (const auto& [tool, name] : tools_) {
        const auto button = part<xaml::Controls::Primitives::ToggleButton>(content_, name);
        const std::wstring keys = keyWords(tool);
        setName(window_, button, model_.look(tool).name, keys);
        AutomationProperties::SetAcceleratorKey(button, keys);
        button.Click([this, which = tool](const auto&, const auto&) { choose(which); });
    }
}

void ToolOptions::bindZoom() {
    const auto bind = [this](const wchar_t* name, const std::wstring& words, const std::wstring& key, auto act) {
        const auto button = part<xaml::Controls::Button>(content_, name);
        setName(window_, button, words, key.empty() ? key : text(Text::CtrlKey, {key}));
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
    for (const auto& [tool, name] : tools_) {
        const CommandLook look = model_.look(tool);
        const auto button = part<xaml::Controls::Primitives::ToggleButton>(content_, name);
        button.IsChecked(look.isChecked);
        button.IsEnabled(look.isOn);
    }
    // Of a mark that is chosen, the one that made it.
    const Tool shown = model_.shownTool().value_or(model_.tool());
    if (std::exchange(shown_, shown) != shown) {
        part<xaml::Controls::ContentControl>(content_, L"ToolIcon").Content(elementOf(iconOf(shown)));
    }
    part<xaml::Controls::TextBlock>(content_, L"ToolWords").Text(title(shown));
    groups_ = 0;
    show(L"ZoomOptions", model_.tool() == Tool::Zoom || model_.tool() == Tool::Hand);
    for (const wchar_t* const group : {L"CropPlaceOptions", L"CropSizeOptions", L"CropOptions"}) {
        show(group, model_.tool() == Tool::Crop);
    }
    show(L"ColorOptions", showsColor());
    show(L"GroundOptions", model_.isOn(Setting::Ground));
    show(L"ThicknessOptions", model_.isOn(Setting::Thickness));
    show(L"TextSizeOptions", model_.isOn(Setting::TextSize));
    show(L"OpacityOptions", model_.isOn(Setting::Opacity));
    show(L"CornerOptions", model_.isOn(Setting::Corner));
    showOthers();
    part<xaml::Controls::TextBlock>(content_, L"ToolHelp").Text(text(help()));
    color_.refresh();
    ground_.refresh();
}

void ToolOptions::show(const wchar_t* group, bool shows) {
    groups_ = groups_ * 2 + (shows ? 1 : 0);
    if (const auto known = wanted_.find(group); known == wanted_.end() || known->second != shows) {
        wanted_.insert_or_assign(group, shows);
        part<xaml::UIElement>(content_, group).Visibility(visibleIf(shows));
    }
}

Text ToolOptions::help() const {
    return model_.tool() == Tool::Select && !model_.hand().chosen().empty() ? Text::ChosenHelp : helpOf(model_.tool());
}

void ToolOptions::showZoom() {
    const std::wstring percent = std::to_wstring(picture_.percent());
    const auto button = part<xaml::Controls::Button>(content_, L"ZoomPercent");
    const std::wstring name = text(Text::ZoomValueName, {percent});
    if (AutomationProperties::GetName(button) != name) {
        button.Content(winrt::box_value(winrt::hstring(text(Text::PercentValue, {percent}))));
        setName(window_, button, name);
    }
}

void ToolOptions::openZooms(const xaml::FrameworkElement& at) {
    zooms_ = newMenu(window_.isUnseen());
    zooms_.Placement(xaml::Controls::Primitives::FlyoutPlacementMode::TopEdgeAlignedRight);
    const auto add = [this](const std::wstring& words, std::uint32_t percent) {
        addChoice(zooms_.Items(), words, picture_.zoom().percent == percent, [this, percent] { picture_.zoomTo(percent); });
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
}

// By their margins, since a part that was taken out and put back somewhere else would lose the keys.
void ToolOptions::standIn(double room, bool isFolded) {
    constexpr float Unlimited = std::numeric_limits<float>::infinity();
    constexpr double Between = 10;
    constexpr double AboveRow = 4;
    constexpr double AroundRows = 3;
    const auto all = part<xaml::Controls::Grid>(content_, L"Options");
    const int last = static_cast<int>(all.RowDefinitions().Size()) - 1;
    int row = 0;
    double right = 0;
    bool isFull = false;
    for (const auto& child : all.Children()) {
        const auto group = child.as<xaml::FrameworkElement>();
        const auto wanted = wanted_.find(std::wstring_view(group.Name()));  // there is none for the tool itself
        const bool shows = !isFull && (wanted == wanted_.end() || wanted->second);
        group.Visibility(visibleIf(shows));
        if (!shows) {
            continue;
        }
        group.Margin({});
        group.Measure({Unlimited, Unlimited});
        const double width = group.DesiredSize().Width;
        const bool startsRow = right > 0 && right + Between + width > room && row < last;
        if (startsRow && isFolded) {
            isFull = true;
            group.Visibility(xaml::Visibility::Collapsed);
            continue;
        }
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

}  // namespace snip::editing

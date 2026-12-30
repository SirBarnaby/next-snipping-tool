#include "recorder/editor/window/ToolOptions.h"

#include "recorder/editor/EditorKeys.h"
#include "recorder/editor/EditorWords.h"
#include "recorder/editor/window/Dense.h"
#include "recorder/editor/window/Icons.h"
#include "recorder/editor/window/Markup.h"
#include "text/Text.h"

#include <tuple>
#include <utility>

namespace snip::recorder::editor {
namespace {

using winrt::Windows::System::VirtualKey;

constexpr double ColorWidth = 74;  // of its box
constexpr double WordSize = 12;

}  // namespace

ToolOptions::ToolOptions(const xaml::FrameworkElement& content, const controls::ControlsWindow& window, EditorModel& model, PictureView& picture,
                         Change change, std::function<void()> leave)
    : content_(content),
      window_(window),
      model_(model),
      picture_(picture),
      change_(std::move(change)),
      leave_(std::move(leave)),
      color_(part<xaml::Controls::TextBox>(content, L"FillColor")) {
    bindTools();
    bindZoom();
    bindColor();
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

void ToolOptions::bindColor() {
    part<xaml::Controls::TextBlock>(content_, L"FillColorLabel").Text(text(Text::FillColor));
    AutomationProperties::SetName(color_, text(Text::FillColor));
    color_.GotFocus([this](const auto&, const auto&) { color_.SelectAll(); });
    color_.LostFocus([this](const auto&, const auto&) { settle(); });
    color_.PreviewKeyDown([this](const auto&, const xaml::Input::KeyRoutedEventArgs& key) {
        if (key.Key() == VirtualKey::Enter) {
            settle();
        } else if (key.Key() == VirtualKey::Escape) {
            color_.Text(colorShown_);
        } else {
            return;
        }
        key.Handled(true);
        leave_();
    });
}

void ToolOptions::choose(Tool tool) {
    change_([&] { model_.choose(tool); });
}

void ToolOptions::settle() {
    if (color_.Text() == colorShown_) {
        return;
    }
    if (const std::optional<Rgb> typed = readColor(color_.Text())) {
        model_.setColor(*typed);
    }
    colorShown_ = L"-";  // so that it shows what became of what was typed
    refresh();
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
    if (shown_ != tool) {
        showTool();
    }
    const auto show = [this](const wchar_t* group, bool shows) { part<xaml::UIElement>(content_, group).Visibility(visibleIf(shows)); };
    show(L"ChosenOptions", model_.isPainting() && model_.look(Command::OnlyChosen).isOn);
    show(L"KeptOptions", tool == Tool::Freeze && model_.isOn(Setting::KeptPicture));
    part<xaml::Controls::TextBlock>(content_, L"ToolHelp").Text(helpWords());

    const winrt::hstring color(colorWords(model_.color()));
    if (color != colorShown_) {
        colorShown_ = color;
        color_.Text(color);
        part<xaml::Controls::Border>(content_, L"FillColorShown").Background(xaml::Media::SolidColorBrush(controls::toColor(model_.color())));
    }
}

void ToolOptions::showTool() {
    const Tool tool = model_.tool();
    shown_ = tool;
    part<xaml::Controls::ContentControl>(content_, L"ToolIcon").Content(elementOf(iconOf(tool)));
    part<xaml::Controls::TextBlock>(content_, L"ToolWords").Text(model_.look(tool).words);
    const auto show = [this](const wchar_t* group, bool shows) { part<xaml::UIElement>(content_, group).Visibility(visibleIf(shows)); };
    show(L"ZoomOptions", tool == Tool::Zoom || tool == Tool::Hand);
    show(L"CropOptions", tool == Tool::Crop);
    show(L"BrushOptions", tool == Tool::Freeze);
    show(L"FillOptions", tool == Tool::Fill || tool == Tool::PickColor);
}

std::wstring ToolOptions::helpWords() const {
    const auto words = [](Text what) { return std::wstring(text(what)); };
    switch (model_.tool()) {
        case Tool::Select: return words(Text::SelectHelp);
        case Tool::Hand: return words(Text::HandHelp);
        case Tool::Zoom: return words(Text::ZoomHelp);
        case Tool::PickColor: return words(Text::PickColorHelp);
        case Tool::Freeze: return words(Text::FreezeHelp);
        case Tool::Blur:
        case Tool::Fill: return words(Text::HideHelp);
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

void ToolOptions::fit(int textPercent) {
    color_.Parent().as<xaml::FrameworkElement>().Width(ColorWidth * controls::enlarged(WordSize, textPercent) / WordSize);
}

}  // namespace snip::recorder::editor

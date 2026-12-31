#include "recorder/editor/window/ColorBox.h"

#include "recorder/DecimalPoint.h"
#include "recorder/editor/EditorWords.h"
#include "recorder/editor/window/Icons.h"
#include "text/Text.h"

#include <utility>

#include <winrt/Windows.UI.Xaml.Interop.h>
#include <winrt/Windows.UI.h>

namespace snip::recorder::editor {
namespace {

using winrt::Windows::System::VirtualKey;

constexpr double BoxWidth = 74;
constexpr double WordSize = 12;
constexpr double ChoiceSide = 26;
constexpr double ColorSide = 18;

// Those of Windows' own pens, and its red.
constexpr std::uint32_t Usual[5][6] = {
    {0x000000, 0xFFFFFF, 0xD1D3D4, 0xA7A9AC, 0x808285, 0x58595B}, {0xB31564, 0xE81123, 0xFF5500, 0xFFAA00, 0xFFCE00, 0xFFE600},
    {0xA2E61B, 0x26E600, 0x008055, 0x00AACC, 0x004DE6, 0x3D00B8}, {0x6600CC, 0x600080, 0xF7D7C4, 0xBB9167, 0x8E562E, 0x613D30},
    {0xFF80FF, 0xFFC680, 0xFFFF80, 0x80FF9E, 0x80D6FF, 0xBCB3FF},
};

xaml::Media::Brush themed(const wchar_t* name) {
    return xaml::Application::Current().Resources().Lookup(winrt::box_value(name)).as<xaml::Media::Brush>();
}

}  // namespace

ColorBox::ColorBox(const xaml::FrameworkElement& content, const controls::ControlsWindow& window, EditorModel& model, Setting setting,
                   const std::wstring& name, Doors doors)
    : window_(window),
      model_(model),
      setting_(setting),
      doors_(std::move(doors)),
      style_(content.Resources().Lookup(winrt::box_value(L"Flat")).as<xaml::Style>()),
      button_(part<xaml::Controls::Button>(content, name + L"Choice")),
      shown_(part<xaml::Controls::Border>(content, name + L"Shown")),
      none_(part<xaml::UIElement>(content, name + L"None")),
      box_(part<xaml::Controls::TextBox>(content, name)),
      place_(part<xaml::FrameworkElement>(content, name + L"Place")) {
    const SettingWords words = wordsOf(setting);
    part<xaml::Controls::TextBlock>(content, name + L"Label").Text(text(words.label));
    const winrt::hstring full(text(words.name));
    AutomationProperties::SetName(box_, full);
    const std::wstring choose(text(setting == Setting::Ground ? Text::ChooseGround : Text::ChooseColor));
    AutomationProperties::SetName(button_, choose);
    window_.setTip(button_, choose);
    button_.Click([this](const auto&, const auto&) { open(); });
    box_.GotFocus([this](const auto&, const auto&) { box_.SelectAll(); });
    box_.LostFocus([this](const auto&, const auto&) { settle(); });
    box_.PreviewKeyDown([this](const auto&, const xaml::Input::KeyRoutedEventArgs& key) {
        if (key.Key() == VirtualKey::Enter) {
            settle();
        } else if (key.Key() == VirtualKey::Escape) {
            box_.Text(words_);
        } else {
            return;
        }
        key.Handled(true);
        doors_.leave();
    });
}

void ColorBox::refresh() {
    const std::optional<std::int32_t> value = model_.value(setting_);
    const winrt::hstring words(value ? valueWords(setting_, *value, decimalPoint()) : std::wstring{});
    if (words == words_) {
        return;
    }
    words_ = words;
    box_.Text(words);
    const bool isColor = value && *value != NoColor;
    shown_.Background(isColor ? xaml::Media::SolidColorBrush(controls::toColor(static_cast<std::uint32_t>(*value))) : nullptr);
    none_.Visibility(visibleIf(value == NoColor));
}

void ColorBox::settle() {
    if (box_.Text() == words_) {
        return;
    }
    const std::wstring typed(box_.Text());
    const std::optional<Rgb> color = readColor(typed);
    const bool isNone = !color && setting_ == Setting::Ground && (typed.empty() || typed == text(Text::NoColor));
    words_ = L"-";  // so that it shows what became of what was typed
    if (color || isNone) {
        set(color ? static_cast<std::int32_t>(*color) : NoColor);
    } else {
        refresh();
    }
}

void ColorBox::set(std::int32_t color) {
    doors_.change([&] { model_.set(setting_, color); });
    model_.settle();
}

void ColorBox::fit(int textPercent) const {
    place_.Width(BoxWidth * controls::enlarged(WordSize, textPercent) / WordSize);
}

// ---- The usual ones ----

void ColorBox::open() {
    settle();
    choices_ = xaml::Controls::Flyout();
    choices_.ShouldConstrainToRootBounds(window_.isUnseen());  // otherwise it has a window of its own
    choices_.Placement(xaml::Controls::Primitives::FlyoutPlacementMode::BottomEdgeAlignedLeft);
    xaml::Style look(winrt::xaml_typename<xaml::Controls::FlyoutPresenter>());
    const auto say = [&look](const xaml::DependencyProperty& what, const auto& value) { look.Setters().Append(xaml::Setter(what, winrt::box_value(value))); };
    say(xaml::Controls::Control::PaddingProperty(), xaml::Thickness{6, 6, 6, 6});
    say(xaml::FrameworkElement::MinWidthProperty(), 0.0);
    say(xaml::FrameworkElement::MinHeightProperty(), 0.0);
    choices_.FlyoutPresenterStyle(look);
    choices_.Content(usualOnes());
    choices_.Closed([this](const auto&, const auto&) {
        if (button_.FocusState() != xaml::FocusState::Keyboard) {
            doors_.leave();
        }
    });
    choices_.ShowAt(button_);
}

xaml::Controls::Button ColorBox::choice(const std::wstring& name, const xaml::UIElement& look, std::function<void()> act) const {
    const xaml::Controls::Button button;
    button.Style(style_);
    button.MinWidth(ChoiceSide);
    button.MinHeight(ChoiceSide);
    button.Content(look);
    AutomationProperties::SetName(button, name);
    button.Click([flyout = choices_, act = std::move(act)](const auto&, const auto&) {
        flyout.Hide();
        act();
    });
    return button;
}

xaml::UIElement ColorBox::usualOnes() {
    const xaml::Controls::StackPanel all;
    all.XYFocusKeyboardNavigation(xaml::Input::XYFocusKeyboardNavigationMode::Enabled);
    const std::optional<std::int32_t> now = model_.value(setting_);
    for (const auto& colors : Usual) {
        const xaml::Controls::StackPanel row;
        row.Orientation(xaml::Controls::Orientation::Horizontal);
        for (const std::uint32_t color : colors) {
            const auto value = static_cast<std::int32_t>(color);
            const bool isNow = now == value;
            const xaml::Controls::Border patch;
            patch.Width(isNow ? ColorSide + 4 : ColorSide);
            patch.Height(isNow ? ColorSide + 4 : ColorSide);
            patch.Background(xaml::Media::SolidColorBrush(controls::toColor(color)));
            const double edge = isNow ? 2 : 1;
            patch.BorderThickness({edge, edge, edge, edge});
            patch.BorderBrush(themed(isNow ? L"SystemControlHighlightAccentBrush" : L"SystemControlForegroundBaseMediumLowBrush"));
            const std::wstring name(winrt::Windows::UI::ColorHelper::ToDisplayName(controls::toColor(color)));
            const auto button = choice(name, patch, [this, value] { set(value); });
            window_.setTip(button, name);
            row.Children().Append(button);
        }
        all.Children().Append(row);
    }
    const auto wide = [&](Text words, const xaml::UIElement& icon, std::function<void()> act) {
        const xaml::Controls::StackPanel inside;
        inside.Orientation(xaml::Controls::Orientation::Horizontal);
        inside.Spacing(8);
        inside.Children().Append(icon);
        const xaml::Controls::TextBlock label;
        label.Text(text(words));
        label.VerticalAlignment(xaml::VerticalAlignment::Center);
        inside.Children().Append(label);
        const auto button = choice(std::wstring(text(words)), inside, std::move(act));
        button.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
        button.HorizontalContentAlignment(xaml::HorizontalAlignment::Left);
        button.Padding({6, 0, 6, 0});
        button.Margin({0, 4, 0, 0});
        all.Children().Append(button);
    };
    if (setting_ == Setting::Ground) {
        wide(Text::NoColor, elementOf({.letter = 0xE711}), [this] { set(NoColor); });
    }
    if (doors_.pick) {
        wide(Text::PickFromPicture, elementOf(iconOf(Tool::PickColor)), doors_.pick);
    }
    return all;
}

}  // namespace snip::recorder::editor

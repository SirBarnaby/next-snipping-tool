#include "recorder/editor/window/Markup.h"

#include "recorder/editor/window/Icons.h"

#include <algorithm>
#include <initializer_list>
#include <iterator>
#include <string_view>
#include <utility>

namespace snip::recorder::editor {
namespace {

constexpr CommandPart Commands[] = {
    {Command::Undo, L"Undo"},
    {Command::Redo, L"Redo"},
    {Command::Cut, L"Cut"},
    {Command::Copy, L"Copy"},
    {Command::Paste, L"Paste"},
    {Command::Duplicate, L"Duplicate"},
    {Command::Delete, L"Delete"},
    {Command::Reverse, L"Reverse"},
    {Command::DeleteEveryOther, L"DeleteEveryOther"},
    {Command::SelectAll, L"SelectAll"},
    {Command::PlayBackAndForth, L"PlayBackAndForth"},
    {Command::ShowPointer, L"ShowPointer"},
    {Command::ShowChanges, L"ShowChanges"},
    {Command::KeepShape, L"KeepShape"},
    {Command::Sharp, L"Sharp"},
    {Command::OnlyChosen, L"OnlyChosen"},
    {Command::ResetPicture, L"ResetPicture"},
    {Command::ApplyCrop, L"ApplyCrop"},
    {Command::CancelCrop, L"CancelCrop"},
    {Command::FirstFrame, L"FirstFrame"},
    {Command::PreviousFrame, L"PreviousFrame"},
    {Command::Play, L"Play"},
    {Command::NextFrame, L"NextFrame"},
    {Command::LastFrame, L"LastFrame"},
    {Command::CopyGif, L"CopyGif"},
    {Command::SaveAs, L"SaveAs"},
    {Command::Save, L"Save"},
};

constexpr ToolPart Tools[] = {
    {Tool::Select, L"SelectTool"}, {Tool::Hand, L"HandTool"},     {Tool::Zoom, L"ZoomTool"}, {Tool::PickColor, L"PickColorTool"},
    {Tool::Crop, L"CropTool"},     {Tool::Freeze, L"FreezeTool"}, {Tool::Blur, L"BlurTool"}, {Tool::Fill, L"FillTool"},
    {Tool::Words, L"TextTool"},    {Tool::Pen, L"PenTool"},       {Tool::Highlighter, L"HighlighterTool"}, {Tool::Arrow, L"ArrowTool"},
    {Tool::Box, L"BoxTool"},       {Tool::Ellipse, L"CircleTool"}, {Tool::Line, L"LineTool"}, {Tool::Step, L"NumbersTool"},
};

constexpr int Short = 74;   // for a number and its unit
constexpr int Number = 52;
constexpr SettingPart Settings[] = {
    {Setting::Rate, L"Rate", SettingKind::BoxWithList, Short},
    {Setting::Speed, L"Speed", SettingKind::BoxWithList, Short},
    {Setting::Delay, L"Delay", SettingKind::BoxWithList, Short},
    {Setting::Repeats, L"Repeats", SettingKind::BoxWithList, Short},
    {Setting::Width, L"Width", SettingKind::Box, Number},
    {Setting::Height, L"Height", SettingKind::Box, Number},
    {Setting::Scale, L"Scale", SettingKind::BoxWithList, Short},
    {Setting::Colors, L"Colors", SettingKind::List, 0},
    {Setting::MostColors, L"MostColors", SettingKind::Slider, Number},
    {Setting::Dithering, L"Dithering", SettingKind::List, 0},
    {Setting::DitheringAmount, L"DitheringAmount", SettingKind::Slider, Number},
    {Setting::IgnoredChanges, L"IgnoredChanges", SettingKind::Slider, Number},
    {Setting::Brightness, L"Brightness", SettingKind::Slider, Number},
    {Setting::Contrast, L"Contrast", SettingKind::Slider, Number},
    {Setting::Saturation, L"Saturation", SettingKind::Slider, Number},
    {Setting::CropLeft, L"CropLeft", SettingKind::Box, Number},
    {Setting::CropTop, L"CropTop", SettingKind::Box, Number},
    {Setting::CropWidth, L"CropWidth", SettingKind::Box, Number},
    {Setting::CropHeight, L"CropHeight", SettingKind::Box, Number},
    {Setting::Brush, L"Brush", SettingKind::Slider, Number},
    {Setting::KeptPicture, L"KeptPicture", SettingKind::List, 156},
    {Setting::Thickness, L"Thickness", SettingKind::BoxWithList, Number},
    {Setting::TextSize, L"TextSize", SettingKind::BoxWithList, Number},
    {Setting::Opacity, L"Opacity", SettingKind::BoxWithList, Short - 10},
    {Setting::Corner, L"Corners", SettingKind::BoxWithList, Number},
};

using Words = std::wstring;
using View = std::wstring_view;

Words named(View name) { return L" x:Name=\"" + Words(name) + L"\""; }

const wchar_t* nameOf(Command command) { return std::ranges::find(Commands, command, &CommandPart::command)->name; }

// ---- Buttons ----

enum class Shows { Icon, IconAndWords, Words };

// `kind` is Button or ToggleButton.
Words button(View kind, View name, const Icon& icon, Shows shows, View more = {}) {
    Words inside = shows == Shows::Words ? Words{} : markupOf(icon);
    if (shows != Shows::Icon) {
        inside += L"<TextBlock" + named(Words(name) + L"Words") + L" VerticalAlignment=\"Center\"/>";
        inside = L"<StackPanel Orientation=\"Horizontal\" Spacing=\"6\">" + inside + L"</StackPanel>";
    }
    const Words style = shows == Shows::Icon ? L"Flat" : L"FlatWithWords";
    return L"<" + Words(kind) + named(name) + L" Style=\"{StaticResource " + style + L"}\"" + Words(more) + L">" + inside + L"</" + Words(kind) + L">";
}

Words command(Command which, Shows shows = Shows::Icon, View kind = L"Button", View more = {}) {
    return button(kind, nameOf(which), iconOf(which), shows, more);
}

const Words Line = L"<Rectangle Width=\"1\" Height=\"18\" Margin=\"4,0\" Fill=\"{ThemeResource SystemControlForegroundBaseLowBrush}\"/>";

// Goes through its buttons with the arrow keys, and is one stop for Tab.
Words bar(View inside, View more = {}) {
    return L"<StackPanel Orientation=\"Horizontal\" XYFocusKeyboardNavigation=\"Enabled\" TabFocusNavigation=\"Once\"" + Words(more) + L">" +
           Words(inside) + L"</StackPanel>";
}

Words tools() {
    const auto pair = [](std::size_t first) {
        Words inside;
        for (std::size_t i = first; i < first + 2; ++i) {
            inside += button(L"ToggleButton", Tools[i].name, iconOf(Tools[i].tool), Shows::Icon);
        }
        return L"<StackPanel Orientation=\"Horizontal\">" + inside + L"</StackPanel>";
    };
    const Words across = L"<Rectangle Height=\"1\" Margin=\"2,4\" Fill=\"{ThemeResource SystemControlForegroundBaseLowBrush}\"/>";
    return L"<StackPanel" + named(L"Tools") + L" XYFocusKeyboardNavigation=\"Enabled\" TabFocusNavigation=\"Once\" Padding=\"2,4\">" + pair(0) + pair(2) +
           across + pair(4) + pair(6) + across + pair(8) + pair(10) + pair(12) + pair(14) + L"</StackPanel>";
}

// ---- Settings ----

const SettingPart& partOf(Setting setting) { return *std::ranges::find(Settings, setting, &SettingPart::setting); }

Words label(Setting setting, View more = {}) {
    return L"<TextBlock" + named(Words(partOf(setting).name) + L"Label") + L" Style=\"{StaticResource Quiet}\" AutomationProperties.AccessibilityView=\"Raw\"" +
           Words(more) + L"/>";
}

Words control(Setting setting, View more = {}) {
    const SettingPart& part = partOf(setting);
    const Words name = part.name;
    const Words width = part.width == 0 ? Words{} : L" Width=\"" + std::to_wstring(part.width) + L"\"";
    if (part.kind == SettingKind::List) {
        return L"<ComboBox" + named(name) + L" Style=\"{StaticResource DenseList}\"" + width + Words(more) + L"/>";
    }
    Words box = L"<TextBox" + named(name) + L" Style=\"{StaticResource Box}\"/>";
    if (part.kind == SettingKind::BoxWithList) {
        // Alt+Down opens the list too, so nobody has to come by here with Tab.
        box += L"<Button" + named(name + L"List") +
               L" Style=\"{StaticResource Flat}\" MinWidth=\"20\" MinHeight=\"20\" Margin=\"0,1,1,1\" HorizontalAlignment=\"Right\" VerticalAlignment=\"Stretch\""
               L" IsTabStop=\"False\" AutomationProperties.AccessibilityView=\"Raw\">" + markupOf({.letter = 0xE70D}, 10) + L"</Button>";
    }
    box = L"<Grid" + named(name + L"Place") + width + L" HorizontalAlignment=\"Left\"" + (part.kind == SettingKind::Slider ? Words{} : Words(more)) + L">" + box + L"</Grid>";
    if (part.kind != SettingKind::Slider) {
        return box;
    }
    return L"<Grid" + Words(more) + L" ColumnSpacing=\"8\"><Grid.ColumnDefinitions><ColumnDefinition/><ColumnDefinition Width=\"Auto\"/></Grid.ColumnDefinitions>"
           L"<Slider" + named(name + L"Slider") + L" Style=\"{StaticResource DenseSlider}\"/><Grid Grid.Column=\"1\">" + box + L"</Grid></Grid>";
}

// `name` is what the row is found by when it has to become two.
Words row(View name, View words, View inside) {
    return L"<Grid" + named(Words(name) + L"Row") + L" MinHeight=\"26\"><Grid.ColumnDefinitions><ColumnDefinition Width=\"Auto\"/><ColumnDefinition/></Grid.ColumnDefinitions>"
           L"<Grid.RowDefinitions><RowDefinition/><RowDefinition Height=\"Auto\"/></Grid.RowDefinitions>" +
           Words(words) + L"<Grid" + named(Words(name) + L"Holder") + L" Grid.Column=\"1\" VerticalAlignment=\"Center\">" + Words(inside) + L"</Grid></Grid>";
}

Words row(Setting setting, View beside = {}) {
    const Words inside = control(setting);
    return row(partOf(setting).name, label(setting), beside.empty() ? inside : L"<StackPanel Orientation=\"Horizontal\" Spacing=\"8\">" + inside + Words(beside) + L"</StackPanel>");
}

// What is switched on, in every look of Windows, since its blue would be far too loud on so many buttons. And what
// can't be used has no ground.
Words windowThemes() {
    constexpr std::pair<const wchar_t*, const wchar_t*> On[] = {
        {L"BackgroundChecked", L"SystemControlHighlightListAccentLowBrush"},
        {L"BackgroundCheckedPointerOver", L"SystemControlHighlightListAccentMediumBrush"},
        {L"BackgroundCheckedPressed", L"SystemControlHighlightListAccentHighBrush"},
        {L"ForegroundChecked", L"SystemControlHighlightAltBaseHighBrush"},
        {L"ForegroundCheckedPointerOver", L"SystemControlHighlightAltBaseHighBrush"},
        {L"ForegroundCheckedPressed", L"SystemControlHighlightAltBaseHighBrush"},
    };
    constexpr const wchar_t* Clear = L"\" Color=\"Transparent\"/>";
    Words all;
    for (const View theme : {L"Light", L"Default", L"HighContrast"}) {
        all += L"<ResourceDictionary x:Key=\"" + Words(theme) + L"\">";
        for (const auto& [part, brush] : On) {
            all += L"<StaticResource x:Key=\"ToggleButton" + Words(part) + L"\" ResourceKey=\"" + brush + L"\"/>";
        }
        for (const wchar_t* const part : {L"Button", L"RepeatButton", L"ToggleButton"}) {
            all += L"<SolidColorBrush x:Key=\"" + Words(part) + L"BackgroundDisabled" + Clear;
        }
        all += L"<SolidColorBrush x:Key=\"ToggleButtonBackgroundCheckedDisabled" + Words(Clear);
        // In a chosen frame the words have the color of its words, so they get quieter by getting paler. The bar
        // has the color of what is chosen in high contrast, so there it needs an edge.
        all += theme == L"HighContrast"
                   ? LR"(<x:Double x:Key="QuietInFrame">1</x:Double><StaticResource x:Key="EdgeOfBar" ResourceKey="SystemControlHighlightAltBaseHighBrush"/>)"
                   : LR"(<x:Double x:Key="QuietInFrame">0.6</x:Double><SolidColorBrush x:Key="EdgeOfBar" Color="Transparent"/>)";
        all += L"</ResourceDictionary>";
    }
    return L"<ResourceDictionary.ThemeDictionaries>" + all + L"</ResourceDictionary.ThemeDictionaries>";
}

// The heading of a group: open or closed, it looks the same but for its arrow. Windows' own button would have to
// get other brushes for that, and those it can take from the wrong look when they are given to one button only.
Words headingStyle() {
    const auto state = [](View name, View ground, View words) {
        const auto change = [](View what, View brush) {
            return L"<ObjectAnimationUsingKeyFrames Storyboard.TargetName=\"ContentPresenter\" Storyboard.TargetProperty=\"" + Words(what) +
                   L"\"><DiscreteObjectKeyFrame KeyTime=\"0\" Value=\"{ThemeResource " + Words(brush) + L"}\"/></ObjectAnimationUsingKeyFrames>";
        };
        return L"<VisualState x:Name=\"" + Words(name) + L"\"><Storyboard>" + change(L"Background", ground) + change(L"Foreground", words) + L"</Storyboard></VisualState>";
    };
    Words states = L"<VisualState x:Name=\"Normal\"/><VisualState x:Name=\"Checked\"/>";
    for (const Words isOpen : {L"", L"Checked"}) {
        states += state(isOpen + L"PointerOver", L"SystemControlBackgroundBaseLowBrush", L"SystemControlHighlightBaseHighBrush") +
                  state(isOpen + L"Pressed", L"SystemControlBackgroundBaseMediumLowBrush", L"SystemControlHighlightBaseHighBrush");
    }
    return LR"(
    <Style x:Key="Heading" TargetType="ToggleButton" BasedOn="{StaticResource Flat}">
      <Setter Property="MinHeight" Value="26"/>
      <Setter Property="HorizontalAlignment" Value="Stretch"/>
      <Setter Property="HorizontalContentAlignment" Value="Left"/>
      <Setter Property="VerticalContentAlignment" Value="Center"/>
      <Setter Property="FocusVisualMargin" Value="-4,0"/>
      <Setter Property="Template">
        <Setter.Value>
          <ControlTemplate TargetType="ToggleButton">
            <ContentPresenter x:Name="ContentPresenter" Background="{TemplateBinding Background}" Content="{TemplateBinding Content}"
                              Foreground="{ThemeResource SystemControlForegroundBaseHighBrush}" Padding="{TemplateBinding Padding}"
                              HorizontalContentAlignment="{TemplateBinding HorizontalContentAlignment}"
                              VerticalContentAlignment="{TemplateBinding VerticalContentAlignment}" AutomationProperties.AccessibilityView="Raw">
              <VisualStateManager.VisualStateGroups><VisualStateGroup x:Name="CommonStates">)" +
           states + LR"(</VisualStateGroup></VisualStateManager.VisualStateGroups>
            </ContentPresenter>
          </ControlTemplate>
        </Setter.Value>
      </Setter>
    </Style>)";
}

Words group(const wchar_t* title, View rows, View atTheRight = {}) {
    const Words name = title;
    return L"<StackPanel Padding=\"10,0,12,6\" BorderThickness=\"0,0,0,1\" BorderBrush=\"{ThemeResource SystemControlForegroundBaseLowBrush}\"><Grid>"
           L"<ToggleButton" + named(name + L"Header") + L" Style=\"{StaticResource Heading}\"><StackPanel Orientation=\"Horizontal\" Spacing=\"6\">"
           L"<FontIcon" + named(name + L"Arrow") + L" FontSize=\"10\" IsTextScaleFactorEnabled=\"False\"/>"
           L"<TextBlock" + named(name + L"Words") + L" FontWeight=\"SemiBold\" VerticalAlignment=\"Center\"/></StackPanel></ToggleButton>" + Words(atTheRight) +
           L"</Grid><StackPanel" + named(name + L"Rows") + L">" + Words(rows) + L"</StackPanel></StackPanel>";
}

Words quiet(View name, View more = {}) { return L"<TextBlock" + named(name) + L" Style=\"{StaticResource Quiet}\"" + Words(more) + L"/>"; }

Words panel() {
    const auto step = [](View name, wchar_t letter) {
        return L"<RepeatButton" + named(name) + L" Style=\"{StaticResource Flat}\" MinWidth=\"24\" MinHeight=\"22\" Interval=\"50\">" + markupOf({.letter = letter}, 12) + L"</RepeatButton>";
    };
    const Words checkBox = L"<CheckBox" + named(L"Sharp") + L" Style=\"{StaticResource Check}\"><TextBlock" + named(L"SharpWords") + L" TextWrapping=\"Wrap\"/></CheckBox>";
    const Words pixels = L"<StackPanel Orientation=\"Horizontal\" Spacing=\"6\">" + control(Setting::Width) +
                         L"<TextBlock Text=\"x\" Style=\"{StaticResource Quiet}\" AutomationProperties.AccessibilityView=\"Raw\"/>" + control(Setting::Height) +
                         command(Command::KeepShape, Shows::Icon, L"ToggleButton", L" MinWidth=\"24\" MinHeight=\"22\"") + L"</StackPanel>";
    const Words raw = L" AutomationProperties.AccessibilityView=\"Raw\"";
    return group(L"Time", row(Setting::Rate, quiet(L"TimeOfEach", raw)) + row(Setting::Speed, quiet(L"TimeOfAll", raw)) +
                              row(Setting::Delay, L"<StackPanel Orientation=\"Horizontal\">" + step(L"Shorter", 0xE738) + step(L"Longer", 0xE710) + L"</StackPanel>") +
                              row(Setting::Repeats)) +
           group(L"Size", row(L"Pixels", quiet(L"PixelsLabel", raw), pixels) + row(Setting::Scale) + row(L"Sharp", quiet(L"SharpLabel", raw), checkBox)) +
           group(L"Colors", row(Setting::Colors) + row(Setting::MostColors) + row(Setting::Dithering) + row(Setting::DitheringAmount) + row(Setting::IgnoredChanges)) +
           group(L"Picture", row(Setting::Brightness) + row(Setting::Contrast) + row(Setting::Saturation),
                 command(Command::ResetPicture, Shows::Words, L"Button", L" MinHeight=\"24\" HorizontalAlignment=\"Right\""));
}

// ---- The row for the tool, above the picture ----

Words options() {
    const auto some = [](View name, View inside) {
        return L"<StackPanel" + named(name) + L" Orientation=\"Horizontal\" Spacing=\"6\" HorizontalAlignment=\"Left\" VerticalAlignment=\"Center\">" + Words(inside) + L"</StackPanel>";
    };
    const auto labeled = [](Setting setting) { return label(setting) + control(setting); };
    // Its box comes first here, since the slider is the less exact of the two.
    const Words brush = label(Setting::Brush) + L"<Grid" + named(L"BrushPlace") + L" Width=\"" + std::to_wstring(partOf(Setting::Brush).width) + L"\"><TextBox" + named(L"Brush") +
                        L" Style=\"{StaticResource Box}\"/></Grid><Slider" + named(L"BrushSlider") + L" Style=\"{StaticResource DenseSlider}\" Width=\"90\"/>";
    // See ColorBox. A line goes through the color if there is none.
    const auto color = [](const Words& name) {
        return quiet(name + L"Label", L" AutomationProperties.AccessibilityView=\"Raw\"") + L"<Button" + named(name + L"Choice") +
               L" Style=\"{StaticResource Flat}\" MinWidth=\"36\" MinHeight=\"24\" Margin=\"0,0,-4,0\"><StackPanel Orientation=\"Horizontal\" Spacing=\"4\"><Border" + named(name + L"Shown") +
               L" Width=\"16\" Height=\"16\" BorderThickness=\"1\" BorderBrush=\"{ThemeResource SystemControlForegroundBaseMediumBrush}\">"
               L"<Line" + named(name + L"None") + L" X1=\"0\" Y1=\"14\" X2=\"14\" Y2=\"0\" StrokeThickness=\"1\" Stroke=\"{ThemeResource SystemControlErrorTextForegroundBrush}\" Visibility=\"Collapsed\"/></Border>" +
               markupOf({.letter = 0xE70D}, 8) + L"</StackPanel></Button><Grid" + named(name + L"Place") + L" Width=\"74\"><TextBox" + named(name) + L" Style=\"{StaticResource Box}\"/></Grid>";
    };
    const Words zoom = button(L"Button", L"ZoomFit", {.letter = 0xE9A6}, Shows::IconAndWords) + button(L"Button", L"ZoomReal", {}, Shows::Words) +
                       button(L"Button", L"ZoomOut", {.letter = 0xE71F}, Shows::Icon) + button(L"Button", L"ZoomIn", {.letter = 0xE8A3}, Shows::Icon);
    const Words chosen = Line + L"<CheckBox" + named(L"OnlyChosen") + L" Style=\"{StaticResource Check}\"><TextBlock" + named(L"OnlyChosenWords") + L"/></CheckBox>";
    const Words rows = L"<RowDefinition Height=\"Auto\"/><RowDefinition Height=\"Auto\"/><RowDefinition Height=\"Auto\"/><RowDefinition/>";
    // Where each group stands is up to ToolOptions, since it depends on how many have room beside each other.
    return L"<Grid" + named(L"Options") + L" VerticalAlignment=\"Center\"><Grid.RowDefinitions>" + rows + L"</Grid.RowDefinitions>"
           L"<ContentControl" + named(L"ToolIcon") + L" IsTabStop=\"False\" HorizontalAlignment=\"Left\" VerticalAlignment=\"Center\" AutomationProperties.AccessibilityView=\"Raw\"/>"
           L"<TextBlock" + named(L"ToolWords") + L" FontWeight=\"SemiBold\" HorizontalAlignment=\"Left\" VerticalAlignment=\"Center\"/>" +
           some(L"ZoomOptions", zoom) +
           some(L"CropPlaceOptions", labeled(Setting::CropLeft) + labeled(Setting::CropTop)) +
           some(L"CropSizeOptions", labeled(Setting::CropWidth) + labeled(Setting::CropHeight)) +
           some(L"CropOptions", Line + command(Command::ApplyCrop, Shows::IconAndWords) + command(Command::CancelCrop, Shows::IconAndWords)) +
           some(L"BrushOptions", brush) + some(L"ColorOptions", color(L"Color")) + some(L"GroundOptions", color(L"Fill")) +
           some(L"ThicknessOptions", labeled(Setting::Thickness)) + some(L"TextSizeOptions", labeled(Setting::TextSize)) +
           some(L"OpacityOptions", labeled(Setting::Opacity)) + some(L"CornerOptions", labeled(Setting::Corner)) + some(L"ChosenOptions", chosen) +
           some(L"KeptOptions", Line + labeled(Setting::KeptPicture)) + L"</Grid>";
}

// ---- The rest ----

constexpr View Styles = LR"(
    <x:Double x:Key="ComboBoxMinHeight">22</x:Double>
    <x:Double x:Key="TextControlThemeMinHeight">22</x:Double>
    <x:Double x:Key="TextControlThemeMinWidth">0</x:Double>
    <Style x:Key="Flat" TargetType="ButtonBase">
      <Setter Property="MinWidth" Value="28"/>
      <Setter Property="MinHeight" Value="28"/>
      <Setter Property="Padding" Value="0"/>
      <Setter Property="Background" Value="Transparent"/>
      <Setter Property="BorderThickness" Value="0"/>
      <Setter Property="FontSize" Value="12"/>
      <Setter Property="FocusVisualMargin" Value="0"/>
      <Setter Property="AllowFocusOnInteraction" Value="False"/>
    </Style>
    <Style x:Key="FlatWithWords" TargetType="ButtonBase" BasedOn="{StaticResource Flat}">
      <Setter Property="Padding" Value="8,0"/>
    </Style>
    <Style x:Key="Quiet" TargetType="TextBlock">
      <Setter Property="FontSize" Value="12"/>
      <Setter Property="Foreground" Value="{ThemeResource SystemControlForegroundBaseMediumBrush}"/>
      <Setter Property="VerticalAlignment" Value="Center"/>
    </Style>
    <Style x:Key="Plain" TargetType="TextBlock">
      <Setter Property="FontSize" Value="12"/>
      <Setter Property="VerticalAlignment" Value="Center"/>
    </Style>
    <Style x:Key="Box" TargetType="TextBox">
      <Setter Property="MinWidth" Value="0"/>
      <Setter Property="MinHeight" Value="22"/>
      <Setter Property="Padding" Value="6,2,2,2"/>
      <Setter Property="BorderThickness" Value="1"/>
      <Setter Property="FontSize" Value="12"/>
      <Setter Property="MaxLength" Value="14"/>
      <Setter Property="IsSpellCheckEnabled" Value="False"/>
      <Setter Property="TextWrapping" Value="Wrap"/>
      <Setter Property="VerticalAlignment" Value="Center"/>
    </Style>
    <Style x:Key="DenseList" TargetType="ComboBox">
      <Setter Property="MinHeight" Value="22"/>
      <Setter Property="Padding" Value="6,2,0,2"/>
      <Setter Property="BorderThickness" Value="1"/>
      <Setter Property="FontSize" Value="12"/>
      <Setter Property="HorizontalAlignment" Value="Stretch"/>
      <Setter Property="VerticalAlignment" Value="Center"/>
      <Setter Property="ItemContainerStyle">
        <Setter.Value>
          <Style TargetType="ComboBoxItem">
            <Setter Property="MinHeight" Value="0"/>
            <Setter Property="Padding" Value="7,4,7,5"/>
            <Setter Property="FontSize" Value="12"/>
          </Style>
        </Setter.Value>
      </Setter>
    </Style>
    <Style x:Key="DenseSlider" TargetType="Slider">
      <Setter Property="Height" Value="32"/>
      <Setter Property="MinWidth" Value="0"/>
      <Setter Property="Margin" Value="0,-5"/>
      <Setter Property="VerticalAlignment" Value="Center"/>
      <Setter Property="IsThumbToolTipEnabled" Value="False"/>
    </Style>
    <Style x:Key="Check" TargetType="CheckBox">
      <Setter Property="MinWidth" Value="0"/>
      <Setter Property="MinHeight" Value="32"/>
      <Setter Property="Margin" Value="0,-4"/>
      <Setter Property="Padding" Value="6,0,0,0"/>
      <Setter Property="FontSize" Value="12"/>
      <Setter Property="AllowFocusOnInteraction" Value="False"/>
    </Style>
    <Style x:Key="OverPicture" TargetType="Border">
      <Setter Property="Margin" Value="8"/>
      <Setter Property="Padding" Value="10,4,10,5"/>
      <Setter Property="BorderThickness" Value="1"/>
      <Setter Property="Background" Value="{ThemeResource SystemControlBackgroundChromeMediumLowBrush}"/>
      <Setter Property="BorderBrush" Value="{ThemeResource SystemControlForegroundChromeHighBrush}"/>
      <Setter Property="IsHitTestVisible" Value="False"/>
      <Setter Property="Visibility" Value="Collapsed"/>
    </Style>
    <Style x:Key="EndOfGif" TargetType="Thumb">
      <Setter Property="Width" Value="20"/>
      <Setter Property="Margin" Value="0,0,0,14"/>
      <Setter Property="IsTabStop" Value="True"/>
      <Setter Property="UseSystemFocusVisuals" Value="True"/>
      <Setter Property="FocusVisualMargin" Value="0"/>
      <Setter Property="ManipulationMode" Value="None"/>
      <Setter Property="Template">
        <Setter.Value>
          <ControlTemplate TargetType="Thumb">
            <Grid Background="Transparent">
              <Rectangle Width="5" RadiusX="1" RadiusY="1" Margin="4,0"
                         HorizontalAlignment="{TemplateBinding HorizontalContentAlignment}"
                         Fill="{ThemeResource SystemControlHighlightAccentBrush}"/>
            </Grid>
          </ControlTemplate>
        </Setter.Value>
      </Setter>
    </Style>)";

constexpr View Problem = LR"(
  <Grid x:Name="Problem" Grid.Row="2" Visibility="Collapsed" Padding="10,3,3,3"
        Background="{ThemeResource SystemControlBackgroundListLowBrush}">
    <Grid.ColumnDefinitions>
      <ColumnDefinition Width="Auto"/>
      <ColumnDefinition/>
      <ColumnDefinition Width="Auto"/>
    </Grid.ColumnDefinitions>
    <FontIcon Glyph="&#xE783;" FontSize="16" Foreground="{ThemeResource SystemControlErrorTextForegroundBrush}"/>
    <TextBlock x:Name="ProblemWords" Grid.Column="1" Style="{StaticResource Plain}" Margin="10,0" TextWrapping="Wrap"/>
    <Button x:Name="CloseProblem" Grid.Column="2" Style="{StaticResource Flat}">
      <FontIcon Glyph="&#xE711;" FontSize="12" IsTextScaleFactorEnabled="False"/>
    </Button>
  </Grid>)";

constexpr View Picture = LR"(
    <Grid Grid.Column="1" Background="{ThemeResource SystemControlBackgroundChromeMediumBrush}">
      <Border x:Name="PicturePlace">
        <Grid x:Name="Ground" Background="Transparent" ManipulationMode="None">
          <Canvas x:Name="Room" Margin="16">
            <Image x:Name="Shown" Stretch="Fill" AutomationProperties.AccessibilityView="Raw"/>
            <Polyline x:Name="Stroke" StrokeLineJoin="Round" StrokeStartLineCap="Round" StrokeEndLineCap="Round"
                      Stroke="{ThemeResource SystemControlHighlightAccentBrush}" Opacity="0.5"/>
            <Canvas x:Name="Hiding" IsHitTestVisible="False" Visibility="Collapsed">
              <Rectangle Stroke="White"/>
              <Rectangle Stroke="{ThemeResource SystemControlHighlightAccentBrush}"/>
              <Rectangle Stroke="Black"/>
            </Canvas>
            <Canvas x:Name="Marks"/>
            <Ellipse x:Name="BrushEdge" StrokeThickness="1" Stroke="White" IsHitTestVisible="False" Visibility="Collapsed"/>
            <Ellipse x:Name="BrushOuterEdge" StrokeThickness="1" Stroke="Black" IsHitTestVisible="False" Visibility="Collapsed"/>
            <Canvas x:Name="CropFrame"/>
          </Canvas>
        </Grid>
      </Border>
      <Border x:Name="Note" Style="{StaticResource OverPicture}" VerticalAlignment="Top" HorizontalAlignment="Center">
        <TextBlock x:Name="NoteWords" FontSize="12" TextWrapping="Wrap"/>
      </Border>
      <Border x:Name="Progress" Style="{StaticResource OverPicture}" VerticalAlignment="Bottom" HorizontalAlignment="Right">
        <StackPanel Orientation="Horizontal">
          <ProgressRing x:Name="ProgressRing" Width="16" Height="16" Margin="0,0,8,0"/>
          <TextBlock x:Name="ProgressWords" FontSize="12"/>
        </StackPanel>
      </Border>
    </Grid>)";

constexpr View Strip = LR"(
  <Grid x:Name="StripRow" Grid.Row="5">
    <ListView x:Name="Strip" SelectionMode="Extended" IsItemClickEnabled="False" Padding="0"
              CanDragItems="False" CanReorderItems="False" TabNavigation="Once" SingleSelectionFollowsFocus="True"
              ScrollViewer.HorizontalScrollMode="Enabled" ScrollViewer.HorizontalScrollBarVisibility="Auto"
              ScrollViewer.VerticalScrollMode="Disabled" ScrollViewer.VerticalScrollBarVisibility="Disabled"
              ScrollViewer.IsHorizontalRailEnabled="False" ScrollViewer.ZoomMode="Disabled">
      <ListView.ItemsPanel>
        <ItemsPanelTemplate><ItemsStackPanel Orientation="Horizontal" CacheLength="1"/></ItemsPanelTemplate>
      </ListView.ItemsPanel>
      <ListView.ItemContainerTransitions><TransitionCollection/></ListView.ItemContainerTransitions>
      <ListView.ItemContainerStyle>
        <Style TargetType="ListViewItem">
          <Setter Property="Width" Value="74"/>
          <Setter Property="MinWidth" Value="0"/>
          <Setter Property="MinHeight" Value="0"/>
          <Setter Property="Padding" Value="3,2"/>
          <Setter Property="Margin" Value="0,0,0,14"/>
          <Setter Property="HorizontalContentAlignment" Value="Stretch"/>
          <Setter Property="VerticalContentAlignment" Value="Top"/>
        </Style>
      </ListView.ItemContainerStyle>
      <ListView.ItemTemplate>
        <DataTemplate>
          <Grid>
            <Grid.RowDefinitions>
              <RowDefinition Height="Auto"/>
              <RowDefinition Height="44"/>
              <RowDefinition Height="24"/>
              <RowDefinition Height="Auto"/>
              <RowDefinition Height="Auto"/>
            </Grid.RowDefinitions>
            <TextBlock FontSize="11" HorizontalAlignment="Center" AutomationProperties.AccessibilityView="Raw"
                       Opacity="{ThemeResource QuietInFrame}"/>
            <Image Grid.Row="1" Stretch="Uniform" HorizontalAlignment="Center" VerticalAlignment="Center"
                   AutomationProperties.AccessibilityView="Raw"/>
            <Rectangle Grid.Row="2" VerticalAlignment="Bottom" Opacity="0.5" Stroke="{ThemeResource EdgeOfBar}"
                       Fill="{ThemeResource SystemControlHighlightAccentBrush}"/>
            <Border Grid.Row="3" Opacity="{ThemeResource QuietInFrame}">
              <TextBlock FontSize="11" HorizontalAlignment="Center" AutomationProperties.AccessibilityView="Raw"/>
            </Border>
            <TextBlock Grid.Row="4" FontSize="11" HorizontalAlignment="Center" AutomationProperties.AccessibilityView="Raw"/>
          </Grid>
        </DataTemplate>
      </ListView.ItemTemplate>
      <ListView.Header>
        <Thumb x:Name="TrimStart" Style="{StaticResource EndOfGif}" HorizontalContentAlignment="Right"/>
      </ListView.Header>
      <ListView.Footer>
        <Thumb x:Name="TrimEnd" Style="{StaticResource EndOfGif}" HorizontalContentAlignment="Left"/>
      </ListView.Footer>
    </ListView>
    <Canvas x:Name="OverStrip" IsHitTestVisible="False" Margin="0,0,0,14">
      <Rectangle x:Name="CutBefore" Opacity="0.75" Fill="{ThemeResource ApplicationPageBackgroundThemeBrush}"/>
      <Rectangle x:Name="CutAfter" Opacity="0.75" Fill="{ThemeResource ApplicationPageBackgroundThemeBrush}"/>
      <Rectangle x:Name="HeldEnd" Width="5" RadiusX="1" RadiusY="1" Visibility="Collapsed"
                 Fill="{ThemeResource SystemControlHighlightAccentBrush}"/>
      <Rectangle x:Name="CurrentFrame" Height="2" Fill="{ThemeResource SystemControlHighlightAccentBrush}"/>
    </Canvas>
  </Grid>)";

Words commandRow() {
    using enum Command;
    const Words left = command(Undo) + command(Redo) + Line + command(Cut) + command(Copy) + command(Paste) + command(Duplicate) + command(Delete) + Line +
                       command(DeleteEveryOther, Shows::IconAndWords) + command(Reverse, Shows::IconAndWords) + command(PlayBackAndForth, Shows::IconAndWords, L"ToggleButton") +
                       Line + command(ShowChanges, Shows::IconAndWords, L"ToggleButton") + command(ShowPointer, Shows::IconAndWords, L"ToggleButton");
    const Words save = L"<Button" + named(L"Save") +
                       L" Style=\"{StaticResource AccentButtonStyle}\" MinHeight=\"28\" Padding=\"10,0\" Margin=\"4,0,0,0\" FontSize=\"12\" BorderThickness=\"0\""
                       L" FocusVisualMargin=\"0\" AllowFocusOnInteraction=\"False\"><StackPanel Orientation=\"Horizontal\" Spacing=\"6\">" +
                       markupOf(iconOf(Save)) + L"<TextBlock" + named(L"SaveWords") + L" VerticalAlignment=\"Center\"/></StackPanel></Button>";
    return L"<Grid" + named(L"CommandRow") + L" Padding=\"4,2\"><Grid.ColumnDefinitions><ColumnDefinition Width=\"Auto\"/><ColumnDefinition/><ColumnDefinition Width=\"Auto\"/></Grid.ColumnDefinitions>" +
           bar(left) + bar(command(CopyGif, Shows::IconAndWords) + command(SaveAs, Shows::IconAndWords) + save, L" Grid.Column=\"2\"") + L"</Grid>";
}

// A small window or large text can leave too little room, and then the row scrolls.
Words optionsRow() {
    return L"<Grid" + named(L"OptionsRow") +
           L" Grid.Row=\"1\" MinHeight=\"30\" Padding=\"10,0\" BorderThickness=\"0,1\" BorderBrush=\"{ThemeResource SystemControlForegroundBaseLowBrush}\""
           L" Background=\"{ThemeResource SystemControlBackgroundChromeMediumLowBrush}\">"
           L"<Grid.ColumnDefinitions><ColumnDefinition/><ColumnDefinition Width=\"Auto\"/></Grid.ColumnDefinitions>"
           L"<ScrollViewer" + named(L"OptionsPlace") + L" HorizontalScrollMode=\"Auto\" HorizontalScrollBarVisibility=\"Hidden\" VerticalScrollMode=\"Disabled\""
           L" VerticalScrollBarVisibility=\"Disabled\" ZoomMode=\"Disabled\" IsTabStop=\"False\">" + options() + L"</ScrollViewer>" +
           quiet(L"ToolHelp", L" Grid.Column=\"1\" Margin=\"16,0,0,0\"") + L"</Grid>";
}

Words middleRow() {
    return L"<Grid Grid.Row=\"3\"><Grid.ColumnDefinitions><ColumnDefinition Width=\"Auto\"/><ColumnDefinition/><ColumnDefinition Width=\"Auto\"/></Grid.ColumnDefinitions>"
           L"<ScrollViewer" + named(L"ToolsPlace") + L" VerticalScrollBarVisibility=\"Hidden\" IsTabStop=\"False\">" + tools() + L"</ScrollViewer>" + Words(Picture) +
           L"<ScrollViewer" + named(L"Panel") + L" Grid.Column=\"2\" VerticalScrollBarVisibility=\"Auto\" HorizontalScrollMode=\"Disabled\" IsTabStop=\"False\">"
           L"<StackPanel>" + panel() + L"</StackPanel></ScrollViewer></Grid>";
}

Words playingRow() {
    using enum Command;
    const Words raw = L" AutomationProperties.AccessibilityView=\"Raw\"";
    // As wide as it gets, or everything beside it would move while the GIF plays.
    const auto steady = [&](View name, View widest) {
        return L"<Grid" + named(Words(name) + L"Place") + L" VerticalAlignment=\"Center\"><TextBlock" + named(widest) + L" FontSize=\"12\" Opacity=\"0\"" + raw + L"/><TextBlock" + named(name) + L" FontSize=\"12\"/></Grid>";
    };
    const Words buttons = command(FirstFrame) + command(PreviousFrame) + command(Play) + command(NextFrame) + command(LastFrame) + Line;
    const Words words = L"<StackPanel Grid.Column=\"1\" Orientation=\"Horizontal\" Spacing=\"16\" Margin=\"4,0,0,0\">" + steady(L"Position", L"WidestPosition") +
                        steady(L"Moment", L"WidestMoment") + quiet(L"Chosen") + L"</StackPanel>";
    const Words right = command(SelectAll) + Line + button(L"Button", L"SmallerFrames", {.letter = 0xE738}, Shows::Icon) +
                        L"<Slider" + named(L"StripSize") + L" Style=\"{StaticResource DenseSlider}\" Width=\"90\"/>" +
                        button(L"Button", L"LargerFrames", {.letter = 0xE710}, Shows::Icon);
    return L"<Grid" + named(L"PlayingRow") +
           L" Grid.Row=\"4\" MinHeight=\"32\" Padding=\"4,1\" BorderThickness=\"0,1,0,0\" BorderBrush=\"{ThemeResource SystemControlForegroundBaseLowBrush}\">"
           L"<Grid.ColumnDefinitions><ColumnDefinition Width=\"Auto\"/><ColumnDefinition/><ColumnDefinition Width=\"Auto\"/></Grid.ColumnDefinitions>" +
           bar(buttons) + words + bar(right, L" Grid.Column=\"2\"") + L"</Grid>";
}

Words statusRow() {
    const Words raw = L" AutomationProperties.AccessibilityView=\"Raw\"";
    const auto plain = [&](View name, View more = {}) {
        return L"<TextBlock" + named(name) + L" Style=\"{StaticResource Plain}\"" + raw + Words(more) + L"/>";
    };
    return L"<Grid" + named(L"StatusRow") +
           L" Grid.Row=\"6\" MinHeight=\"24\" Padding=\"10,0,2,0\" BorderThickness=\"0,1,0,0\" BorderBrush=\"{ThemeResource SystemControlForegroundBaseLowBrush}\""
           L" Background=\"{ThemeResource SystemControlBackgroundChromeMediumLowBrush}\">"
           L"<Grid.ColumnDefinitions><ColumnDefinition/><ColumnDefinition Width=\"Auto\"/></Grid.ColumnDefinitions>"
           L"<Grid" + named(L"Finished") + L" HorizontalAlignment=\"Left\" VerticalAlignment=\"Center\"><StackPanel Orientation=\"Horizontal\" Spacing=\"18\">" +
           plain(L"PixelsOfGif") + plain(L"RateOfGif") + plain(L"FramesOfGif") + plain(L"LengthOfGif") + plain(L"ColorsOfGif") +
           L"<StackPanel Orientation=\"Horizontal\" Spacing=\"5\">" + plain(L"SizeOfGif", L" FontWeight=\"SemiBold\"") + quiet(L"SizeAsRecorded", raw) +
           L"</StackPanel></StackPanel></Grid>"
           L"<StackPanel Grid.Column=\"1\" Orientation=\"Horizontal\" Spacing=\"14\" Margin=\"18,0,0,0\">" + quiet(L"PointPlace", raw + L" MinWidth=\"96\" TextAlignment=\"Right\" Opacity=\"0\"") +
           L"<StackPanel" + named(L"PointColor") + L" Opacity=\"0\" Orientation=\"Horizontal\" Spacing=\"6\">"
           L"<Border" + named(L"PointColorShown") + L" Width=\"12\" Height=\"12\" VerticalAlignment=\"Center\"/>" + plain(L"PointColorWords") + L"</StackPanel>" +
           L"<Button" + named(L"ZoomPercent") + L" Style=\"{StaticResource FlatWithWords}\" MinHeight=\"22\" MinWidth=\"52\"/></StackPanel></Grid>";
}

}  // namespace

std::span<const CommandPart> commandParts() noexcept { return Commands; }

std::span<const ToolPart> toolParts() noexcept { return Tools; }

std::span<const SettingPart> settingParts() noexcept { return Settings; }

std::wstring windowMarkup() {
    const Words rows = L"<Grid.RowDefinitions><RowDefinition Height=\"Auto\"/><RowDefinition Height=\"Auto\"/><RowDefinition Height=\"Auto\"/><RowDefinition/>"
                       L"<RowDefinition Height=\"Auto\"/><RowDefinition Height=\"Auto\"/><RowDefinition Height=\"Auto\"/></Grid.RowDefinitions>";
    return L"<Grid xmlns=\"http://schemas.microsoft.com/winfx/2006/xaml/presentation\" xmlns:x=\"http://schemas.microsoft.com/winfx/2006/xaml\">"
           L"<Grid.Resources><ResourceDictionary>" + windowThemes() + Words(Styles) + headingStyle() + L"</ResourceDictionary></Grid.Resources>" + rows + commandRow() + optionsRow() +
           Words(Problem) + middleRow() + playingRow() + Words(Strip) + statusRow() + L"</Grid>";
}

}  // namespace snip::recorder::editor

#include "editing/window/Markup.h"

#include <algorithm>
#include <string_view>
#include <utility>

namespace snip::editing::markup {

using Words = std::wstring;
using View = std::wstring_view;

namespace {

constexpr int MiddleRow = 3;  // takes all the room that the others leave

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

// Of words after an icon. The Spacing of a StackPanel would stay where the words are left out.
constexpr View Beside = L" Margin=\"6,0,0,0\"";

}  // namespace

Words named(View name) { return L" x:Name=\"" + Words(name) + L"\""; }

// `kind` is Button or ToggleButton.
Words button(View kind, View name, const Icon& icon, Shows shows, View more) {
    Words inside = shows == Shows::Words ? Words{} : markupOf(icon);
    if (shows != Shows::Icon) {
        inside += L"<TextBlock" + named(Words(name) + L"Words") + Words(shows == Shows::IconAndWords ? Beside : View{}) + L" VerticalAlignment=\"Center\"/>";
        inside = L"<StackPanel Orientation=\"Horizontal\">" + inside + L"</StackPanel>";
    }
    const Words style = shows == Shows::Icon ? L"Flat" : L"FlatWithWords";
    return L"<" + Words(kind) + named(name) + L" Style=\"{StaticResource " + style + L"}\"" + Words(more) + L">" + inside + L"</" + Words(kind) + L">";
}

const std::wstring Line = L"<Rectangle Width=\"1\" Height=\"18\" Margin=\"4,0\" Fill=\"{ThemeResource SystemControlForegroundBaseLowBrush}\"/>";

Words bar(View inside, View more) {
    return L"<StackPanel Orientation=\"Horizontal\" XYFocusKeyboardNavigation=\"Enabled\" TabFocusNavigation=\"Once\"" + Words(more) + L">" +
           Words(inside) + L"</StackPanel>";
}

// Two beside each other.
Words tools(std::span<const ToolPart> parts, std::span<const std::size_t> groups, View after) {
    Words all;
    std::size_t first = 0;
    for (const std::size_t count : groups) {
        if (first > 0) {
            all += L"<Rectangle Height=\"1\" Margin=\"2,4\" Fill=\"{ThemeResource SystemControlForegroundBaseLowBrush}\"/>";
        }
        for (std::size_t i = first; i < first + count; i += 2) {
            Words pair;
            for (std::size_t each = i; each < std::min(i + 2, first + count); ++each) {
                pair += button(L"ToggleButton", parts[each].name, iconOf(parts[each].tool), Shows::Icon);
            }
            all += L"<StackPanel Orientation=\"Horizontal\">" + pair + L"</StackPanel>";
        }
        first += count;
    }
    return L"<StackPanel" + named(L"Tools") + L" XYFocusKeyboardNavigation=\"Enabled\" TabFocusNavigation=\"Once\" Padding=\"2,4\">" + all + Words(after) +
           L"</StackPanel>";
}

// ---- Settings ----

Words label(const SettingPart& part, View more) {
    return L"<TextBlock" + named(Words(part.name) + L"Label") + L" Style=\"{StaticResource Quiet}\" AutomationProperties.AccessibilityView=\"Raw\"" +
           Words(more) + L"/>";
}

// The number, and after it what it is in.
Words boxOf(const SettingPart& part) {
    const Words name = part.name;
    const Words unit = quiet(name + L"Unit", L" HorizontalAlignment=\"Right\" Margin=\"0,0,6,0\" IsHitTestVisible=\"False\" AutomationProperties.AccessibilityView=\"Raw\"");
    return L"<TextBox" + named(name) + L" Style=\"{StaticResource Box}\"/>" + (part.hasUnit ? unit : Words{});
}

Words control(const SettingPart& part, View more) {
    const Words name = part.name;
    const Words width = part.width == 0 ? Words{} : L" Width=\"" + std::to_wstring(part.width) + L"\"";
    if (part.kind == SettingKind::List) {
        return L"<ComboBox" + named(name) + L" Style=\"{StaticResource DenseList}\"" + width + Words(more) + L"/>";
    }
    Words box = boxOf(part);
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

Words row(View name, View words, View inside) {
    return L"<Grid" + named(Words(name) + L"Row") + L" MinHeight=\"26\"><Grid.ColumnDefinitions><ColumnDefinition Width=\"Auto\"/><ColumnDefinition/></Grid.ColumnDefinitions>"
           L"<Grid.RowDefinitions><RowDefinition/><RowDefinition Height=\"Auto\"/></Grid.RowDefinitions>" +
           Words(words) + L"<Grid" + named(Words(name) + L"Holder") + L" Grid.Column=\"1\" VerticalAlignment=\"Center\">" + Words(inside) + L"</Grid></Grid>";
}

Words row(const SettingPart& part, View beside) {
    const Words inside = control(part);
    return row(part.name, label(part), beside.empty() ? inside : L"<StackPanel Orientation=\"Horizontal\" Spacing=\"8\">" + inside + Words(beside) + L"</StackPanel>");
}

Words group(const wchar_t* title, View rows, View atTheRight) {
    const Words name = title;
    return L"<StackPanel Padding=\"10,0,12,6\" BorderThickness=\"0,0,0,1\" BorderBrush=\"{ThemeResource SystemControlForegroundBaseLowBrush}\"><Grid>"
           L"<ToggleButton" + named(name + L"Header") + L" Style=\"{StaticResource Heading}\"><StackPanel Orientation=\"Horizontal\" Spacing=\"6\">"
           L"<FontIcon" + named(name + L"Arrow") + L" FontSize=\"10\" IsTextScaleFactorEnabled=\"False\"/>"
           L"<TextBlock" + named(name + L"Words") + L" FontWeight=\"SemiBold\" VerticalAlignment=\"Center\"/></StackPanel></ToggleButton>" + Words(atTheRight) +
           L"</Grid><StackPanel" + named(name + L"Rows") + L">" + Words(rows) + L"</StackPanel></StackPanel>";
}

Words quiet(View name, View more) { return L"<TextBlock" + named(name) + L" Style=\"{StaticResource Quiet}\"" + Words(more) + L"/>"; }

// ---- The row for the tool, above the picture ----

Words some(View name, View inside) {
    return L"<StackPanel" + named(name) + L" Orientation=\"Horizontal\" Spacing=\"6\" HorizontalAlignment=\"Left\" VerticalAlignment=\"Center\">" + Words(inside) + L"</StackPanel>";
}

Words labeled(const SettingPart& part) { return label(part) + control(part); }

// Its box comes first here, since the slider is the less exact of the two.
Words boxAndSlider(const SettingPart& part) {
    const Words name = part.name;
    return label(part) + L"<Grid" + named(name + L"Place") + L" Width=\"" + std::to_wstring(part.width) + L"\">" + boxOf(part) + L"</Grid><Slider" + named(name + L"Slider") + L" Style=\"{StaticResource DenseSlider}\" Width=\"90\"/>";
}

// A line goes through the color if there is none.
Words colorBox(View name) {
    const Words of(name);
    return quiet(of + L"Label", L" AutomationProperties.AccessibilityView=\"Raw\"") + L"<Button" + named(of + L"Choice") +
           L" Style=\"{StaticResource Flat}\" MinWidth=\"36\" MinHeight=\"24\" Margin=\"0,0,-4,0\"><StackPanel Orientation=\"Horizontal\" Spacing=\"4\"><Border" + named(of + L"Shown") +
           L" Width=\"16\" Height=\"16\" BorderThickness=\"1\" BorderBrush=\"{ThemeResource SystemControlForegroundBaseMediumBrush}\">"
           L"<Line" + named(of + L"None") + L" X1=\"0\" Y1=\"14\" X2=\"14\" Y2=\"0\" StrokeThickness=\"1\" Stroke=\"{ThemeResource SystemControlErrorTextForegroundBrush}\" Visibility=\"Collapsed\"/></Border>" +
           markupOf({.letter = 0xE70D}, 8) + L"</StackPanel></Button><Grid" + named(of + L"Place") + L" Width=\"74\"><TextBox" + named(of) + L" Style=\"{StaticResource Box}\"/></Grid>";
}

Words colorRow(View name) {
    const Words of(name);
    return bar(L"", named(of + L"Row")) + button(L"Button", of + L"Choice", {.letter = 0xE710}, Shows::Icon);
}

Words colorList(View name, int width) {
    const Words of(name);
    return quiet(of + L"Label", L" AutomationProperties.AccessibilityView=\"Raw\"") + L"<Button" + named(of + L"Choice") +
           L" Style=\"{StaticResource Flat}\" MinWidth=\"" + std::to_wstring(width) + L"\" MinHeight=\"22\" Padding=\"6,0,4,0\" BorderThickness=\"1\""
           L" HorizontalContentAlignment=\"Stretch\" BorderBrush=\"{ThemeResource SystemControlForegroundBaseMediumLowBrush}\""
           L" Background=\"{ThemeResource SystemControlBackgroundAltMediumLowBrush}\"><Grid ColumnSpacing=\"6\">"
           L"<Grid.ColumnDefinitions><ColumnDefinition Width=\"Auto\"/><ColumnDefinition/><ColumnDefinition Width=\"Auto\"/></Grid.ColumnDefinitions>"
           L"<Border" + named(of + L"Shown") + L" Width=\"12\" Height=\"12\" BorderThickness=\"1\" BorderBrush=\"{ThemeResource SystemControlForegroundBaseMediumBrush}\"/>"
           L"<TextBlock" + named(of + L"Words") + L" Grid.Column=\"1\" VerticalAlignment=\"Center\"/><Border Grid.Column=\"2\">" + markupOf({.letter = 0xE70D}, 10) + L"</Border></Grid></Button>";
}

Words zoomOptions() {
    return some(L"ZoomOptions", button(L"Button", L"ZoomFit", {.letter = 0xE9A6}, Shows::IconAndWords) + button(L"Button", L"ZoomReal", {}, Shows::Words) +
                                    button(L"Button", L"ZoomOut", {.letter = 0xE71F}, Shows::Icon) + button(L"Button", L"ZoomIn", {.letter = 0xE8A3}, Shows::Icon));
}

// It can open over the picture, so it lies above that. A small window or large text can leave too little room, and
// then the row scrolls. Where each group stands is up to ToolOptions, since it depends on how many have room beside
// each other.
Words optionsRow(View groups, View atTheRight) {
    const Words rows = L"<RowDefinition Height=\"Auto\"/><RowDefinition Height=\"Auto\"/><RowDefinition Height=\"Auto\"/><RowDefinition/>";
    return L"<Grid" + named(L"OptionsRow") +
           L" Grid.Row=\"1\" Canvas.ZIndex=\"1\" Padding=\"10,0\" BorderThickness=\"0,1\" BorderBrush=\"{ThemeResource SystemControlForegroundBaseLowBrush}\""
           L" Background=\"{ThemeResource SystemControlBackgroundChromeMediumLowBrush}\">"
           L"<Grid.ColumnDefinitions><ColumnDefinition/><ColumnDefinition Width=\"Auto\"/><ColumnDefinition Width=\"Auto\"/></Grid.ColumnDefinitions>"
           L"<ScrollViewer" + named(L"OptionsPlace") + L" HorizontalScrollMode=\"Auto\" HorizontalScrollBarVisibility=\"Hidden\" VerticalScrollMode=\"Disabled\""
           L" VerticalScrollBarVisibility=\"Disabled\" ZoomMode=\"Disabled\" IsTabStop=\"False\"><Grid" + named(L"Options") +
           L" VerticalAlignment=\"Center\"><Grid.RowDefinitions>" + rows + L"</Grid.RowDefinitions>"
           L"<ContentControl" + named(L"ToolIcon") + L" IsTabStop=\"False\" HorizontalAlignment=\"Left\" VerticalAlignment=\"Center\" AutomationProperties.AccessibilityView=\"Raw\"/>"
           L"<TextBlock" + named(L"ToolWords") + L" FontWeight=\"SemiBold\" HorizontalAlignment=\"Left\" VerticalAlignment=\"Center\"/>" +
           Words(groups) + L"</Grid></ScrollViewer>" + quiet(L"ToolHelp", L" Grid.Column=\"1\" Margin=\"16,0,0,0\"") + Words(atTheRight) + L"</Grid>";
}

// ---- The rest ----

Words saveButton(const Icon& icon) {
    return L"<Button" + named(L"Save") +
           L" Style=\"{StaticResource AccentButtonStyle}\" MinHeight=\"28\" Padding=\"10,0\" Margin=\"4,0,0,0\" FontSize=\"12\" BorderThickness=\"0\""
           L" FocusVisualMargin=\"0\" AllowFocusOnInteraction=\"False\"><StackPanel Orientation=\"Horizontal\">" +
           markupOf(icon) + L"<TextBlock" + named(L"SaveWords") + Words(Beside) + L" VerticalAlignment=\"Center\"/></StackPanel></Button>";
}

Words commandRow(View left, View right) {
    return L"<Grid" + named(L"CommandRow") + L" Padding=\"4,2\"><Grid.ColumnDefinitions><ColumnDefinition Width=\"Auto\"/><ColumnDefinition/><ColumnDefinition Width=\"Auto\"/></Grid.ColumnDefinitions>" +
           bar(left) + bar(right, L" Grid.Column=\"2\"") + L"</Grid>";
}

// `under` and `over` lie below and above the marks, on the picture, and `around` over all of it.
Words picture(View under, View over, View around) {
    return LR"(
    <Grid Grid.Column="1" Background="{ThemeResource SystemControlBackgroundChromeMediumBrush}">
      <Border x:Name="PicturePlace">
        <Grid x:Name="Ground" Background="Transparent" ManipulationMode="None">
          <Canvas x:Name="Room" Margin="16">
            <Image x:Name="Shown" Stretch="Fill" AutomationProperties.AccessibilityView="Raw"/>)" + Words(under) + LR"(
            <Canvas x:Name="Marks"/>)" + Words(over) + LR"(
            <Ellipse x:Name="BrushEdge" StrokeThickness="1" Stroke="White" IsHitTestVisible="False" Visibility="Collapsed"/>
            <Ellipse x:Name="BrushOuterEdge" StrokeThickness="1" Stroke="Black" IsHitTestVisible="False" Visibility="Collapsed"/>
            <Canvas x:Name="CropFrame"/>
          </Canvas>
        </Grid>
      </Border>)" + Words(around) + L"</Grid>";
}

Words middleRow(View tools, View picture, View panel) {
    return L"<Grid Grid.Row=\"3\"><Grid.ColumnDefinitions><ColumnDefinition Width=\"Auto\"/><ColumnDefinition/><ColumnDefinition Width=\"Auto\"/></Grid.ColumnDefinitions>"
           L"<ScrollViewer" + named(L"ToolsPlace") + L" VerticalScrollBarVisibility=\"Hidden\" IsTabStop=\"False\">" + Words(tools) + L"</ScrollViewer>" + Words(picture) +
           L"<ScrollViewer" + named(L"Panel") + L" Grid.Column=\"2\" VerticalScrollBarVisibility=\"Auto\" HorizontalScrollMode=\"Disabled\" IsTabStop=\"False\">"
           L"<StackPanel>" + Words(panel) + L"</StackPanel></ScrollViewer></Grid>";
}

Words plain(View name, View more) {
    return L"<TextBlock" + named(name) + L" Style=\"{StaticResource Plain}\" AutomationProperties.AccessibilityView=\"Raw\"" + Words(more) + L"/>";
}

Words statusRow(int row, View finished, View atTheRight) {
    return L"<Grid" + named(L"StatusRow") + L" Grid.Row=\"" + std::to_wstring(row) +
           L"\" MinHeight=\"24\" Padding=\"10,0,2,0\" BorderThickness=\"0,1,0,0\" BorderBrush=\"{ThemeResource SystemControlForegroundBaseLowBrush}\""
           L" Background=\"{ThemeResource SystemControlBackgroundChromeMediumLowBrush}\">"
           L"<Grid.ColumnDefinitions><ColumnDefinition/><ColumnDefinition Width=\"Auto\"/></Grid.ColumnDefinitions>"
           L"<Grid" + named(L"Finished") + L" HorizontalAlignment=\"Left\" VerticalAlignment=\"Center\"><StackPanel Orientation=\"Horizontal\" Spacing=\"18\">" +
           Words(finished) + L"</StackPanel></Grid>"
           L"<StackPanel Grid.Column=\"1\" Orientation=\"Horizontal\" Spacing=\"14\" Margin=\"18,0,0,0\">" +
           quiet(L"PointPlace", L" AutomationProperties.AccessibilityView=\"Raw\" MinWidth=\"96\" TextAlignment=\"Right\" Opacity=\"0\"") +
           L"<StackPanel" + named(L"PointColor") + L" Opacity=\"0\" Orientation=\"Horizontal\" Spacing=\"6\">"
           L"<Border" + named(L"PointColorShown") + L" Width=\"12\" Height=\"12\" VerticalAlignment=\"Center\"/>" + plain(L"PointColorWords") + L"</StackPanel>" +
           Words(atTheRight) + L"</StackPanel></Grid>";
}

Words zoomPercent() { return L"<Button" + named(L"ZoomPercent") + L" Style=\"{StaticResource FlatWithWords}\" MinHeight=\"22\" MinWidth=\"52\"/>"; }

Words window(View moreStyles, int rows, View above, View below) {
    Words heights;
    for (int row = 0; row < rows; ++row) {
        heights += row == MiddleRow ? L"<RowDefinition/>" : L"<RowDefinition Height=\"Auto\"/>";
    }
    return L"<Grid xmlns=\"http://schemas.microsoft.com/winfx/2006/xaml/presentation\" xmlns:x=\"http://schemas.microsoft.com/winfx/2006/xaml\">"
           L"<Grid.Resources><ResourceDictionary>" + windowThemes() + Words(Styles) + headingStyle() + Words(moreStyles) +
           L"</ResourceDictionary></Grid.Resources><Grid.RowDefinitions>" + heights + L"</Grid.RowDefinitions>" + Words(above) + Words(Problem) + Words(below) + L"</Grid>";
}

}  // namespace snip::editing::markup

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
    {Command::AddPicture, L"AddPicture"},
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

using editing::Number;
using editing::Short;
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
    {Setting::Hue, L"Hue", SettingKind::Slider, Number},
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

using namespace editing::markup;
using editing::markup::labeled;
using editing::markup::row;
using Words = std::wstring;

const wchar_t* nameOf(Command command) { return std::ranges::find(Commands, command, &CommandPart::command)->name; }

// ---- Buttons ----

Words command(Command which, Shows shows = Shows::Icon, View kind = L"Button", View more = {}) {
    return button(kind, nameOf(which), iconOf(which), shows, more);
}

const SettingPart& partOf(Setting setting) { return *std::ranges::find(Settings, setting, &SettingPart::setting); }
Words row(Setting setting, View beside = {}) { return row(partOf(setting), beside); }
Words labeled(Setting setting) { return labeled(partOf(setting)); }

Words panel() {
    const auto step = [](View name, wchar_t letter) {
        return L"<RepeatButton" + named(name) + L" Style=\"{StaticResource Flat}\" MinWidth=\"24\" MinHeight=\"22\" Interval=\"50\">" + markupOf({.letter = letter}, 12) + L"</RepeatButton>";
    };
    const Words checkBox = L"<CheckBox" + named(L"Sharp") + L" Style=\"{StaticResource Check}\"><TextBlock" + named(L"SharpWords") + L" TextWrapping=\"Wrap\"/></CheckBox>";
    const Words pixels = L"<StackPanel Orientation=\"Horizontal\" Spacing=\"6\">" + control(partOf(Setting::Width)) +
                         L"<TextBlock Text=\"x\" Style=\"{StaticResource Quiet}\" AutomationProperties.AccessibilityView=\"Raw\"/>" + control(partOf(Setting::Height)) +
                         command(Command::KeepShape, Shows::Icon, L"ToggleButton", L" MinWidth=\"24\" MinHeight=\"22\"") + L"</StackPanel>";
    const Words raw = L" AutomationProperties.AccessibilityView=\"Raw\"";
    return group(L"Time", row(Setting::Rate, quiet(L"TimeOfEach", raw)) + row(Setting::Speed, quiet(L"TimeOfAll", raw)) +
                              row(Setting::Delay, L"<StackPanel Orientation=\"Horizontal\">" + step(L"Shorter", 0xE738) + step(L"Longer", 0xE710) + L"</StackPanel>") +
                              row(Setting::Repeats)) +
           group(L"Size", row(L"Pixels", quiet(L"PixelsLabel", raw), pixels) + row(Setting::Scale) + row(L"Sharp", quiet(L"SharpLabel", raw), checkBox)) +
           group(L"Colors", row(Setting::Colors) + row(Setting::MostColors) + row(Setting::Dithering) + row(Setting::DitheringAmount) + row(Setting::IgnoredChanges)) +
           group(L"Picture", row(Setting::Brightness) + row(Setting::Contrast) + row(Setting::Saturation) + row(Setting::Hue),
                 command(Command::ResetPicture, Shows::Words, L"Button", L" MinHeight=\"24\" HorizontalAlignment=\"Right\""));
}

// ---- The row for the tool, above the picture ----

Words options() {
    const Words chosen = Line + L"<CheckBox" + named(L"OnlyChosen") + L" Style=\"{StaticResource Check}\"><TextBlock" + named(L"OnlyChosenWords") + L"/></CheckBox>";
    return zoomOptions() + some(L"CropPlaceOptions", labeled(Setting::CropLeft) + labeled(Setting::CropTop)) +
           some(L"CropSizeOptions", labeled(Setting::CropWidth) + labeled(Setting::CropHeight)) +
           some(L"CropOptions", Line + command(Command::ApplyCrop, Shows::IconAndWords) + command(Command::CancelCrop, Shows::IconAndWords)) +
           some(L"BrushOptions", boxAndSlider(partOf(Setting::Brush))) + some(L"ColorOptions", colorBox(L"Color")) + some(L"GroundOptions", colorBox(L"Fill")) +
           some(L"ThicknessOptions", labeled(Setting::Thickness)) + some(L"TextSizeOptions", labeled(Setting::TextSize)) +
           some(L"OpacityOptions", labeled(Setting::Opacity)) + some(L"CornerOptions", labeled(Setting::Corner)) + some(L"ChosenOptions", chosen) +
           some(L"KeptOptions", Line + labeled(Setting::KeptPicture));
}

// ---- The rest ----

constexpr View EndOfGif = LR"(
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

constexpr View InPicture = LR"(
            <Polyline x:Name="Stroke" StrokeLineJoin="Round" StrokeStartLineCap="Round" StrokeEndLineCap="Round"
                      Stroke="{ThemeResource SystemControlHighlightAccentBrush}" Opacity="0.5"/>
            <Canvas x:Name="Hiding" IsHitTestVisible="False" Visibility="Collapsed">
              <Rectangle Stroke="White"/>
              <Rectangle Stroke="{ThemeResource SystemControlHighlightAccentBrush}"/>
              <Rectangle Stroke="Black"/>
            </Canvas>)";

constexpr View OverPicture = LR"(
      <Border x:Name="Note" Style="{StaticResource OverPicture}" VerticalAlignment="Top" HorizontalAlignment="Center">
        <TextBlock x:Name="NoteWords" FontSize="12" TextWrapping="Wrap"/>
      </Border>
      <Border x:Name="Progress" Style="{StaticResource OverPicture}" VerticalAlignment="Bottom" HorizontalAlignment="Right">
        <StackPanel Orientation="Horizontal">
          <ProgressRing x:Name="ProgressRing" Width="16" Height="16" Margin="0,0,8,0"/>
          <TextBlock x:Name="ProgressWords" FontSize="12"/>
        </StackPanel>
      </Border>)";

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

Words commands() {
    using enum Command;
    const Words left = command(Undo) + command(Redo) + Line + command(Cut) + command(Copy) + command(Paste) + command(Duplicate) + command(Delete) + Line +
                       command(DeleteEveryOther, Shows::IconAndWords) + command(Reverse, Shows::IconAndWords) + command(PlayBackAndForth, Shows::IconAndWords, L"ToggleButton") +
                       Line + command(ShowChanges, Shows::IconAndWords, L"ToggleButton") + command(ShowPointer, Shows::IconAndWords, L"ToggleButton");
    return commandRow(left, command(CopyGif, Shows::IconAndWords) + command(SaveAs, Shows::IconAndWords) + saveButton(iconOf(Save)));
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

Words status() {
    return statusRow(6, plain(L"PixelsOfGif") + plain(L"RateOfGif") + plain(L"FramesOfGif") + plain(L"LengthOfGif") + plain(L"ColorsOfGif") +
                            L"<StackPanel Orientation=\"Horizontal\" Spacing=\"5\">" + plain(L"SizeOfGif", L" FontWeight=\"SemiBold\"") +
                            quiet(L"SizeAsRecorded", L" AutomationProperties.AccessibilityView=\"Raw\"") + L"</StackPanel>",
                     zoomPercent());
}

}  // namespace

std::span<const CommandPart> commandParts() noexcept { return Commands; }

std::span<const ToolPart> toolParts() noexcept { return Tools; }

std::span<const SettingPart> settingParts() noexcept { return Settings; }

std::wstring windowMarkup() {
    constexpr int Rows = 7;
    constexpr std::size_t ToolGroups[] = {4, 4, 8};
    const Words addPicture = command(Command::AddPicture, Shows::Icon, L"Button", L" HorizontalAlignment=\"Left\"");
    const Words middle = middleRow(tools(Tools, ToolGroups, addPicture), picture(InPicture, {}, OverPicture), panel());
    return window(EndOfGif, Rows, commands() + optionsRow(options()), middle + playingRow() + Words(Strip) + status());
}

}  // namespace snip::recorder::editor

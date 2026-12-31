#include "draw/EasyMarkup.h"

#include "text/Text.h"

#include <string_view>

namespace snip::draw {
namespace {

// The two buttons beside Windows' pens look and answer as the pens do, but Windows has none that could stand there.
std::wstring besidePens(std::wstring_view control, std::wstring_view checked) {
    const std::wstring over =
        LR"x(<VisualState.Setters>
              <Setter Target="Root.(RevealBrush.State)" Value="PointerOver"/>
              <Setter Target="Root.Background" Value="{ThemeResource InkToolbarButtonBackgroundPointerOver}"/>
              <Setter Target="Line.BorderBrush" Value="{ThemeResource InkToolbarButtonBorderBrushPointerOver}"/>
              <Setter Target="Icon.Foreground" Value="{ThemeResource InkToolbarButtonForegroundPointerOver}"/>)x";
    const std::wstring down =
        LR"x(<VisualState.Setters>
              <Setter Target="Root.(RevealBrush.State)" Value="Pressed"/>
              <Setter Target="Root.Background" Value="{ThemeResource InkToolbarButtonBackgroundPressed}"/>
              <Setter Target="Line.BorderBrush" Value="{ThemeResource InkToolbarButtonBorderBrushPressed}"/>
              <Setter Target="Icon.Foreground" Value="{ThemeResource InkToolbarButtonForegroundPressed}"/>)x";
    const auto state = [](std::wstring_view name, const std::wstring& setters) {
        return LR"(<VisualState x:Name=")" + std::wstring(name) + LR"(">)" + setters + L"</VisualState.Setters></VisualState>";
    };
    std::wstring states = LR"(<VisualState x:Name="Normal"/>)" + state(L"PointerOver", over) + state(L"Pressed", down) +
                          state(L"Disabled", LR"(<VisualState.Setters><Setter Target="Icon.Foreground" Value="{ThemeResource InkToolbarButtonForegroundDisabled}"/>)");
    if (!checked.empty()) {
        states += state(L"Checked", L"<VisualState.Setters>" + std::wstring(checked)) + state(L"CheckedPointerOver", over + std::wstring(checked)) +
                  state(L"CheckedPressed", down + std::wstring(checked));
    }
    return LR"(<Setter Property="Background" Value="{ThemeResource InkToolbarButtonBackground}"/>
      <Setter Property="Foreground" Value="{ThemeResource InkToolbarButtonForeground}"/>
      <Setter Property="BorderBrush" Value="{ThemeResource InkToolbarButtonBorderBrush}"/>
      <Setter Property="BorderThickness" Value="{ThemeResource InkToolbarButtonBorderThemeThickness}"/>
      <Setter Property="FontFamily" Value="{ThemeResource SymbolThemeFontFamily}"/>
      <Setter Property="FontSize" Value="16"/>
      <Setter Property="UseSystemFocusVisuals" Value="True"/>
      <Setter Property="AllowFocusOnInteraction" Value="False"/>
      <Setter Property="Template"><Setter.Value>
        <ControlTemplate TargetType=")" +
           std::wstring(control) + LR"(">
          <Grid x:Name="Root" Width="40" Height="40" Background="{TemplateBinding Background}">
            <VisualStateManager.VisualStateGroups><VisualStateGroup x:Name="CommonStates">)" +
           states + LR"(</VisualStateGroup></VisualStateManager.VisualStateGroups>
            <ContentPresenter x:Name="Icon" Content="{TemplateBinding Content}" Foreground="{TemplateBinding Foreground}"
                              HorizontalAlignment="Center" VerticalAlignment="Center"/>
            <Border x:Name="Line" Margin="1,0" BorderBrush="{TemplateBinding BorderBrush}" BorderThickness="{TemplateBinding BorderThickness}"/>
            <Rectangle x:Name="Accent" Height="2" VerticalAlignment="Bottom" Opacity="0" Fill="{ThemeResource InkToolbarAccentColorThemeBrush}"/>
          </Grid>
        </ControlTemplate>
      </Setter.Value></Setter>)";
}

// New and its small arrow. While its menu is open both are dark.
constexpr wchar_t NewTemplate[] = LR"(
<ControlTemplate TargetType="SplitButton">
  <Grid x:Name="Root" Height="40">
    <Grid.Resources>
      <Style TargetType="Button">
        <Setter Property="Template"><Setter.Value>
          <ControlTemplate TargetType="Button">
            <Grid Background="{TemplateBinding Background}">
              <VisualStateManager.VisualStateGroups><VisualStateGroup x:Name="CommonStates">
                <VisualState x:Name="Normal"/>
                <VisualState x:Name="Disabled"><VisualState.Setters>
                  <Setter Target="Words.Foreground" Value="{ThemeResource SplitButtonForegroundDisabled}"/>
                </VisualState.Setters></VisualState>
              </VisualStateGroup></VisualStateManager.VisualStateGroups>
              <ContentPresenter x:Name="Words" Content="{TemplateBinding Content}" Foreground="{TemplateBinding Foreground}"
                                BorderBrush="{TemplateBinding BorderBrush}" BorderThickness="{TemplateBinding BorderThickness}"
                                Padding="{TemplateBinding Padding}" HorizontalContentAlignment="Center" VerticalContentAlignment="Center"
                                AutomationProperties.AccessibilityView="Raw"/>
            </Grid>
          </ControlTemplate>
        </Setter.Value></Setter>
      </Style>
    </Grid.Resources>
    <VisualStateManager.VisualStateGroups><VisualStateGroup x:Name="CommonStates">
      <VisualState x:Name="Normal"/>
      <VisualState x:Name="FlyoutOpen"><VisualState.Setters>
        <Setter Target="PrimaryButton.Background" Value="{ThemeResource SplitButtonBackgroundPressed}"/>
        <Setter Target="SecondaryButton.Background" Value="{ThemeResource SplitButtonBackgroundPressed}"/>
      </VisualState.Setters></VisualState>
      <VisualState x:Name="TouchPressed"><VisualState.Setters>
        <Setter Target="PrimaryButton.Background" Value="{ThemeResource SplitButtonBackgroundPressed}"/>
        <Setter Target="SecondaryButton.Background" Value="{ThemeResource SplitButtonBackgroundPressed}"/>
      </VisualState.Setters></VisualState>
      <VisualState x:Name="PrimaryPointerOver"><VisualState.Setters>
        <Setter Target="PrimaryButton.Background" Value="{ThemeResource SplitButtonBackgroundPointerOver}"/>
        <Setter Target="PrimaryButton.BorderBrush" Value="{ThemeResource SplitButtonBorderBrushPointerOver}"/>
      </VisualState.Setters></VisualState>
      <VisualState x:Name="PrimaryPressed"><VisualState.Setters>
        <Setter Target="PrimaryButton.Background" Value="{ThemeResource SplitButtonBackgroundPressed}"/>
      </VisualState.Setters></VisualState>
      <VisualState x:Name="SecondaryPointerOver"><VisualState.Setters>
        <Setter Target="SecondaryButton.Background" Value="{ThemeResource SplitButtonBackgroundPointerOver}"/>
        <Setter Target="SecondaryButton.BorderBrush" Value="{ThemeResource SplitButtonBorderBrushPointerOver}"/>
      </VisualState.Setters></VisualState>
      <VisualState x:Name="SecondaryPressed"><VisualState.Setters>
        <Setter Target="SecondaryButton.Background" Value="{ThemeResource SplitButtonBackgroundPressed}"/>
      </VisualState.Setters></VisualState>
    </VisualStateGroup></VisualStateManager.VisualStateGroups>
    <Grid.ColumnDefinitions>
      <ColumnDefinition Width="Auto"/>
      <ColumnDefinition Width="2"/>
      <ColumnDefinition Width="31"/>
    </Grid.ColumnDefinitions>
    <Button x:Name="PrimaryButton" Content="{TemplateBinding Content}" Padding="{TemplateBinding Padding}" Foreground="{TemplateBinding Foreground}"
            Background="Transparent" BorderBrush="Transparent" BorderThickness="1" FontSize="{TemplateBinding FontSize}"
            HorizontalAlignment="Stretch" VerticalAlignment="Stretch" IsTabStop="False" AutomationProperties.AccessibilityView="Raw"/>
    <Button x:Name="SecondaryButton" Grid.Column="2" Foreground="{TemplateBinding Foreground}" Background="Transparent" BorderBrush="Transparent"
            BorderThickness="1" HorizontalAlignment="Stretch" VerticalAlignment="Stretch" IsTabStop="False"
            AutomationProperties.AccessibilityView="Raw">
      <FontIcon Glyph="&#xE70D;" FontSize="12"/>
    </Button>
  </Grid>
</ControlTemplate>)";

std::wstring button(std::wstring_view name, std::wstring_view glyph, std::wstring_view width = LR"( Width="40")") {
    return L"<AppBarButton" + std::wstring(width) + LR"( x:Name=")" + std::wstring(name) + LR"("><AppBarButton.Icon><FontIcon Glyph=")" +
           std::wstring(glyph) + LR"("/></AppBarButton.Icon></AppBarButton>)";
}

// In the menu, where Windows says how wide it is.
std::wstring line(std::wstring_view name, std::wstring_view glyph) { return button(name, glyph, {}); }

constexpr wchar_t Bar[] = LR"( DefaultLabelPosition="Collapsed" Background="Transparent" IsDynamicOverflowEnabled="False")";

std::wstring left() {
    return LR"(<StackPanel x:Name="LeftGroup" Grid.Row="1" Orientation="Horizontal">
        <SplitButton x:Name="New" FontSize="12" Padding="8,0" UseSystemFocusVisuals="True" VerticalAlignment="Center">
          <SplitButton.Template>)" +
           std::wstring(NewTemplate) + LR"(</SplitButton.Template>
          <StackPanel Orientation="Horizontal">
            <FontIcon Glyph="&#xF406;" FontSize="16" Margin="5,0,10,0"/>
            <TextBlock Text=")" +
           std::wstring(text(Text::New)) + LR"(" VerticalAlignment="Center"/>
          </StackPanel>
          <SplitButton.Flyout><MenuFlyout Placement="BottomEdgeAlignedLeft"/></SplitButton.Flyout>
        </SplitButton>
        <CommandBar x:Name="Steps" OverflowButtonVisibility="Collapsed")" +
           Bar + L">" + button(L"Undo", L"&#xE7A7;") + button(L"Redo", L"&#xE7A6;") + L"</CommandBar></StackPanel>";
}

std::wstring middle() {
    return LR"(<StackPanel x:Name="MiddleGroup" Grid.Row="1" Grid.Column="1" Orientation="Horizontal" HorizontalAlignment="Center">
        <ToggleButton x:Name="TouchWriting" Style="{StaticResource TouchStyle}" Content="&#xED5F;"/>
        <InkToolbar x:Name="Tools"/>
        <Button x:Name="Crop" Style="{StaticResource CropStyle}" Content="&#xE7A8;"/>
      </StackPanel>)";
}

std::wstring right() {
    return LR"(<CommandBar x:Name="Results" Grid.Row="1" Grid.Column="2")" + std::wstring(Bar) + LR"(>
        <AppBarButton x:Name="Zoom" Width="40">
          <AppBarButton.Icon><FontIcon Glyph="&#xE8A3;"/></AppBarButton.Icon>
          <AppBarButton.Flyout><Flyout Placement="Bottom">
            <StackPanel Spacing="10">
              <Slider Width="250" StepFrequency="1" SmallChange="1" LargeChange="50" TickPlacement="None" VerticalAlignment="Center"/>
              <Button/>
            </StackPanel>
          </Flyout></AppBarButton.Flyout>
        </AppBarButton>)" +
           button(L"Save", L"&#xE74E;") + button(L"Copy", L"&#xE8C8;") + button(L"Share", L"&#xE72D;") + button(L"Apply", L"&#xE73E;") + button(L"Cancel", L"&#xF140;") +
           L"<CommandBar.SecondaryCommands>" + line(L"OpenFile", L"&#xF12B;") + line(L"SaveAs", L"&#xE792;") + line(L"OpenWith", L"&#xE7AC;") + line(L"Print", L"&#xE749;") +
           line(L"Settings", L"&#xE713;") + line(L"ProMode", L"&#xE90F;") + L"</CommandBar.SecondaryCommands></CommandBar>";
}

constexpr wchar_t Problem[] = LR"(
  <Grid x:Name="Problem" Grid.Row="2" Grid.ColumnSpan="3" Visibility="Collapsed" Padding="16,4,4,4"
        Background="{ThemeResource SystemControlBackgroundListLowBrush}">
    <Grid.ColumnDefinitions>
      <ColumnDefinition Width="Auto"/>
      <ColumnDefinition Width="*"/>
      <ColumnDefinition Width="Auto"/>
    </Grid.ColumnDefinitions>
    <FontIcon Glyph="&#xE783;" FontSize="16" Foreground="{ThemeResource SystemControlErrorTextForegroundBrush}"/>
    <TextBlock x:Name="ProblemWords" Grid.Column="1" Margin="12,0" VerticalAlignment="Center" TextWrapping="Wrap"
               AutomationProperties.LiveSetting="Assertive"/>
    <Button x:Name="CloseProblem" Grid.Column="2" Width="40" Height="40" Padding="0" Background="Transparent"
            BorderThickness="0" FontFamily="{ThemeResource SymbolThemeFontFamily}" FontSize="12" Content="&#xE711;"/>
  </Grid>)";

// One unit in the sheet is one pixel of the snip. Whatever reaches further than it isn't cut off there: Windows' ruler
// lies across the whole room, and so do the lines while they are drawn.
constexpr wchar_t Room[] = LR"(
  <Grid x:Name="Ground" Grid.Row="3" Grid.ColumnSpan="3">
    <ScrollViewer x:Name="Room" ZoomMode="Enabled" IsTabStop="True" UseSystemFocusVisuals="True"
                  HorizontalScrollMode="Auto" VerticalScrollMode="Auto"
                  HorizontalScrollBarVisibility="Auto" VerticalScrollBarVisibility="Auto">
      <Border x:Name="Edge" HorizontalAlignment="Center" VerticalAlignment="Center"><Grid x:Name="Shown">
        <Canvas x:Name="Sheet" HorizontalAlignment="Left" VerticalAlignment="Top">
          <Image x:Name="Picture" Stretch="Fill"/>
          <InkCanvas x:Name="Ink"/>
          <Border x:Name="Copied" Opacity="0" IsHitTestVisible="False" Background="#40FFFFFF"
                  BorderBrush="{ThemeResource SystemControlHighlightAccentBrush}"/>
          <Canvas x:Name="CropFrame" Visibility="Collapsed"/>
        </Canvas>
      </Grid></Border>
    </ScrollViewer>
  </Grid>)";

}  // namespace

std::wstring easyMarkup() {
    return LR"(
<Grid xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation" xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml"
      Background="{ThemeResource SystemControlAcrylicWindowMediumHighBrush}">
  <Grid.Resources>
    <Style x:Key="TouchStyle" TargetType="ToggleButton">)" +
           besidePens(L"ToggleButton", LR"(<Setter Target="Accent.Opacity" Value="1"/>)") + LR"(</Style>
    <Style x:Key="CropStyle" TargetType="Button">)" +
           besidePens(L"Button", {}) + LR"(</Style>
  </Grid.Resources>
  <Grid.RowDefinitions>
    <RowDefinition Height="32"/>
    <RowDefinition Height="Auto" MinHeight="40"/>
    <RowDefinition Height="Auto"/>
    <RowDefinition Height="*"/>
    <RowDefinition Height="Auto"/>
  </Grid.RowDefinitions>
  <Grid.ColumnDefinitions>
    <ColumnDefinition Width="Auto"/>
    <ColumnDefinition Width="*"/>
    <ColumnDefinition Width="Auto"/>
  </Grid.ColumnDefinitions>)" +
           left() + middle() + right() + Problem + Room + L"</Grid>";
}

}  // namespace snip::draw

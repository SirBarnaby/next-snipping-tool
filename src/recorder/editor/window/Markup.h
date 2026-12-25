#pragma once

// What the editor's window is made of, in the language of Windows' own controls. Only so do their
// colors follow light, dark and high contrast. The words come from the shared text.
namespace snip::recorder::editor {

inline constexpr wchar_t WindowMarkup[] = LR"(
<Grid xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
      xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml">
  <Grid.Resources>
    <SolidColorBrush x:Key="ButtonBackgroundDisabled" Color="Transparent"/>
    <SolidColorBrush x:Key="RepeatButtonBackgroundDisabled" Color="Transparent"/>
    <!-- In high contrast Windows gives this one the color of usual words, on something highlighted. -->
    <StaticResource x:Key="AppBarEllipsisButtonForegroundPressed" ResourceKey="SystemControlHighlightAltBaseHighBrush"/>
    <StaticResource x:Key="AppBarToggleButtonBackgroundChecked" ResourceKey="SystemControlHighlightListAccentLowBrush"/>
    <StaticResource x:Key="AppBarToggleButtonBackgroundCheckedPointerOver" ResourceKey="SystemControlHighlightListAccentMediumBrush"/>
    <StaticResource x:Key="AppBarToggleButtonBackgroundCheckedPressed" ResourceKey="SystemControlHighlightListAccentHighBrush"/>
    <Style x:Key="IconButton" TargetType="ButtonBase">
      <Setter Property="Width" Value="40"/>
      <Setter Property="Height" Value="40"/>
      <Setter Property="Padding" Value="0"/>
      <Setter Property="Background" Value="Transparent"/>
      <Setter Property="BorderThickness" Value="0"/>
      <Setter Property="FontFamily" Value="{ThemeResource SymbolThemeFontFamily}"/>
      <Setter Property="FontSize" Value="16"/>
      <Setter Property="AllowFocusOnInteraction" Value="False"/>
    </Style>
    <Style x:Key="Quiet" TargetType="TextBlock">
      <Setter Property="Foreground" Value="{ThemeResource SystemControlForegroundBaseMediumBrush}"/>
      <Setter Property="VerticalAlignment" Value="Center"/>
    </Style>
    <Style x:Key="OverPicture" TargetType="Border">
      <Setter Property="Margin" Value="12"/>
      <Setter Property="Padding" Value="12,6"/>
      <Setter Property="BorderThickness" Value="1"/>
      <Setter Property="Background" Value="{ThemeResource SystemControlBackgroundChromeMediumBrush}"/>
      <Setter Property="BorderBrush" Value="{ThemeResource SystemControlForegroundChromeHighBrush}"/>
      <Setter Property="IsHitTestVisible" Value="False"/>
      <Setter Property="Visibility" Value="Collapsed"/>
    </Style>
    <Style x:Key="EndOfGif" TargetType="Thumb">
      <Setter Property="Width" Value="32"/>
      <Setter Property="Margin" Value="0,0,0,24"/>
      <Setter Property="IsTabStop" Value="True"/>
      <Setter Property="UseSystemFocusVisuals" Value="True"/>
      <Setter Property="ManipulationMode" Value="None"/>
      <Setter Property="Template">
        <Setter.Value>
          <ControlTemplate TargetType="Thumb">
            <Grid Background="Transparent">
              <Rectangle Width="8" Height="80" RadiusX="2" RadiusY="2" Margin="4,0" VerticalAlignment="Top"
                         HorizontalAlignment="{TemplateBinding HorizontalContentAlignment}"
                         Fill="{ThemeResource SystemControlHighlightAccentBrush}"/>
            </Grid>
          </ControlTemplate>
        </Setter.Value>
      </Setter>
    </Style>
  </Grid.Resources>
  <Grid.RowDefinitions>
    <RowDefinition Height="Auto" MinHeight="48"/>
    <RowDefinition Height="Auto"/>
    <RowDefinition Height="*"/>
    <RowDefinition Height="Auto" MinHeight="56"/>
    <RowDefinition Height="Auto"/>
  </Grid.RowDefinitions>

  <Grid x:Name="UsualRow">
    <Grid.ColumnDefinitions>
      <ColumnDefinition Width="*"/>
      <ColumnDefinition Width="Auto"/>
    </Grid.ColumnDefinitions>
    <CommandBar x:Name="EditBar" HorizontalAlignment="Left" DefaultLabelPosition="Right" Background="Transparent" VerticalAlignment="Center">
      <AppBarButton x:Name="Undo" LabelPosition="Collapsed" Width="48"><AppBarButton.Icon><FontIcon Glyph="&#xE7A7;"/></AppBarButton.Icon></AppBarButton>
      <AppBarButton x:Name="Redo" LabelPosition="Collapsed" Width="48"><AppBarButton.Icon><FontIcon Glyph="&#xE7A6;"/></AppBarButton.Icon></AppBarButton>
      <AppBarSeparator/>
      <AppBarButton x:Name="Delete"><AppBarButton.Icon><FontIcon Glyph="&#xE74D;"/></AppBarButton.Icon></AppBarButton>
      <AppBarButton x:Name="Crop"><AppBarButton.Icon><FontIcon Glyph="&#xE7A8;"/></AppBarButton.Icon></AppBarButton>
      <AppBarButton x:Name="Resize"><AppBarButton.Icon><FontIcon Glyph="&#xE744;"/></AppBarButton.Icon>
        <AppBarButton.Flyout><MenuFlyout x:Name="Sizes"/></AppBarButton.Flyout>
      </AppBarButton>
      <AppBarButton x:Name="Freeze"><AppBarButton.Icon><FontIcon Glyph="&#xE72E;"/></AppBarButton.Icon></AppBarButton>
      <AppBarButton x:Name="Blur"><AppBarButton.Icon><FontIcon Glyph="&#xEB42;"/></AppBarButton.Icon></AppBarButton>
      <AppBarSeparator/>
      <AppBarToggleButton x:Name="ShowPointer"><AppBarToggleButton.Icon><FontIcon Glyph="&#xE8B0;"/></AppBarToggleButton.Icon></AppBarToggleButton>
      <AppBarToggleButton x:Name="ShowChanges"><AppBarToggleButton.Icon><FontIcon Glyph="&#xE890;"/></AppBarToggleButton.Icon></AppBarToggleButton>
      <CommandBar.SecondaryCommands>
        <AppBarButton x:Name="DeleteEveryOther"/>
        <AppBarButton x:Name="Speed"><AppBarButton.Flyout><MenuFlyout x:Name="Speeds"/></AppBarButton.Flyout></AppBarButton>
        <AppBarToggleButton x:Name="PlayBackAndForth"/>
      </CommandBar.SecondaryCommands>
    </CommandBar>
    <CommandBar x:Name="SaveBar" Grid.Column="1" DefaultLabelPosition="Right" Background="Transparent"
                OverflowButtonVisibility="Collapsed" IsDynamicOverflowEnabled="False" VerticalAlignment="Center">
      <AppBarButton x:Name="Copy"><AppBarButton.Icon><FontIcon Glyph="&#xE8C8;"/></AppBarButton.Icon></AppBarButton>
      <AppBarButton x:Name="Save"><AppBarButton.Icon><FontIcon Glyph="&#xE74E;"/></AppBarButton.Icon></AppBarButton>
    </CommandBar>
  </Grid>

  <Grid x:Name="ModeRow" Visibility="Collapsed">
    <Grid.ColumnDefinitions>
      <ColumnDefinition Width="Auto"/>
      <ColumnDefinition Width="*"/>
      <ColumnDefinition Width="Auto"/>
      <ColumnDefinition Width="Auto"/>
    </Grid.ColumnDefinitions>
    <CommandBar x:Name="StrokeBar" DefaultLabelPosition="Collapsed" Background="Transparent"
                OverflowButtonVisibility="Collapsed" IsDynamicOverflowEnabled="False" VerticalAlignment="Center">
      <AppBarButton x:Name="ModeUndo" Width="48"><AppBarButton.Icon><FontIcon Glyph="&#xE7A7;"/></AppBarButton.Icon></AppBarButton>
      <AppBarButton x:Name="ModeRedo" Width="48"><AppBarButton.Icon><FontIcon Glyph="&#xE7A6;"/></AppBarButton.Icon></AppBarButton>
    </CommandBar>
    <TextBlock x:Name="ModeWords" Grid.Column="1" Margin="16,4" VerticalAlignment="Center" TextWrapping="Wrap"/>
    <StackPanel x:Name="Brush" Grid.Column="2" Orientation="Horizontal" Margin="0,0,16,0">
      <TextBlock x:Name="BrushWords" AutomationProperties.AccessibilityView="Raw" VerticalAlignment="Center" Margin="0,0,12,0"/>
      <Slider x:Name="BrushSize" Width="160" VerticalAlignment="Center"/>
    </StackPanel>
    <CommandBar x:Name="EndBar" Grid.Column="3" DefaultLabelPosition="Right" Background="Transparent"
                OverflowButtonVisibility="Collapsed" IsDynamicOverflowEnabled="False" VerticalAlignment="Center">
      <AppBarButton x:Name="Done"><AppBarButton.Icon><FontIcon Glyph="&#xE73E;"/></AppBarButton.Icon></AppBarButton>
      <AppBarButton x:Name="Cancel"><AppBarButton.Icon><FontIcon Glyph="&#xE711;"/></AppBarButton.Icon></AppBarButton>
    </CommandBar>
  </Grid>

  <Grid x:Name="Problem" Grid.Row="1" Visibility="Collapsed" Padding="16,4,4,4"
        Background="{ThemeResource SystemControlBackgroundListLowBrush}">
    <Grid.ColumnDefinitions>
      <ColumnDefinition Width="Auto"/>
      <ColumnDefinition Width="*"/>
      <ColumnDefinition Width="Auto"/>
    </Grid.ColumnDefinitions>
    <FontIcon Glyph="&#xE783;" FontSize="16" Foreground="{ThemeResource SystemControlErrorTextForegroundBrush}"/>
    <TextBlock x:Name="ProblemWords" Grid.Column="1" Margin="12,0" VerticalAlignment="Center" TextWrapping="Wrap"/>
    <Button x:Name="CloseProblem" Grid.Column="2" Style="{StaticResource IconButton}" FontSize="12" Content="&#xE711;"/>
  </Grid>

)"  // the compiler takes no longer piece than this
                                         LR"(
  <Grid Grid.Row="2" Background="{ThemeResource SystemControlBackgroundChromeMediumLowBrush}">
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
          <Ellipse x:Name="BrushEdge" StrokeThickness="1" Stroke="White" Visibility="Collapsed"/>
          <Ellipse x:Name="BrushOuterEdge" StrokeThickness="1" Stroke="Black" Visibility="Collapsed"/>
          <Canvas x:Name="CropFrame"/>
        </Canvas>
      </Grid>
    </Border>
    <Border x:Name="Note" Style="{StaticResource OverPicture}" VerticalAlignment="Top" HorizontalAlignment="Center">
      <TextBlock x:Name="NoteWords" TextWrapping="Wrap"/>
    </Border>
    <Border x:Name="Progress" Style="{StaticResource OverPicture}" VerticalAlignment="Bottom" HorizontalAlignment="Right">
      <StackPanel Orientation="Horizontal">
        <ProgressRing x:Name="ProgressRing" Width="16" Height="16" Margin="0,0,8,0"/>
        <TextBlock x:Name="ProgressWords"/>
      </StackPanel>
    </Border>
  </Grid>

  <Grid x:Name="TimesRow" Grid.Row="3" Padding="8,0,16,0">
    <Grid.ColumnDefinitions>
      <ColumnDefinition Width="Auto"/>
      <ColumnDefinition Width="Auto"/>
      <ColumnDefinition Width="Auto"/>
      <ColumnDefinition Width="*"/>
      <ColumnDefinition Width="Auto"/>
    </Grid.ColumnDefinitions>
    <StackPanel Orientation="Horizontal" VerticalAlignment="Center">
      <Button x:Name="PreviousFrame" Style="{StaticResource IconButton}" Content="&#xE892;"/>
      <Button x:Name="Play" Style="{StaticResource IconButton}" Content="&#xE768;"/>
      <Button x:Name="NextFrame" Style="{StaticResource IconButton}" Content="&#xE893;"/>
    </StackPanel>
    <Grid Grid.Column="1" Margin="12,0,24,0" VerticalAlignment="Center">
      <TextBlock x:Name="WidestPosition" Opacity="0" AutomationProperties.AccessibilityView="Raw"/>
      <TextBlock x:Name="Position"/>
    </Grid>
    <StackPanel Grid.Column="2" Orientation="Horizontal" VerticalAlignment="Center">
      <TextBlock x:Name="DelayWords" AutomationProperties.AccessibilityView="Raw" VerticalAlignment="Center" Margin="0,0,12,0"/>
      <TextBox x:Name="Delay" Width="80" InputScope="Number" IsSpellCheckEnabled="False" TextAlignment="Right"
               MaxLength="7" TextWrapping="Wrap"/>
      <RepeatButton x:Name="Longer" Style="{StaticResource IconButton}" Width="32" Height="32" FontSize="12"
                    Interval="50" Content="&#xE70E;"/>
      <RepeatButton x:Name="Shorter" Style="{StaticResource IconButton}" Width="32" Height="32" FontSize="12"
                    Interval="50" Content="&#xE70D;"/>
    </StackPanel>
    <Grid x:Name="Finished" Grid.Column="4" Margin="16,0,0,0" VerticalAlignment="Center">
      <StackPanel x:Name="FinishedParts" Orientation="Horizontal">
        <TextBlock x:Name="FinishedWords" AutomationProperties.AccessibilityView="Raw" Style="{StaticResource Quiet}" Margin="0,0,16,0"/>
        <TextBlock x:Name="Pixels" AutomationProperties.AccessibilityView="Raw" Margin="0,0,16,0"/>
        <TextBlock x:Name="Length" AutomationProperties.AccessibilityView="Raw" Margin="0,0,16,0"/>
        <TextBlock x:Name="Size" AutomationProperties.AccessibilityView="Raw"/>
      </StackPanel>
    </Grid>
  </Grid>

  <Grid x:Name="StripRow" Grid.Row="4">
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
          <Setter Property="Width" Value="104"/>
          <Setter Property="MinWidth" Value="0"/>
          <Setter Property="MinHeight" Value="0"/>
          <Setter Property="Padding" Value="4"/>
          <Setter Property="Margin" Value="0,0,0,24"/>
          <Setter Property="HorizontalContentAlignment" Value="Stretch"/>
          <Setter Property="VerticalContentAlignment" Value="Stretch"/>
        </Style>
      </ListView.ItemContainerStyle>
      <ListView.ItemTemplate>
        <DataTemplate>
          <Grid>
            <Grid.RowDefinitions><RowDefinition Height="72"/><RowDefinition Height="*"/></Grid.RowDefinitions>
            <Image Stretch="Uniform" HorizontalAlignment="Center" VerticalAlignment="Center"
                   AutomationProperties.AccessibilityView="Raw"/>
            <TextBlock Grid.Row="1" FontSize="12" HorizontalAlignment="Center" VerticalAlignment="Center"
                       AutomationProperties.AccessibilityView="Raw"/>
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
    <Canvas x:Name="OverStrip" IsHitTestVisible="False" Margin="0,0,0,24">
      <Rectangle x:Name="CutBefore" Opacity="0.75" Fill="{ThemeResource ApplicationPageBackgroundThemeBrush}"/>
      <Rectangle x:Name="CutAfter" Opacity="0.75" Fill="{ThemeResource ApplicationPageBackgroundThemeBrush}"/>
      <Rectangle x:Name="HeldEnd" Width="8" Height="80" RadiusX="2" RadiusY="2" Visibility="Collapsed"
                 Fill="{ThemeResource SystemControlHighlightAccentBrush}"/>
      <Rectangle x:Name="PlayingFrame" Width="96" Height="3" Visibility="Collapsed"
                 Fill="{ThemeResource SystemControlHighlightAccentBrush}"/>
    </Canvas>
  </Grid>
</Grid>)";

}  // namespace snip::recorder::editor

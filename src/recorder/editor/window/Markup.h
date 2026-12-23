#pragma once

// What the editor's window is made of, in the language of Windows' own controls. Only so do their
// colors follow light, dark and high contrast. The words come from the shared text.
namespace snip::recorder::editor {

inline constexpr wchar_t WindowMarkup[] = LR"(
<Grid xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
      xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml">
  <Grid.Resources>
    <Style x:Key="IconButton" TargetType="ButtonBase">
      <Setter Property="Width" Value="40"/>
      <Setter Property="Height" Value="40"/>
      <Setter Property="Padding" Value="0"/>
      <Setter Property="Background" Value="Transparent"/>
      <Setter Property="BorderThickness" Value="0"/>
      <Setter Property="FontFamily" Value="{ThemeResource SymbolThemeFontFamily}"/>
      <Setter Property="FontSize" Value="16"/>
    </Style>
    <Style x:Key="Quiet" TargetType="TextBlock">
      <Setter Property="Foreground" Value="{ThemeResource SystemControlForegroundBaseMediumBrush}"/>
      <Setter Property="VerticalAlignment" Value="Center"/>
    </Style>
  </Grid.Resources>
  <Grid.RowDefinitions>
    <RowDefinition Height="48"/>
    <RowDefinition Height="Auto"/>
    <RowDefinition Height="*"/>
    <RowDefinition Height="56"/>
    <RowDefinition Height="Auto"/>
  </Grid.RowDefinitions>

  <Grid x:Name="UsualRow">
    <Grid.ColumnDefinitions>
      <ColumnDefinition Width="*"/>
      <ColumnDefinition Width="Auto"/>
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
      <AppBarSeparator/>
      <AppBarToggleButton x:Name="ShowPointer"><AppBarToggleButton.Icon><FontIcon Glyph="&#xE8B0;"/></AppBarToggleButton.Icon></AppBarToggleButton>
      <AppBarToggleButton x:Name="ShowChanges"><AppBarToggleButton.Icon><FontIcon Glyph="&#xE890;"/></AppBarToggleButton.Icon></AppBarToggleButton>
      <CommandBar.SecondaryCommands>
        <AppBarButton x:Name="DeleteEveryOther"/>
        <AppBarToggleButton x:Name="PlayBackAndForth"/>
      </CommandBar.SecondaryCommands>
    </CommandBar>
    <StackPanel x:Name="Saving" Grid.Column="1" Orientation="Horizontal" Margin="12,0" Visibility="Collapsed">
      <ProgressRing x:Name="SavingRing" Width="16" Height="16" Margin="0,0,8,0"/>
      <TextBlock x:Name="SavingWords" Style="{StaticResource Quiet}" AutomationProperties.LiveSetting="Polite"/>
    </StackPanel>
    <CommandBar x:Name="SaveBar" Grid.Column="2" DefaultLabelPosition="Right" Background="Transparent"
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
      <AppBarButton x:Name="ModeUndo"><AppBarButton.Icon><FontIcon Glyph="&#xE7A7;"/></AppBarButton.Icon></AppBarButton>
      <AppBarButton x:Name="ModeRedo"><AppBarButton.Icon><FontIcon Glyph="&#xE7A6;"/></AppBarButton.Icon></AppBarButton>
    </CommandBar>
    <TextBlock x:Name="ModeWords" Grid.Column="1" Margin="16,0" VerticalAlignment="Center" TextTrimming="CharacterEllipsis"/>
    <StackPanel x:Name="Brush" Grid.Column="2" Orientation="Horizontal" Margin="0,0,16,0">
      <TextBlock x:Name="BrushWords" AutomationProperties.AccessibilityView="Raw" VerticalAlignment="Center" Margin="0,0,12,0"/>
      <Slider x:Name="BrushSize" Width="160" VerticalAlignment="Center" Margin="0,8,0,0"/>
    </StackPanel>
    <CommandBar Grid.Column="3" DefaultLabelPosition="Right" Background="Transparent"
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
    <TextBlock x:Name="ProblemWords" Grid.Column="1" Margin="12,0" VerticalAlignment="Center" TextWrapping="Wrap"
               AutomationProperties.LiveSetting="Assertive"/>
    <Button x:Name="CloseProblem" Grid.Column="2" Style="{StaticResource IconButton}" FontSize="12" Content="&#xE711;"/>
  </Grid>

)"  // the compiler takes no longer piece than this
                                         LR"(
  <Grid Grid.Row="2" Background="{ThemeResource SystemControlBackgroundChromeMediumLowBrush}">
    <UserControl x:Name="Picture" IsTabStop="True" UseSystemFocusVisuals="True" FocusVisualMargin="2"
                 HorizontalContentAlignment="Stretch" VerticalContentAlignment="Stretch">
      <Grid x:Name="Ground" Background="Transparent" ManipulationMode="None">
        <Canvas x:Name="Room" Margin="16">
          <Image x:Name="Shown" Stretch="Fill" AutomationProperties.AccessibilityView="Raw"/>
          <Polyline x:Name="Stroke" StrokeLineJoin="Round" StrokeStartLineCap="Round" StrokeEndLineCap="Round"
                    Stroke="{ThemeResource SystemControlHighlightAccentBrush}" Opacity="0.5"/>
          <Ellipse x:Name="BrushEdge" StrokeThickness="1" Stroke="White" Visibility="Collapsed"/>
          <Ellipse x:Name="BrushOuterEdge" StrokeThickness="1" Stroke="Black" Visibility="Collapsed"/>
          <Canvas x:Name="CropFrame" Visibility="Collapsed">
            <Path x:Name="CutOff" Fill="#99000000"/>
            <Rectangle x:Name="FrameEdge" Stroke="White" StrokeThickness="1"/>
          </Canvas>
        </Canvas>
      </Grid>
    </UserControl>
    <Border x:Name="Note" VerticalAlignment="Top" HorizontalAlignment="Center" Margin="0,12,0,0" Padding="12,6"
            Visibility="Collapsed" IsHitTestVisible="False" BorderThickness="1"
            Background="{ThemeResource SystemControlBackgroundChromeMediumBrush}"
            BorderBrush="{ThemeResource SystemControlForegroundChromeHighBrush}">
      <TextBlock x:Name="NoteWords" TextWrapping="Wrap"/>
    </Border>
  </Grid>

  <Grid Grid.Row="3" Padding="8,0,16,0">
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
      <TextBox x:Name="Delay" Width="80" InputScope="Number" IsSpellCheckEnabled="False" TextAlignment="Right"/>
      <RepeatButton x:Name="Longer" Style="{StaticResource IconButton}" Width="32" Height="32" FontSize="12" Content="&#xE70E;"/>
      <RepeatButton x:Name="Shorter" Style="{StaticResource IconButton}" Width="32" Height="32" FontSize="12" Content="&#xE70D;"/>
    </StackPanel>
    <Grid x:Name="Finished" Grid.Column="4" VerticalAlignment="Center">
      <StackPanel x:Name="FinishedParts" Orientation="Horizontal">
        <TextBlock x:Name="FinishedWords" AutomationProperties.AccessibilityView="Raw" Style="{StaticResource Quiet}" Margin="0,0,16,0"/>
        <TextBlock x:Name="Pixels" AutomationProperties.AccessibilityView="Raw" Margin="0,0,16,0"/>
        <TextBlock x:Name="Length" AutomationProperties.AccessibilityView="Raw" Margin="0,0,16,0"/>
        <TextBlock x:Name="Size" AutomationProperties.AccessibilityView="Raw"/>
      </StackPanel>
    </Grid>
  </Grid>

  <Grid x:Name="StripRow" Grid.Row="4" Height="124">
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
          <Setter Property="Height" Value="100"/>
          <Setter Property="MinWidth" Value="0"/>
          <Setter Property="MinHeight" Value="0"/>
          <Setter Property="Padding" Value="4"/>
          <Setter Property="VerticalAlignment" Value="Top"/>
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
        <Thumb x:Name="TrimStart" Width="16" Height="100" VerticalAlignment="Top" IsTabStop="True"
               UseSystemFocusVisuals="True" ManipulationMode="None">
          <Thumb.Template>
            <ControlTemplate TargetType="Thumb">
              <Grid Background="Transparent">
                <Rectangle Width="8" RadiusX="2" RadiusY="2" Height="80" VerticalAlignment="Top"
                           Fill="{ThemeResource SystemControlHighlightAccentBrush}"/>
              </Grid>
            </ControlTemplate>
          </Thumb.Template>
        </Thumb>
      </ListView.Header>
      <ListView.Footer>
        <Thumb x:Name="TrimEnd" Width="16" Height="100" VerticalAlignment="Top" IsTabStop="True"
               UseSystemFocusVisuals="True" ManipulationMode="None">
          <Thumb.Template>
            <ControlTemplate TargetType="Thumb">
              <Grid Background="Transparent">
                <Rectangle Width="8" RadiusX="2" RadiusY="2" Height="80" VerticalAlignment="Top"
                           Fill="{ThemeResource SystemControlHighlightAccentBrush}"/>
              </Grid>
            </ControlTemplate>
          </Thumb.Template>
        </Thumb>
      </ListView.Footer>
    </ListView>
    <Canvas x:Name="OverStrip" IsHitTestVisible="False" Height="100" VerticalAlignment="Top">
      <Rectangle x:Name="CutBefore" Height="100" Opacity="0.75" Fill="{ThemeResource ApplicationPageBackgroundThemeBrush}"/>
      <Rectangle x:Name="CutAfter" Height="100" Opacity="0.75" Fill="{ThemeResource ApplicationPageBackgroundThemeBrush}"/>
      <Rectangle x:Name="HeldEnd" Width="8" Height="80" RadiusX="2" RadiusY="2" Visibility="Collapsed"
                 Fill="{ThemeResource SystemControlHighlightAccentBrush}"/>
      <Rectangle x:Name="PlayingFrame" Width="96" Height="3" Visibility="Collapsed"
                 Fill="{ThemeResource SystemControlHighlightAccentBrush}"/>
    </Canvas>
  </Grid>
</Grid>)";

}  // namespace snip::recorder::editor

#pragma once

// What the window for drawing on a snip is made of in Easy mode, in the language of Windows' own controls.
namespace snip::draw {

inline constexpr wchar_t EasyMarkup[] = LR"(
<Grid xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
      xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml">
  <Grid.RowDefinitions>
    <RowDefinition Height="Auto" MinHeight="48"/>
    <RowDefinition Height="Auto"/>
    <RowDefinition Height="*"/>
  </Grid.RowDefinitions>

  <Grid x:Name="UsualRow">
    <Grid.ColumnDefinitions>
      <ColumnDefinition Width="Auto"/>
      <ColumnDefinition Width="*"/>
      <ColumnDefinition Width="Auto"/>
    </Grid.ColumnDefinitions>
    <CommandBar DefaultLabelPosition="Right" Background="Transparent" VerticalAlignment="Center"
                OverflowButtonVisibility="Collapsed" IsDynamicOverflowEnabled="False">
      <AppBarButton x:Name="Undo" LabelPosition="Collapsed" Width="48"><AppBarButton.Icon><FontIcon Glyph="&#xE7A7;"/></AppBarButton.Icon></AppBarButton>
      <AppBarButton x:Name="Redo" LabelPosition="Collapsed" Width="48"><AppBarButton.Icon><FontIcon Glyph="&#xE7A6;"/></AppBarButton.Icon></AppBarButton>
      <AppBarButton x:Name="Crop" LabelPosition="Collapsed" Width="48"><AppBarButton.Icon><FontIcon Glyph="&#xE7A8;"/></AppBarButton.Icon></AppBarButton>
    </CommandBar>
    <InkToolbar x:Name="Tools" Grid.Column="1" HorizontalAlignment="Center" VerticalAlignment="Center"/>
    <CommandBar x:Name="Results" Grid.Column="2" DefaultLabelPosition="Right" Background="Transparent" VerticalAlignment="Center"
                OverflowButtonVisibility="Collapsed" IsDynamicOverflowEnabled="False">
      <AppBarButton x:Name="Copy"><AppBarButton.Icon><FontIcon Glyph="&#xE8C8;"/></AppBarButton.Icon></AppBarButton>
      <AppBarButton x:Name="Save"><AppBarButton.Icon><FontIcon Glyph="&#xE74E;"/></AppBarButton.Icon></AppBarButton>
      <AppBarButton x:Name="SaveAs"><AppBarButton.Icon><FontIcon Glyph="&#xE792;"/></AppBarButton.Icon></AppBarButton>
      <AppBarButton x:Name="More" LabelPosition="Collapsed" Width="48"><AppBarButton.Icon><FontIcon Glyph="&#xE712;"/></AppBarButton.Icon></AppBarButton>
    </CommandBar>
  </Grid>

  <Grid x:Name="CropRow" Visibility="Collapsed">
    <Grid.ColumnDefinitions>
      <ColumnDefinition Width="*"/>
      <ColumnDefinition Width="Auto"/>
    </Grid.ColumnDefinitions>
    <TextBlock x:Name="CropWords" Margin="16,0" VerticalAlignment="Center"/>
    <CommandBar x:Name="CropChoices" Grid.Column="1" DefaultLabelPosition="Right" Background="Transparent" VerticalAlignment="Center"
                OverflowButtonVisibility="Collapsed" IsDynamicOverflowEnabled="False">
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
    <Button x:Name="CloseProblem" Grid.Column="2" Width="40" Height="40" Padding="0" Background="Transparent"
            BorderThickness="0" FontFamily="{ThemeResource SymbolThemeFontFamily}" FontSize="12" Content="&#xE711;"/>
  </Grid>

  <Grid Grid.Row="2" Background="{ThemeResource SystemControlBackgroundChromeMediumLowBrush}">
    <ScrollViewer x:Name="Room" ZoomMode="Enabled" MinZoomFactor="0.1" MaxZoomFactor="8" IsTabStop="True" UseSystemFocusVisuals="False"
                  HorizontalScrollMode="Auto" VerticalScrollMode="Auto"
                  HorizontalScrollBarVisibility="Auto" VerticalScrollBarVisibility="Auto">
      <Border x:Name="Edge" HorizontalAlignment="Center" VerticalAlignment="Center"><Grid x:Name="Shown">
        <Canvas x:Name="Sheet" HorizontalAlignment="Left" VerticalAlignment="Top">
          <Canvas x:Name="Paper">
            <Image x:Name="Picture" Stretch="Fill"/>
            <InkCanvas x:Name="Ink"/>
          </Canvas>
          <Canvas x:Name="CropFrame" Visibility="Collapsed" Background="Transparent" ManipulationMode="None"/>
        </Canvas>
      </Grid></Border>
    </ScrollViewer>
  </Grid>
</Grid>)";

}  // namespace snip::draw

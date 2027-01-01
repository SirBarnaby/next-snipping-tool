#include "settings/PageRows.h"

namespace snip {

namespace {

using Kind = PageRow::Kind;

constexpr PageRow full(PageRow row) {
    row.isForFullPanel = true;
    return row;
}

constexpr PageRow General[] = {
    {Kind::StartAtSignIn, Text::StartAtSignIn},
    {Kind::Heading, Text::LookGroup},
    {Kind::Look},
    {Kind::Heading, Text::ToolbarGroup},
    {Kind::Switch, Text::GifButton, &Settings::gifButton},
    {Kind::Switch, Text::FolderButton, &Settings::folderButton},
    {Kind::Switch, Text::PanelButton, &Settings::panelButton},
    {Kind::Switch, Text::DelayButton, &Settings::delayButton},
    {Kind::Switch, Text::Settings, &Settings::settingsButton},
    {Kind::Heading, Text::SnipsGroup},
    {Kind::Switch, Text::PointerInSnips, &Settings::pointerInSnips},
    {Kind::Switch, Text::ShowHints, &Settings::hints, Text::ShowHintsHelp},
    {Kind::Heading, Text::DrawingGroup},
    {Kind::TwoChoices, Text::EasyDrawing, &Settings::proDrawing, {}, Text::ProDrawing},
    {Kind::Help, Text::DrawingHelp},
    {Kind::Heading, Text::TrayGroup},
    {Kind::Switch, Text::ShowTrayIcon, &Settings::trayIcon},
};
constexpr PageRow Folders[] = {
    {Kind::FoldersHelp},
    {Kind::Folders},
    {Kind::Switch, Text::KeepSnips, &Settings::keepSnipsForADay, Text::KeepSnipsHelp},
    {Kind::Switch, Text::ExplorerMenu, &Settings::explorerMenu},
};
constexpr PageRow Panel[] = {
    {Kind::LivePanel},
    {Kind::Switch, Text::ShowPanel, &Settings::showPanel, Text::ShowPanelHelp},
    {Kind::Heading, Text::PanelStyleGroup},
    {Kind::TwoChoices, Text::PanelFull, &Settings::panelMinimal, {}, Text::PanelMinimal},
    full({Kind::Heading, Text::InPanelGroup}),
    full({Kind::Switch, Text::Magnifier, &Settings::panelMagnifier}),
    full({Kind::Switch, Text::PanelPosition, &Settings::panelPosition}),
    full({Kind::Switch, Text::PanelColor, &Settings::panelColor, Text::PanelColorHelp}),
    full({Kind::Switch, Text::PanelFolder, &Settings::panelFolder}),
    full({Kind::Switch, Text::PanelSize, &Settings::panelSize}),
    full({Kind::Heading, Text::PanelPlaceGroup}),
    full({Kind::TwoChoices, Text::BesidePointer, &Settings::panelInCorner, {}, Text::InCorner}),
    {Kind::Heading, Text::LinesGroup},
    {Kind::Switch, Text::GuideLines, &Settings::guideLines},
    {Kind::Switch, Text::UseAccent, &Settings::useAccent, Text::UseAccentHelp},
};
constexpr PageRow Preview[] = {
    {Kind::LivePreview},
    {Kind::Switch, Text::PlaySound, &Settings::sound},
    {Kind::Heading, Text::ButtonsGroup},
    {Kind::Switch, Text::Pin, &Settings::previewPin},
    {Kind::Switch, Text::Draw, &Settings::previewDraw},
    {Kind::Switch, Text::Move, &Settings::previewMove},
    {Kind::Switch, Text::SeeMore, &Settings::previewMore},
};
constexpr PageRow Pins[] = {
    {Kind::Help, Text::PinsHelp},
    {Kind::Switch, Text::PinEverywhere, &Settings::pinOnEveryDesktop},
    {Kind::PinBorder, Text::PinBorder},
    {Kind::PinBorderColor, Text::PinBorderColor},
    {Kind::Switch, Text::PinShadow, &Settings::pinShadow},
};
constexpr PageRow Gif[] = {
    {Kind::Switch, Text::GifPointer, &Settings::gifPointer, Text::GifPointerHelp},
    {.kind = Kind::GifRate, .label = Text::GifRate, .help = Text::GifRateHelp},
    {.kind = Kind::GifUpdateRate, .label = Text::GifUpdateRate, .help = Text::GifUpdateRateHelp},
};
constexpr PageRow Shortcuts[] = {
    {Kind::Help, Text::ShortcutsHelp},
    {.kind = Kind::Shortcut, .label = Text::TakeASnip, .help = Text::TakeASnipHelp, .keys = &Settings::takeKeys},
    {Kind::Help, Text::LastAreaHelp},
    {Kind::Help, Text::NamesHelp},
    {.kind = Kind::Shortcut, .label = Text::PinLastSnip, .keys = &Settings::pinKeys},
    {.kind = Kind::Shortcut, .label = Text::SaveLastSnip, .keys = &Settings::saveKeys},
    {.kind = Kind::Shortcut, .label = Text::GifButton, .keys = &Settings::gifKeys},
};
constexpr PageRow About[] = {{Kind::About}};

}  // namespace

std::span<const PageRow> rowsOf(SettingsPage page) noexcept {
    switch (page) {
        case SettingsPage::General: return General;
        case SettingsPage::Folders: return Folders;
        case SettingsPage::Panel: return Panel;
        case SettingsPage::Preview: return Preview;
        case SettingsPage::Pins: return Pins;
        case SettingsPage::Gif: return Gif;
        case SettingsPage::Shortcuts: return Shortcuts;
        default: return About;
    }
}

Text titleOf(SettingsPage page) noexcept {
    constexpr Text Titles[SettingsPages] = {Text::PageGeneral, Text::PageFolders,   Text::PagePanel, Text::PagePreview,
                                            Text::PagePins,    Text::PageGif,       Text::PageShortcuts, Text::PageAbout};
    return Titles[static_cast<std::size_t>(page)];
}

}  // namespace snip

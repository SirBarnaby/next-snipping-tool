#include "draw/ProMarkup.h"

#include <algorithm>
#include <cstddef>
#include <string_view>

namespace snip::draw {
namespace {

using editing::Icon;
using editing::SettingKind;
using editing::SettingPart;
using editing::ToolPart;
using namespace editing::markup;
using Words = std::wstring;

// Two sheets, one over the other. The one that is meant is filled.
constexpr wchar_t InFront[] = L"F0 M1,1 H10 V10 H1 Z M11,6 H15 V15 H6 V11 H7 V14 H14 V7 H11 Z";
constexpr wchar_t Behind[] = L"F0 M1,1 H10 V10 H1 Z M2,2 V9 H9 V2 Z M11,6 H15 V15 H6 V11 H11 Z";

constexpr editing::CommandPart<Command> Commands[] = {
    {Command::Undo, L"Undo"},           {Command::Redo, L"Redo"},         {Command::Pin, L"Pin"},         {Command::Copy, L"Copy"},
    {Command::SaveAs, L"SaveAs"},       {Command::Save, L"Save"},         {Command::Duplicate, L"Duplicate"}, {Command::Delete, L"Delete"},
    {Command::ToFront, L"ToFront"},     {Command::ToBack, L"ToBack"},     {Command::Rotate, L"Rotate"},   {Command::ApplyCrop, L"ApplyCrop"},
    {Command::CancelCrop, L"CancelCrop"}, {Command::AddPicture, L"AddPicture"},
};

// In the order in which they stand, with a line between two groups.
constexpr ToolPart Tools[] = {
    {Tool::Select, L"SelectTool"}, {Tool::Hand, L"HandTool"},   {Tool::Zoom, L"ZoomTool"},     {Tool::PickColor, L"PickColorTool"},
    {Tool::Crop, L"CropTool"},     {Tool::Blur, L"BlurTool"},   {Tool::Dim, L"DimTool"},
    {Tool::Pen, L"PenTool"},       {Tool::Highlighter, L"HighlighterTool"}, {Tool::Eraser, L"EraserTool"}, {Tool::Ruler, L"RulerTool"},
    {Tool::Line, L"LineTool"},     {Tool::Arrow, L"ArrowTool"}, {Tool::Box, L"BoxTool"},       {Tool::Ellipse, L"CircleTool"},
    {Tool::Words, L"TextTool"},    {Tool::Step, L"NumbersTool"},
};
constexpr std::size_t ToolGroups[] = {4, 3, 4, 6};

constexpr int Place = 38;    // of a mark
constexpr int Pixels = 54;   // with "px" behind them
constexpr int Percent = 60;  // and the arrow of a list
constexpr int UsualOnSlider = 40;
constexpr int ColorOfBorder = 84;
constexpr int Ground = 70;

constexpr SettingPart Settings[] = {
    {Setting::Width, L"Width", SettingKind::Box, Pixels, true},
    {Setting::Height, L"Height", SettingKind::Box, Pixels, true},
    {Setting::Scale, L"Scale", SettingKind::BoxWithList, Percent + 8},
    {Setting::BorderWidth, L"BorderWidth", SettingKind::BoxWithList, Percent + 8},
    {Setting::CropLeft, L"CropLeft", SettingKind::Box, editing::Number},
    {Setting::CropTop, L"CropTop", SettingKind::Box, editing::Number},
    {Setting::CropWidth, L"CropWidth", SettingKind::Box, editing::Number},
    {Setting::CropHeight, L"CropHeight", SettingKind::Box, editing::Number},
    {Setting::Thickness, L"Thickness", SettingKind::Slider, Pixels - 6, true, UsualOnSlider},
    {Setting::TextSize, L"TextSize", SettingKind::BoxWithList, Pixels},
    {Setting::Opacity, L"Opacity", SettingKind::BoxWithList, Percent},
    {Setting::Corner, L"Corners", SettingKind::Box, Pixels - 6, true},
    {Setting::MarkLeft, L"MarkLeft", SettingKind::Box, Place},
    {Setting::MarkTop, L"MarkTop", SettingKind::Box, Place},
    {Setting::MarkWidth, L"MarkWidth", SettingKind::Box, Place},
    {Setting::MarkHeight, L"MarkHeight", SettingKind::Box, Place},
};

const SettingPart& partOf(Setting setting) { return *std::ranges::find(Settings, setting, &SettingPart::setting); }

Words command(Command which, Shows shows = Shows::Icon) {
    const auto part = std::ranges::find(Commands, which, &editing::CommandPart<Command>::command);
    return button(L"Button", part->name, iconOf(which), shows);
}

// ---- The header ----

Words commands() {
    Words left = command(Command::Undo) + command(Command::Redo);
    std::size_t next = 0;
    for (const std::size_t count : ToolGroups) {
        left += Line;
        for (const std::size_t end = next + count; next < end; ++next) {
            left += button(L"ToggleButton", Tools[next].name, editing::iconOf(Tools[next].tool), Shows::Icon);
        }
    }
    left += command(Command::AddPicture);
    const Words right = command(Command::Pin, Shows::IconAndWords) + command(Command::Copy, Shows::IconAndWords) + command(Command::SaveAs, Shows::IconAndWords) +
                        saveButton(iconOf(Command::Save)) + button(L"Button", L"More", {.letter = 0xE712}, Shows::Icon, L" Margin=\"2,0,0,0\"");
    return commandRow(left, right);
}

Words options() {
    const auto beside = [](Setting first, Setting second) { return labeled(partOf(first)) + labeled(partOf(second)); };
    const Words times = L"<TextBlock Text=\"x\" Style=\"{StaticResource Quiet}\" AutomationProperties.AccessibilityView=\"Raw\"/>";
    return some(L"PictureOptions", control(partOf(Setting::Width)) + times + control(partOf(Setting::Height)) + labeled(partOf(Setting::Scale))) +
           some(L"BorderOptions", Line + labeled(partOf(Setting::BorderWidth))) + some(L"BorderColorOptions", colorList(L"BorderColor", ColorOfBorder)) +
           some(L"RotateOptions", Line + command(Command::Rotate, Shows::IconAndWords)) + zoomOptions() +
           some(L"CropPlaceOptions", beside(Setting::CropLeft, Setting::CropTop)) + some(L"CropSizeOptions", beside(Setting::CropWidth, Setting::CropHeight)) +
           some(L"CropOptions", Line + command(Command::ApplyCrop, Shows::IconAndWords) + command(Command::CancelCrop, Shows::IconAndWords)) +
           some(L"ColorOptions", colorRow(L"Color")) + some(L"ThicknessOptions", Line + boxAndSlider(partOf(Setting::Thickness))) +
           some(L"TextSizeOptions", Line + labeled(partOf(Setting::TextSize))) + some(L"GroundOptions", colorList(L"Fill", Ground)) +
           some(L"CornerOptions", labeled(partOf(Setting::Corner))) + some(L"OpacityOptions", labeled(partOf(Setting::Opacity))) +
           some(L"PlaceOptions", Line + beside(Setting::MarkLeft, Setting::MarkTop)) + some(L"SizeOptions", beside(Setting::MarkWidth, Setting::MarkHeight));
}

// What there is no room for, and what can be done with the marks that are chosen.
Words besideOptions() {
    const Words marks = command(Command::Duplicate) + command(Command::Delete) + command(Command::ToFront) + command(Command::ToBack);
    return L"<StackPanel" + named(L"BesideOptions") + L" Grid.Column=\"2\" Orientation=\"Horizontal\" Margin=\"8,0,-6,0\">" +
           button(L"ToggleButton", L"MoreOptions", {.letter = 0xE712}, Shows::Icon) + bar(marks, named(L"MarkCommands")) + L"</StackPanel>";
}

Words status() {
    const Words zoom = L"<StackPanel" + named(L"ZoomPlace") + L" Orientation=\"Horizontal\" Spacing=\"2\">" +
                       button(L"Button", L"ZoomSmaller", {.letter = 0xE738}, Shows::Icon, L" MinHeight=\"22\"") + L"<Slider" + named(L"ZoomSlider") +
                       L" Style=\"{StaticResource DenseSlider}\" Width=\"90\"/>" +
                       button(L"Button", L"ZoomLarger", {.letter = 0xE710}, Shows::Icon, L" MinHeight=\"22\"") + L"</StackPanel>";
    return statusRow(4, plain(L"SizeOfSnip") + plain(L"CountOfMarks") + plain(L"ChosenCount") + quiet(L"SavedState", L" AutomationProperties.AccessibilityView=\"Raw\""),
                     zoom + zoomPercent());
}

constexpr View Border = L"<Border x:Name=\"SnipBorder\" IsHitTestVisible=\"False\" Visibility=\"Collapsed\"/>";
constexpr View Ink = L"<InkCanvas x:Name=\"Ink\"/>";

}  // namespace

Icon iconOf(Command command) noexcept {
    switch (command) {
        case Command::Undo: return {.letter = 0xE7A7};
        case Command::Redo: return {.letter = 0xE7A6};
        case Command::Duplicate: return {.letter = 0xF5ED};
        case Command::Delete: return {.letter = 0xE74D};
        case Command::ToFront: return {.drawing = InFront};
        case Command::ToBack: return {.drawing = Behind};
        case Command::Rotate: return {.letter = 0xE7AD};
        case Command::ApplyCrop: return {.letter = 0xE73E};
        case Command::CancelCrop: return {.letter = 0xE711};
        case Command::AddPicture: return {.letter = 0xE91B};
        case Command::Pin: return {.letter = 0xE718};
        case Command::Copy: return {.letter = 0xE8C8};
        case Command::SaveAs: return {.letter = 0xE792};
        case Command::Save: return {.letter = 0xE74E};
        case Command::New: return {.letter = 0xF406};
        case Command::OpenFile: return {.letter = 0xF12B};
        case Command::OpenWith: return {.letter = 0xE7AC};
        case Command::Print: return {.letter = 0xE749};
        case Command::Share: return {.letter = 0xE72D};
        case Command::Settings: return {.letter = 0xE713};
        case Command::EasyMode: return {.letter = 0xE76D};
        default: return {};
    }
}

std::span<const editing::CommandPart<Command>> commandParts() noexcept { return Commands; }

std::span<const ToolPart> toolParts() noexcept { return Tools; }

std::span<const SettingPart> settingParts() noexcept { return Settings; }

std::wstring proMarkup() {
    constexpr int Rows = 5;
    return window({}, Rows, commands() + optionsRow(options(), besideOptions()),
                  L"<Grid Grid.Row=\"3\">" + picture(Border, Ink, {}) + L"</Grid>" + status());
}

}  // namespace snip::draw

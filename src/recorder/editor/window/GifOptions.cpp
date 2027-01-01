#include "recorder/editor/window/GifOptions.h"

#include "recorder/DecimalPoint.h"
#include "recorder/editor/EditorWords.h"
#include "recorder/editor/window/Markup.h"
#include "text/Text.h"

#include <algorithm>
#include <tuple>
#include <utility>

namespace snip::recorder::editor {
namespace {

constexpr editing::SettingBoxes::Group Groups[] = {
    {L"Time", Text::TimeGroup}, {L"Size", Text::SizeGroup}, {L"Colors", Text::ColorsGroup}, {L"Picture", Text::PictureGroup}};
constexpr const wchar_t* OtherRows[] = {L"Pixels", L"Sharp"};

}  // namespace

// ---- Above the picture ----

GifOptions::GifOptions(const xaml::FrameworkElement& content, const controls::ControlsWindow& window, EditorModel& model, editing::PictureRoom& picture,
                       Doors doors)
    : ToolOptions(content, window, model, picture, toolParts(), std::move(doors)), model_(model) {}

void GifOptions::showOthers() {
    show(L"BrushOptions", model_.tool() == Tool::Freeze);
    show(L"KeptOptions", model_.tool() == Tool::Freeze && model_.isOn(Setting::KeptPicture));
    show(L"ChosenOptions", model_.look(Command::OnlyChosen).isOn);
}

bool GifOptions::showsColor() const {
    return model_.tool() == Tool::Fill || model_.tool() == Tool::PickColor || model_.marks().looks().isOn(Setting::Color);
}

void GifOptions::fit(int textPercent) const {
    ToolOptions::fit(textPercent);
    fitWords(part<xaml::Controls::CheckBox>(content(), L"OnlyChosen"), textPercent);
}

// ---- Beside it ----

GifBoxes::GifBoxes(const xaml::FrameworkElement& content, const controls::ControlsWindow& window, EditorModel& model, const Change& change,
                   std::function<void()> leave)
    : SettingBoxes(content, window, model, {.settings = settingParts(), .groups = Groups, .otherRows = OtherRows},
                   {.change = change,
                    .leave = std::move(leave),
                    .typing =
                        [&model, change](Setting setting) {
                            if (setting == Setting::Delay && model.isPlaying()) {
                                change([&model] { model.select(model.current()); });  // or it would be for whichever frame shows at that moment
                            }
                        }}),
      model_(model) {
    part<xaml::Controls::TextBlock>(content, L"PixelsLabel").Text(text(Text::Pixels));
    for (const auto& [name, words, isUp] : {std::tuple(L"Longer", Text::Longer, true), std::tuple(L"Shorter", Text::Shorter, false)}) {
        const auto step = part<xaml::Controls::Primitives::RepeatButton>(content, name);
        setName(window, step, std::wstring(text(words)));
        step.Click([this, up = isUp](const auto&, const auto&) { nudge(Setting::Delay, up); });
    }
}

void GifBoxes::refresh() {
    SettingBoxes::refresh();
    for (const wchar_t* const step : {L"Longer", L"Shorter"}) {
        part<xaml::Controls::Control>(content(), step).IsEnabled(model_.isOn(Setting::Delay));
    }
    // How long each frame shows, if that is the same for all of them.
    const Clip& clip = model_.clip();
    const Hundredths first = clip.frames.front().delay;
    const bool isSame = std::ranges::all_of(clip.frames, [first](const ClipFrame& frame) { return frame.delay == first; });
    part<xaml::Controls::TextBlock>(content(), L"TimeOfEach").Text(isSame ? text(Text::TimeOfEach, {secondsWords(first, decimalPoint())}) : std::wstring{});
    part<xaml::Controls::TextBlock>(content(), L"TimeOfAll").Text(text(Text::TimeOfAll, {secondsWords(clip.length(), decimalPoint())}));
}

void GifBoxes::fit(int textPercent) {
    SettingBoxes::fit(textPercent);
    fitWords(part<xaml::Controls::CheckBox>(content(), L"Sharp"), textPercent);
}

}  // namespace snip::recorder::editor

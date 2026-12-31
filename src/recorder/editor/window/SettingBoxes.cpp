#include "recorder/editor/window/SettingBoxes.h"

#include "recorder/DecimalPoint.h"
#include "recorder/editor/EditorWords.h"
#include "recorder/editor/window/Dense.h"
#include "text/Text.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace snip::recorder::editor {
namespace {

using winrt::Windows::System::VirtualKey;

constexpr double PanelWidth = 268;
constexpr double LabelWidth = 88;
constexpr double WordSize = 12;
constexpr double MostBeside = 1.2;  // with larger words than this many times the usual, a label stands above its box

// The rows beside the picture that have more than one box, or none.
constexpr const wchar_t* OtherRows[] = {L"Pixels", L"Sharp"};

bool hasFocus(const xaml::Controls::Control& control) { return control.FocusState() != xaml::FocusState::Unfocused; }

}  // namespace

SettingBoxes::SettingBoxes(const xaml::FrameworkElement& content, const controls::ControlsWindow& window, EditorModel& model, Change change,
                           std::function<void()> leave)
    : content_(content), window_(window), model_(model), change_(std::move(change)), leave_(std::move(leave)) {
    for (const SettingPart& part : settingParts()) {
        const std::wstring name = part.name;
        const SettingWords words = wordsOf(part.setting);
        if (const auto label = content_.FindName(name + L"Label").try_as<xaml::Controls::TextBlock>()) {  // width and height share one
            label.Text(text(words.label));
        }
        Row row{.part = &part};
        if (part.kind == SettingKind::List) {
            row.list = editor::part<xaml::Controls::ComboBox>(content_, name);
            bindList(part.setting, row.list);
        } else {
            row.box = editor::part<xaml::Controls::TextBox>(content_, name);
            bindBox(part.setting, row.box);
        }
        if (part.kind == SettingKind::Slider) {
            row.slider = editor::part<xaml::Controls::Slider>(content_, name + L"Slider");
            bindSlider(part.setting, row.slider);
        }
        if (part.kind == SettingKind::BoxWithList) {
            editor::part<xaml::Controls::Button>(content_, name + L"List").Click([this, setting = part.setting](const auto&, const auto&) {
                openUsual(setting);
            });
        }
        rows_.push_back(std::move(row));
    }
    bindGroups();
    bindSteps();
}

void SettingBoxes::name(const xaml::FrameworkElement& control, const std::wstring& words) const {
    AutomationProperties::SetName(control, words);
    window_.setTip(control, words);
}

void SettingBoxes::bindBox(Setting setting, const xaml::Controls::TextBox& box) {
    name(box, std::wstring(text(wordsOf(setting).name)));
    box.GotFocus([this, setting, box](const auto&, const auto&) {
        if (setting == Setting::Delay && model_.isPlaying()) {
            change_([this] { model_.select(model_.current()); });  // or it would be for whichever frame shows at that moment
        }
        box.SelectAll();
    });
    box.LostFocus([this, setting](const auto&, const auto&) {
        take(rowOf(setting));
        model_.settle();
    });
    // Before the box gets them, because it keeps some for itself.
    box.PreviewKeyDown([this, setting](const auto&, const xaml::Input::KeyRoutedEventArgs& key) {
        if (key.Key() == VirtualKey::Down && controls::isDown(VirtualKey::Menu) && !usualValues(setting).empty()) {
            openUsual(setting);
            key.Handled(true);
        } else if (press(setting, key.Key())) {
            key.Handled(true);
        }
    });
}

void SettingBoxes::bindSlider(Setting setting, const xaml::Controls::Slider& slider) {
    name(slider, std::wstring(text(wordsOf(setting).name)));
    const Limits limits = model_.limits(setting);
    slider.Minimum(limits.least);
    slider.Maximum(limits.most);
    slider.LargeChange(10);
    slider.ValueChanged([this, setting](const auto&, const auto& change) {
        if (!isShowing_) {
            set(setting, static_cast<std::int32_t>(std::lround(change.NewValue())));
        }
    });
    // What comes next is another step. The slider keeps the pointer for itself, so this comes although it was handled.
    slider.AddHandler(xaml::UIElement::PointerCaptureLostEvent(),
                      winrt::box_value(xaml::Input::PointerEventHandler([this, slider](const auto&, const auto&) {
                          model_.settle();
                          if (slider.FocusState() == xaml::FocusState::Pointer) {
                              leave_();
                          }
                      })),
                      true);
    slider.LostFocus([this](const auto&, const auto&) { model_.settle(); });
    makeDense(slider);
}

void SettingBoxes::bindList(Setting setting, const xaml::Controls::ComboBox& list) {
    name(list, std::wstring(text(wordsOf(setting).name)));
    for (const std::int32_t value : usualValues(setting)) {
        list.Items().Append(winrt::box_value(winrt::hstring(valueWords(setting, value, decimalPoint()))));
    }
    list.SelectionChanged([this, setting, list](const auto&, const auto&) {
        if (!isShowing_ && list.SelectedIndex() >= 0) {
            set(setting, usualValues(setting)[static_cast<std::size_t>(list.SelectedIndex())]);
        }
    });
    list.DropDownClosed([this, list](const auto&, const auto&) {
        model_.settle();
        if (list.FocusState() != xaml::FocusState::Keyboard) {
            leave_();
        }
    });
    makeDense(list);
}

void SettingBoxes::bindGroups() {
    constexpr Text Titles[] = {Text::TimeGroup, Text::SizeGroup, Text::ColorsGroup, Text::PictureGroup};
    for (std::size_t i = 0; i < std::size(Groups); ++i) {
        const std::wstring group = Groups[i];
        const auto header = part<xaml::Controls::Primitives::ToggleButton>(content_, group + L"Header");
        const auto arrow = part<xaml::Controls::FontIcon>(content_, group + L"Arrow");
        const auto rows = part<xaml::UIElement>(content_, group + L"Rows");
        part<xaml::Controls::TextBlock>(content_, group + L"Words").Text(text(Titles[i]));
        AutomationProperties::SetName(header, text(Titles[i]));
        const auto open = [header, arrow, rows](bool isOpen) {
            header.IsChecked(isOpen);
            arrow.Glyph(isOpen ? L"\uE70D" : L"\uE76C");
            rows.Visibility(visibleIf(isOpen));
        };
        open(true);
        header.Click([open, rows](const auto&, const auto&) { open(rows.Visibility() == xaml::Visibility::Collapsed); });
    }
    part<xaml::Controls::TextBlock>(content_, L"PixelsLabel").Text(text(Text::Pixels));
}

void SettingBoxes::bindSteps() {
    for (const auto& [button, words, isUp] : {std::tuple(L"Longer", Text::Longer, true), std::tuple(L"Shorter", Text::Shorter, false)}) {
        const auto step = part<xaml::Controls::Primitives::RepeatButton>(content_, button);
        name(step, std::wstring(text(words)));
        step.Click([this, isUp](const auto&, const auto&) { nudge(Setting::Delay, isUp); });
    }
}

SettingBoxes::Row& SettingBoxes::rowOf(Setting setting) noexcept {
    return *std::ranges::find_if(rows_, [setting](const Row& row) { return row.part->setting == setting; });
}

// ---- What shows ----

void SettingBoxes::refresh() {
    isShowing_ = true;
    for (Row& row : rows_) {
        show(row);
    }
    isShowing_ = false;
    for (const wchar_t* const step : {L"Longer", L"Shorter"}) {
        part<xaml::Controls::Control>(content_, step).IsEnabled(model_.isOn(Setting::Delay));
    }
    // How long each frame shows, if that is the same for all of them.
    const Clip& clip = model_.clip();
    const Hundredths first = clip.frames.front().delay;
    const bool isSame = std::ranges::all_of(clip.frames, [first](const ClipFrame& frame) { return frame.delay == first; });
    part<xaml::Controls::TextBlock>(content_, L"TimeOfEach").Text(isSame ? text(Text::TimeOfEach, {secondsWords(first, decimalPoint())}) : std::wstring{});
    part<xaml::Controls::TextBlock>(content_, L"TimeOfAll").Text(text(Text::TimeOfAll, {secondsWords(clip.length(), decimalPoint())}));
}

void SettingBoxes::show(Row& row) {
    const Setting setting = row.part->setting;
    const std::optional<std::int32_t> value = model_.value(setting);
    const bool isOn = model_.isOn(setting);
    if (row.list) {
        const auto all = usualValues(setting);
        row.list.SelectedIndex(value ? static_cast<std::int32_t>(std::ranges::find(all, *value) - all.begin()) : -1);
        row.list.IsEnabled(isOn);
        return;
    }
    const winrt::hstring words(value ? valueWords(setting, *value, decimalPoint()) : std::wstring{});
    const bool isTyped = hasFocus(row.box) && row.shown == words;  // which may be only half done
    row.shown = words;
    if (!isTyped && row.box.Text() != words) {
        row.box.Text(words);
        if (hasFocus(row.box)) {
            row.box.SelectAll();
        }
    }
    row.box.IsEnabled(isOn);
    if (row.slider) {
        row.slider.Value(value.value_or(0));
        row.slider.IsEnabled(isOn);
    }
    if (row.part->kind == SettingKind::BoxWithList) {
        part<xaml::Controls::Control>(content_, std::wstring(row.part->name) + L"List").IsEnabled(isOn);
    }
}

void SettingBoxes::fit(int textPercent) {
    const double times = controls::enlarged(WordSize, textPercent) / WordSize;
    const bool isBeside = times <= MostBeside;
    for (const Row& row : rows_) {
        if (row.part->width != 0) {
            // Not by its Parent(), which there is only once the window has its content.
            const std::wstring name = row.part->name;
            part<xaml::FrameworkElement>(content_, row.list ? name : name + L"Place").Width(row.part->width * times);
        }
    }
    const auto fitRow = [&](const std::wstring& name) {
        const auto grid = content_.FindName(name + L"Row").try_as<xaml::Controls::Grid>();
        if (!grid) {
            return;  // it belongs to a tool, where labels always stand beside
        }
        const auto holder = part<xaml::FrameworkElement>(content_, name + L"Holder");
        grid.ColumnDefinitions().GetAt(0).Width(isBeside ? xaml::GridLengthHelper::FromPixels(LabelWidth * times) : xaml::GridLengthHelper::Auto());
        xaml::Controls::Grid::SetRow(holder, isBeside ? 0 : 1);
        xaml::Controls::Grid::SetColumn(holder, isBeside ? 1 : 0);
        xaml::Controls::Grid::SetColumnSpan(holder, isBeside ? 1 : 2);
        const auto label = part<xaml::Controls::TextBlock>(content_, name + L"Label");
        xaml::Controls::Grid::SetColumnSpan(label, isBeside ? 1 : 2);
        label.Visibility(visibleIf(isBeside || !label.Text().empty()));
    };
    for (const Row& row : rows_) {
        fitRow(row.part->name);
    }
    for (const wchar_t* const name : OtherRows) {
        fitRow(name);
    }
    fitWords(part<xaml::Controls::CheckBox>(content_, L"Sharp"), textPercent);
    part<xaml::FrameworkElement>(content_, L"Panel").Width(panelWidthFor(textPercent));
}

double SettingBoxes::panelWidthFor(int textPercent) noexcept {
    constexpr double Around = 30;
    constexpr double Widest = 150;  // two boxes and what stands between them
    const double times = controls::enlarged(WordSize, textPercent) / WordSize;
    return times <= MostBeside ? PanelWidth * times : std::max(PanelWidth, Widest * times + Around);
}

// ---- What the person does ----

void SettingBoxes::set(Setting setting, std::int32_t value) {
    change_([&] { model_.set(setting, value); });
}

void SettingBoxes::nudge(Setting setting, bool isUp) {
    take(rowOf(setting));
    change_([&] { model_.nudge(setting, stepFrom(setting, model_.value(setting).value_or(0), isUp)); });
}

void SettingBoxes::take(Row& row) {
    if (!row.box || row.box.Text() == row.shown) {
        return;
    }
    const Setting setting = row.part->setting;
    const std::optional<std::int32_t> typed = readValue(setting, row.box.Text());
    row.shown = L"-";  // so that a number that isn't possible is shown as what became of it
    model_.settle();
    change_([&] {
        if (typed) {
            model_.set(setting, *typed);
            model_.settle();
        }
    });
}

void SettingBoxes::settle() {
    for (Row& row : rows_) {
        take(row);
    }
}

void SettingBoxes::focus(Setting setting) { rowOf(setting).box.Focus(xaml::FocusState::Keyboard); }

bool SettingBoxes::press(Setting setting, VirtualKey key) {
    Row& row = rowOf(setting);
    switch (key) {
        case VirtualKey::Enter:
            take(row);
            leave_();  // or Delete would be for the box, and not for the frame
            return true;
        case VirtualKey::Escape:
            row.box.Text(row.shown);
            leave_();
            return true;
        case VirtualKey::Up:
        case VirtualKey::Down: nudge(setting, key == VirtualKey::Up); return true;
        default: return false;
    }
}

void SettingBoxes::openUsual(Setting setting) {
    Row& row = rowOf(setting);
    take(row);
    const std::optional<std::int32_t> now = model_.value(setting);
    usual_ = xaml::Controls::MenuFlyout();
    usual_.ShouldConstrainToRootBounds(window_.isUnseen());  // otherwise it has a window of its own
    usual_.Placement(xaml::Controls::Primitives::FlyoutPlacementMode::BottomEdgeAlignedLeft);
    for (const std::int32_t value : usualValues(setting)) {
        const xaml::Controls::ToggleMenuFlyoutItem item;
        item.Text(valueWords(setting, value, decimalPoint()));
        item.IsChecked(now == value);
        item.Click([this, setting, value](const auto&, const auto&) {
            set(setting, value);
            model_.settle();
        });
        makeDense(item);
        usual_.Items().Append(item);
    }
    usual_.ShowAt(row.box);
}

}  // namespace snip::recorder::editor

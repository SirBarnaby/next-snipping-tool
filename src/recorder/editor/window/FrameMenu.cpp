#include "recorder/editor/window/FrameMenu.h"

#include "recorder/DecimalPoint.h"
#include "recorder/editor/EditorKeys.h"
#include "recorder/editor/EditorWords.h"
#include "recorder/editor/window/Dense.h"
#include "recorder/editor/window/Icons.h"
#include "text/Text.h"

#include <utility>

namespace snip::recorder::editor {
namespace {

constexpr Icon Stopwatch{.letter = 0xE916};

}  // namespace

FrameMenu::FrameMenu(EditorModel& model, bool isInside, Change change, std::function<void(Command)> run)
    : model_(model), isInside_(isInside), change_(std::move(change)), run_(std::move(run)) {}

void FrameMenu::begin() {
    menu_ = xaml::Controls::MenuFlyout();
    menu_.ShouldConstrainToRootBounds(isInside_);
}

void FrameMenu::addLine() { menu_.Items().Append(xaml::Controls::MenuFlyoutSeparator()); }

void FrameMenu::openForMarks(const xaml::UIElement& on, winrt::Windows::Foundation::Point at) {
    using enum Command;
    begin();
    for (const Command command : {CutMarks, CopyMarks, PasteMarks, DuplicateMarks, DeleteMarks}) {
        add(command);
    }
    addLine();
    add(ToFront);
    add(ToBack);
    if (model_.clip().frames.size() > 1) {
        addLine();
        add(ShowInAll);
        add(ShowInChosen);
    }
    menu_.ShowAt(on, at);
}

void FrameMenu::open(const xaml::UIElement& on, winrt::Windows::Foundation::Point at) {
    using enum Command;
    begin();
    for (const Command command : {Cut, Copy, Paste, Duplicate, Delete}) {
        add(command);
    }
    addLine();
    for (const Command command : {DeleteBefore, DeleteAfter, DeleteEveryOther, DeleteUnchanged}) {
        add(command);
    }
    addLine();
    addTimes();
    add(Reverse);
    add(AddReversed);
    addLine();
    add(SaveFrame);
    add(SelectAll);
    menu_.ShowAt(on, at);
}

void FrameMenu::add(Command command) {
    const CommandLook look = model_.look(command);
    const bool isChoice = command == Command::ShowInAll || command == Command::ShowInChosen;
    const auto choice = isChoice ? xaml::Controls::ToggleMenuFlyoutItem() : nullptr;
    const xaml::Controls::MenuFlyoutItem item = isChoice ? choice.as<xaml::Controls::MenuFlyoutItem>() : xaml::Controls::MenuFlyoutItem();
    if (isChoice) {
        choice.IsChecked(look.isChecked);
    }
    item.Text(look.name);
    item.IsEnabled(look.isOn);
    item.KeyboardAcceleratorTextOverride(keyWords(command));
    if (const Icon icon = iconOf(command); icon.letter != 0 || icon.drawing) {
        item.Icon(elementOf(icon));
    }
    item.Click([this, command](const auto&, const auto&) { run_(command); });
    makeDense(item);
    menu_.Items().Append(item);
}

void FrameMenu::addTimes() {
    const xaml::Controls::MenuFlyoutSubItem times;
    times.Text(text(Text::ShownFor));
    times.Icon(elementOf(Stopwatch));
    makeDense(times);
    const std::optional<std::int32_t> now = model_.value(Setting::Delay);
    for (const std::int32_t delay : usualValues(Setting::Delay)) {
        const xaml::Controls::ToggleMenuFlyoutItem item;
        item.Text(valueWords(Setting::Delay, delay, decimalPoint()));
        item.IsChecked(now == delay);
        item.Click([this, delay](const auto&, const auto&) {
            change_([&] { model_.set(Setting::Delay, delay); });
            model_.settle();
        });
        makeDense(item);
        times.Items().Append(item);
    }
    menu_.Items().Append(times);
}

}  // namespace snip::recorder::editor

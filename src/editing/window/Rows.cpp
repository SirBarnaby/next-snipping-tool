#include "editing/window/Rows.h"

#include "text/Text.h"

#include <algorithm>
#include <limits>
#include <utility>

namespace snip::editing {
namespace {

using xaml::Controls::TextBlock;

constexpr float Unlimited = std::numeric_limits<float>::infinity();
constexpr const wchar_t* Help[] = {L"ToolHelp"};

}  // namespace

Rows::Rows(const xaml::Controls::Grid& content) : content_(content) {}

void Rows::setWords(const wchar_t* name, const std::wstring& words) const { part<TextBlock>(content_, name).Text(words); }

void Rows::showPointed(const std::optional<PictureRoom::Pointed>& at) const {
    part<xaml::UIElement>(content_, L"PointPlace").Opacity(at ? 1 : 0);
    part<xaml::UIElement>(content_, L"PointColor").Opacity(at ? 1 : 0);  // and not gone, or the row would jump
    if (at) {
        setWords(L"PointPlace", text(Text::PlaceUnderPointer, {std::to_wstring(at->x), std::to_wstring(at->y)}));
        setWords(L"PointColorWords", colorWords(at->color));
        part<xaml::Controls::Border>(content_, L"PointColorShown").Background(xaml::Media::SolidColorBrush(controls::toColor(at->color)));
    }
}

void Rows::showProblem(const std::wstring& words, const PictureRoom& picture) const {
    part<xaml::UIElement>(content_, L"Problem").Visibility(visibleIf(!words.empty()));
    const auto problem = part<TextBlock>(content_, L"ProblemWords");
    if (std::wstring_view(problem.Text()) != words) {
        problem.Text(words);
        picture.say(words);
    }
}

// ---- When there is little room ----

// What matters least goes until the rest has room, whatever the size of the text.
void Rows::leaveOut(const wchar_t* row, std::span<const wchar_t* const> leastFirst) const {
    for (const wchar_t* const name : leastFirst) {
        part<xaml::UIElement>(content_, name).Visibility(xaml::Visibility::Visible);
    }
    const auto all = part<xaml::UIElement>(content_, row);
    for (const wchar_t* const name : leastFirst) {
        all.Measure({Unlimited, Unlimited});
        if (all.DesiredSize().Width <= content_.ActualWidth()) {
            break;
        }
        part<xaml::UIElement>(content_, name).Visibility(xaml::Visibility::Collapsed);
    }
    all.Measure({Unlimited, Unlimited});
    all.InvalidateMeasure();
}

void Rows::fitOptions(ToolOptions& options) {
    options.standIn(std::numeric_limits<double>::infinity());
    leaveOut(L"OptionsRow", Help);
    const xaml::Thickness around = part<xaml::Controls::Grid>(content_, L"OptionsRow").Padding();
    options.standIn(content_.ActualWidth() - around.Left - around.Right);
    keepHeightOfOptions();
}

bool Rows::foldOptions(ToolOptions& options, bool isOpen) {
    const auto row = part<xaml::Controls::Grid>(content_, L"OptionsRow");
    const auto more = part<xaml::UIElement>(content_, L"MoreOptions");
    row.Margin({});
    more.Visibility(xaml::Visibility::Collapsed);
    options.standIn(std::numeric_limits<double>::infinity());
    leaveOut(L"OptionsRow", Help);
    const double width = content_.ActualWidth();
    const bool isShort = row.DesiredSize().Width > width;
    if (isShort) {
        more.Visibility(xaml::Visibility::Visible);
        row.Measure({Unlimited, Unlimited});
        const double beside = row.DesiredSize().Width - part<xaml::UIElement>(content_, L"Options").DesiredSize().Width;
        options.standIn(width - beside, true);
        keepHeightOfOptions();
        if (isOpen) {
            const double one = row.MinHeight();
            options.standIn(width - beside);
            row.Measure({Unlimited, Unlimited});
            row.Margin({0, 0, 0, std::min(0.0, one - row.DesiredSize().Height)});  // so the picture stays where it is
            row.InvalidateMeasure();
        }
    } else {
        keepHeightOfOptions();
    }
    return isShort;
}

// With large text some tools need two rows for their options. The others leave that room then, or the picture
// would move up and down with every tool.
void Rows::keepHeightOfOptions() {
    constexpr double Least = 30;
    const auto row = part<xaml::Controls::Grid>(content_, L"OptionsRow");
    if (const double width = content_.ActualWidth(); std::exchange(optionsFitIn_, width) != width) {
        row.MinHeight(Least);
    }
    row.Measure({Unlimited, Unlimited});
    row.MinHeight(std::max<double>(row.MinHeight(), row.DesiredSize().Height));
    row.InvalidateMeasure();
}

// ---- Keys ----

xaml::DependencyObject Rows::focused() const {
    const auto root = content_.XamlRoot();
    return root ? xaml::Input::FocusManager::GetFocusedElement(root).try_as<xaml::DependencyObject>() : nullptr;
}

// With F6, and back with Shift.
void Rows::moveOn(std::span<const wchar_t* const> parts, bool back, const std::function<bool(std::wstring_view)>& enter) const {
    const int count = static_cast<int>(parts.size());
    int now = -1;
    for (xaml::DependencyObject at = focused(); at && now < 0; at = xaml::Media::VisualTreeHelper::GetParent(at)) {
        const auto element = at.try_as<xaml::FrameworkElement>();
        const auto found = std::ranges::find_if(parts, [&](const wchar_t* name) { return element && element.Name() == name; });
        now = found == parts.end() ? -1 : static_cast<int>(found - parts.begin());
    }
    now = now < 0 && back ? 0 : now;
    for (int i = 1; i <= count; ++i) {
        const wchar_t* const name = parts[static_cast<std::size_t>((now + (back ? count - i : i)) % count)];
        if (enter && enter(name)) {
            return;
        }
        const auto next = xaml::Input::FocusManager::FindFirstFocusableElement(part<xaml::DependencyObject>(content_, name)).try_as<xaml::Controls::Control>();
        if (next && next.Focus(xaml::FocusState::Keyboard)) {
            return;
        }
    }
}

}  // namespace snip::editing

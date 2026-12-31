#include "settings/SettingsWindow.h"

#include "controls/Parts.h"

#include "core/FileNames.h"
#include "core/PreviewMenu.h"
#include "core/Saving.h"
#include "text/Text.h"
#include "ui/Paint.h"
#include "ui/Sample.h"

#include <winrt/Windows.UI.Input.h>
#include <winrt/Windows.UI.h>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <tuple>
#include <utility>

namespace snip {

namespace {

namespace xaml = controls::xaml;
using xaml::Controls::Button;
using xaml::Controls::ComboBox;
using xaml::Controls::NavigationViewItem;
using xaml::Controls::Orientation;
using xaml::Controls::RadioButton;
using xaml::Controls::StackPanel;
using xaml::Controls::TextBlock;
using xaml::Controls::ToggleSwitch;

namespace sizes = look::settings;

constexpr wchar_t Icons[SettingsPages] = {look::icon::Settings, look::icon::Folder,   look::icon::Panel,
                                          look::icon::Preview,  look::icon::Pin,      look::icon::Gif,
                                          look::icon::Keyboard, look::icon::About};

winrt::hstring words(Text name) {
    return winrt::hstring(text(name));
}

TextBlock write(const winrt::hstring& what, double size, bool quiet = false) {
    TextBlock block;
    block.Text(what);
    block.FontSize(size);
    block.TextWrapping(xaml::TextWrapping::Wrap);
    if (quiet) {
        // As Windows writes its second lines, which aren't quiet in high contrast.
        block.Style(xaml::Markup::XamlReader::Load(LR"(<Style xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation" TargetType="TextBlock">
            <Setter Property="Foreground" Value="{ThemeResource SystemControlPageTextBaseMediumBrush}"/></Style>)")
                        .as<xaml::Style>());
    }
    return block;
}

// Windows puts the circle where words of the usual size are. This moves larger ones up to it.
RadioButton makeChoice(Text label, const wchar_t* group) {
    const TextBlock block = write(words(label), look::font::Body);
    block.SizeChanged([](const auto& sender, const auto&) {
        const auto block = sender.template as<TextBlock>();
        constexpr double MiddleOfCircle = 16;
        constexpr double AboveWords = 6;
        constexpr double MiddleOfLine = 0.616;  // of how far down the letters stand, in Segoe UI
        block.Margin({0, std::min(0.0, std::round(MiddleOfCircle - AboveWords - block.BaselineOffset() * MiddleOfLine)), 0, 0});
    });
    RadioButton choice;
    choice.Content(block);
    choice.GroupName(group);
    xaml::Automation::AutomationProperties::SetName(choice, words(label));
    return choice;
}

ToggleSwitch makeSwitch(Text label, bool on) {
    ToggleSwitch toggle;
    toggle.Header(winrt::box_value(words(label)));
    toggle.OnContent(winrt::box_value(words(Text::On)));
    toggle.OffContent(winrt::box_value(words(Text::Off)));
    toggle.IsOn(on);
    return toggle;
}

// What a shortcut does, in the words of its row.
Text nameOf(Shortcut Settings::* which) {
    return std::ranges::find(rowsOf(SettingsPage::Shortcuts), which, &PageRow::keys)->label;
}

bool isGone(const std::wstring& path) {
    // Asking a network folder can take a minute when it isn't there, so nobody asks.
    const bool isNetwork = path.starts_with(L"\\\\") || GetDriveTypeW(path.substr(0, 3).c_str()) == DRIVE_REMOTE;
    return !isNetwork && GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES;
}

xaml::Media::Imaging::WriteableBitmap toBitmap(const Image& image) {
    xaml::Media::Imaging::WriteableBitmap bitmap{nullptr};
    controls::copyInto(bitmap, image);
    return bitmap;
}

// The card while snips are saved, since it has every button that the page can take away.
Card sampleCard(const Folder& folder) {
    Saving saving(folder);
    saving.choose(folder);
    (void)saving.snipTaken(1);
    saving.saved(1);
    return saving.card().value();
}

// Without a box it only shows on something, so this is a piece of a dimmed screen with the lines.
Image drawBesideCrosshair(ui::Fonts& fonts, const ui::PanelLayout& layout, const ui::Colors& colors, bool useAccent, unsigned dpi) {
    const auto px = [dpi](int size) { return look::scaled(size, dpi); };
    const ui::Size size{px(sizes::CrosshairWidth), std::max(px(sizes::CrosshairHeight), px(sizes::CrosshairHeight) / 3 + 2 * layout.size.height)};
    const Point at{size.width / 3, size.height / 3};
    const Image words = ui::drawImage(layout.size, fonts, [&](const ui::Canvas& canvas, ID2D1RenderTarget&) { ui::paint(canvas, layout, colors); });
    const Image page = ui::samplePage(static_cast<std::uint32_t>(size.width), static_cast<std::uint32_t>(size.height));
    return ui::drawImage(size, fonts, [&](const ui::Canvas& canvas, ID2D1RenderTarget& target) {
        const Rect whole{0, 0, size.width, size.height};
        canvas.picture(whole, ui::toBitmap(target, page).Get());
        canvas.fill(whole, look::Dim);
        const look::Color line = useAccent ? colors.accent : look::rgb(0xFFFFFF);
        const int wide = px(look::LineWidth);
        for (const auto& [from, thick, color] : {std::tuple{wide, look::EdgeWidth, look::edgeBeside(line)}, std::tuple{0, wide, line}}) {
            canvas.fill({0, at.y + from, size.width, at.y + from + thick}, color);
            canvas.fill({at.x + from, 0, at.x + from + thick, size.height}, color);
        }
        const Point corner{at.x + px(look::panel::MinimalBeside) - look::EdgeWidth, at.y + px(look::panel::MinimalBelow) - look::EdgeWidth};
        canvas.picture({corner.x, corner.y, corner.x + layout.size.width, corner.y + layout.size.height}, ui::toBitmap(target, words).Get());
    });
}

}  // namespace

std::wstring supportDetails() {
    // What Windows says about itself here is only true for programs with a manifest, as this one.
    constexpr wchar_t Place[] = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
    const std::wstring build = readWords(HKEY_LOCAL_MACHINE, Place, L"CurrentBuild");
    const std::uint32_t update = readNumber(HKEY_LOCAL_MACHINE, Place, L"UBR").value_or(0);
    std::wstring details(text(Text::AppName));
    details += L" " + std::wstring(AppVersion) + L"\r\nWindows " + build + L"." + std::to_wstring(update);
    EnumDisplayMonitors(
        nullptr, nullptr,
        [](HMONITOR screen, HDC, LPRECT, LPARAM data) -> BOOL {
            MONITORINFOEXW about{};
            about.cbSize = sizeof about;
            DEVMODEW mode{};
            mode.dmSize = sizeof mode;
            if (GetMonitorInfoW(screen, &about) && EnumDisplaySettingsW(about.szDevice, ENUM_CURRENT_SETTINGS, &mode)) {
                *reinterpret_cast<std::wstring*>(data) += L"\r\nScreen " + std::to_wstring(mode.dmPelsWidth) + L" x " +
                                                          std::to_wstring(mode.dmPelsHeight) + L", " +
                                                          std::to_wstring(mode.dmDisplayFrequency) + L" Hz";
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&details));
    return details + L"\r\nScaling " + std::to_wstring(GetDpiForSystem() * 100 / 96) + L"%, text " +
           std::to_wstring(readWindowsLook().textPercent) + L"%";
}

SettingsWindow::SettingsWindow(Doors doors, const std::wstring& registry, const controls::ControlsWindow::Options& options)
    : doors_(std::move(doors)),
      store_(registry),
      settings_(store_.load()),
      folders_(store_.loadFolders()),
      window_(options) {
    window_.setTitle(std::wstring(text(Text::AppName)));
    window_.onEvent(store_.watch().changed(), [this] { readAgain(); });
    window_.onLookChanged([this](const WindowsLook&) { refresh(); });

    view_ = xaml::Controls::NavigationView();
    view_.PaneDisplayMode(xaml::Controls::NavigationViewPaneDisplayMode::Left);
    view_.IsBackButtonVisible(xaml::Controls::NavigationViewBackButtonVisible::Collapsed);
    view_.IsPaneToggleButtonVisible(false);
    view_.IsSettingsVisible(false);
    view_.OpenPaneLength(sizes::List);
    for (std::size_t i = 0; i < SettingsPages; ++i) {
        NavigationViewItem item;
        xaml::Controls::FontIcon icon;
        icon.FontFamily(xaml::Media::FontFamily(look::font::Icons));
        icon.Glyph(winrt::hstring(&Icons[i], 1));
        item.Icon(icon);
        item.Content(winrt::box_value(words(titleOf(static_cast<SettingsPage>(i)))));
        view_.MenuItems().Append(item);
    }
    view_.SelectionChanged([this](const auto& view, const auto&) {
        std::uint32_t place = 0;
        if (view.MenuItems().IndexOf(view.SelectedItem(), place) && static_cast<SettingsPage>(place) != page_) {
            showPage(static_cast<SettingsPage>(place));
        }
    });
    window_.setContent(view_);
    showPage(SettingsPage::General);
}

void SettingsWindow::showPage(SettingsPage page) {
    page_ = page;
    stopChoosing();
    problemWith_ = nullptr;
    refreshers_.clear();
    shortcuts_.clear();
    switches_.clear();
    looks_.clear();
    buttons_.clear();
    lists_.clear();

    const auto column = [] {
        StackPanel made;
        made.Spacing(sizes::Gap);
        made.MaxWidth(sizes::Most);
        made.HorizontalAlignment(xaml::HorizontalAlignment::Left);
        return made;
    };
    const StackPanel content = column();
    const StackPanel head = column();
    TextBlock title = write(words(titleOf(page)), look::font::Title);
    title.FontWeight(winrt::Windows::UI::Text::FontWeights::Light());
    xaml::Automation::AutomationProperties::SetHeadingLevel(title, xaml::Automation::Peers::AutomationHeadingLevel::Level1);
    head.Children().Append(title);
    if (page == SettingsPage::Gif && doors_.gifPage) {
        content.Children().Append(doors_.gifPage());
    } else {
        for (const PageRow& row : rowsOf(page)) {
            const bool isExample = row.kind == PageRow::Kind::LivePanel || row.kind == PageRow::Kind::LivePreview;
            const std::uint32_t before = content.Children().Size();
            add(isExample ? head : content, row);
            for (std::uint32_t i = before; row.isForFullPanel && i < content.Children().Size(); ++i) {
                refreshers_.push_back([this, part = content.Children().GetAt(i)] {
                    part.Visibility(settings_.panelMinimal ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
                });
            }
        }
    }
    if (page != SettingsPage::About) {
        Button reset = addButton(content, Text::ResetPage, [this] {
            change([this](Settings& settings) { resetPage(settings, page_); });
        });
        reset.Margin({0, sizes::Gap, 0, 0});
    }
    view_.Content(pageOf(head, content));
    view_.SelectedItem(view_.MenuItems().GetAt(static_cast<std::uint32_t>(page)));
    refresh();
}

// In high contrast Windows gives the chosen page the color for that, and its words the one that goes with
// it, but leaves out its icon.
void SettingsWindow::colorIcons() const {
    const auto& look = window_.look();
    for (std::uint32_t i = 0; i < view_.MenuItems().Size(); ++i) {
        const auto icon = view_.MenuItems().GetAt(i).as<NavigationViewItem>().Icon();
        const auto color = look.apps.chosenText;
        if (look.highContrast && color && i == static_cast<std::uint32_t>(page_)) {
            icon.Foreground(xaml::Media::SolidColorBrush({255, color->red, color->green, color->blue}));
        } else {
            icon.ClearValue(xaml::Controls::IconElement::ForegroundProperty());
        }
    }
}

// The title and what belongs to it, and the rest below. An example stays in sight while the switches for
// it scroll, unless the window is too low for both.
xaml::UIElement SettingsWindow::pageOf(const Panel& head, const Panel& content) {
    const xaml::Controls::ScrollViewer scroll;
    scroll.Content(content);
    const xaml::Controls::Grid whole;
    for (const auto unit : {xaml::GridUnitType::Auto, xaml::GridUnitType::Star}) {
        const xaml::Controls::RowDefinition row;
        row.Height(xaml::GridLengthHelper::FromValueAndType(1, unit));
        whole.RowDefinitions().Append(row);
    }
    xaml::Controls::Grid::SetRow(scroll, 1);
    whole.Children().Append(scroll);
    const auto place = [](const Panel& head, const Panel& content, const xaml::Controls::Grid& whole, bool isInPlace) {
        const auto wanted = isInPlace ? whole.Children() : content.Children();
        if (std::uint32_t at = 0; wanted.IndexOf(head, at)) {
            return;
        }
        for (const auto& children : {whole.Children(), content.Children()}) {
            if (std::uint32_t at = 0; children.IndexOf(head, at)) {
                children.RemoveAt(at);
            }
        }
        head.Margin(isInPlace ? xaml::Thickness{sizes::Side, sizes::Top, sizes::Side, sizes::Gap} : xaml::Thickness{});
        content.Margin({sizes::Side, isInPlace ? 0.0 : sizes::Top, sizes::Side, sizes::Side});
        wanted.InsertAt(0, head);
    };
    place(head, content, whole, false);
    if (const bool hasExample = head.Children().Size() > 1; hasExample) {
        // They only know each other from afar, or a page that was left would stay in memory.
        const auto look = [place, first = winrt::make_weak(head), rest = winrt::make_weak(content), all = winrt::make_weak(whole)](const auto&, const auto&) {
            const auto head = first.get();
            const auto content = rest.get();
            const auto whole = all.get();
            if (head && content && whole) {
                place(head, content, whole, whole.ActualHeight() >= sizes::Top + head.ActualHeight() + sizes::Gap + sizes::LeastBelow);
            }
        };
        whole.SizeChanged(look);
        head.SizeChanged(look);
        // The wheel is for what scrolls, also over what stays. Without a background it wouldn't be heard there.
        whole.Background(xaml::Media::SolidColorBrush(winrt::Windows::UI::Colors::Transparent()));
        whole.PointerWheelChanged([below = winrt::make_weak(scroll)](const auto& sender, const xaml::Input::PointerRoutedEventArgs& wheel) {
            if (const auto scroll = below.get()) {
                const int turned = wheel.GetCurrentPoint(sender.template as<xaml::UIElement>()).Properties().MouseWheelDelta();
                scroll.ChangeView(nullptr, scroll.VerticalOffset() - turned, nullptr);
            }
        });
    }
    return whole;
}

void SettingsWindow::add(const Panel& page, const PageRow& row) {
    using Kind = PageRow::Kind;
    switch (row.kind) {
        case Kind::Heading: {
            TextBlock heading = write(words(row.label), look::font::Heading);
            heading.Margin({0, sizes::AboveHeading, 0, 0});
            xaml::Automation::AutomationProperties::SetHeadingLevel(heading,
                                                                    xaml::Automation::Peers::AutomationHeadingLevel::Level2);
            page.Children().Append(heading);
            break;
        }
        case Kind::Help: {
            const bool isAboutPage = page.Children().Size() == 0;
            const TextBlock help = write(words(row.label), isAboutPage ? look::font::Body : look::font::Small, true);
            help.Margin({0, isAboutPage ? 0.0 : sizes::AboveHelp - sizes::Gap, 0, 0});  // close to what it speaks of
            page.Children().Append(help);
            break;
        }
        case Kind::FoldersHelp: {
            const TextBlock help = write({}, look::font::Body, true);
            page.Children().Append(help);
            refreshers_.push_back([this, help] {
                const bool isEmpty = std::ranges::all_of(folders_.numbered, &std::wstring::empty);
                help.Text(words(isEmpty ? Text::FoldersHelpEmpty : Text::FoldersHelp));
            });
            break;
        }
        case Kind::Switch: addSwitch(page, row); break;
        case Kind::TwoChoices: addTwoChoices(page, row); break;
        case Kind::Look: addLooks(page); break;
        case Kind::GifRate: addNumbers(page, row, &Settings::gifFramesPerSecond, gifRates()); break;
        case Kind::GifUpdateRate: addNumbers(page, row, &Settings::gifUpdatesPerSecond, gifUpdateRates()); break;
        case Kind::PinBorder: {
            std::vector<std::wstring> names;
            std::ranges::transform(pinBorders(), std::back_inserter(names), borderName);
            addChoice(page, row, &Settings::pinBorder, pinBorders(), names);
            break;
        }
        case Kind::PinBorderColor:
            addChoice(page, row, &Settings::pinBorderColor, pinBorderColors(), {words(Text::AccentBorder).c_str(), words(Text::GrayBorder).c_str()});
            break;
        case Kind::Shortcut: addShortcut(page, row); break;
        case Kind::StartAtSignIn: {
            const ToggleSwitch toggle = makeSwitch(row.label, doors_.startsAtSignIn());
            toggle.Toggled([this](const auto& sender, const auto&) {
                const bool on = sender.template as<ToggleSwitch>().IsOn();
                if (on != doors_.startsAtSignIn()) {
                    doors_.startAtSignIn(on);
                }
            });
            page.Children().Append(toggle);
            break;
        }
        case Kind::Folders: addFolders(page); break;
        case Kind::LivePanel: addLive(page, false); break;
        case Kind::LivePreview: addLive(page, true); break;
        case Kind::About: addAbout(page); break;
    }
}

void SettingsWindow::addSwitch(const Panel& page, const PageRow& row) {
    StackPanel both;
    both.Spacing(sizes::AboveHelp);
    const ToggleSwitch toggle = makeSwitch(row.label, settings_.*row.value);
    both.Children().Append(toggle);
    if (row.help) {
        both.Children().Append(write(words(*row.help), look::font::Small, true));
        xaml::Automation::AutomationProperties::SetHelpText(toggle, words(*row.help));
    }
    page.Children().Append(both);

    const auto value = row.value;
    toggle.Toggled([this, value](const auto& sender, const auto&) {
        const bool on = sender.template as<ToggleSwitch>().IsOn();
        // Also called when the window itself has set it, and then there is nothing to do.
        if (settings_.*value != on) {
            change([&](Settings& settings) { settings.*value = on; });
        }
    });
    const auto known = std::ranges::find(settingSwitches(), value, &SettingSwitch::value);
    const auto onlyWith = known == settingSwitches().end() ? nullptr : known->onlyWith;
    refreshers_.push_back([this, toggle, value, onlyWith] {
        toggle.IsOn(settings_.*value);
        toggle.IsEnabled(!onlyWith || settings_.*onlyWith);
    });
    switches_.emplace_back(value, toggle);
}

void SettingsWindow::addTwoChoices(const Panel& page, const PageRow& row) {
    StackPanel both;
    const auto value = row.value;
    for (const bool on : {false, true}) {
        const RadioButton choice = makeChoice(on ? row.other : row.label, words(row.label).c_str());
        choice.Checked([this, value, on](const auto&, const auto&) {
            if (settings_.*value != on) {
                change([&](Settings& settings) { settings.*value = on; });
            }
        });
        refreshers_.push_back([this, choice, value, on] { choice.IsChecked(settings_.*value == on); });
        both.Children().Append(choice);
    }
    page.Children().Append(both);
}

void SettingsWindow::addLooks(const Panel& page) {
    StackPanel all;
    constexpr std::pair<Look, Text> Looks[] = {
        {Look::LikeWindows, Text::LookLikeWindows}, {Look::WithExtras, Text::LookWithExtras}, {Look::Custom, Text::LookCustom}};
    for (const auto& [look, name] : Looks) {
        const RadioButton choice = makeChoice(name, L"Look");
        choice.Checked([this, look = look](const auto&, const auto&) { chooseLook(look); });
        refreshers_.push_back([this, choice, look = look] { choice.IsChecked(lookOf(settings_) == look); });
        all.Children().Append(choice);
        looks_.push_back(choice);
    }
    page.Children().Append(all);
}

void SettingsWindow::chooseLook(Look look) {
    const Look before = lookOf(settings_);
    if (look == before) {
        return;
    }
    if (before == Look::Custom) {
        // Kept, or one click would throw away what someone has put together.
        store_.keepLastCustom(settings_);
    }
    if (look == Look::Custom) {
        const Settings custom = store_.loadLastCustom();
        if (lookOf(custom) == Look::Custom) {
            change([&](Settings& settings) { copyExtras(settings, custom); });
        } else {
            refresh();  // there never was one. It becomes Custom with the first switch that is changed
        }
        return;
    }
    change([&](Settings& settings) { applyLook(settings, look); });
}

void SettingsWindow::addNumbers(const Panel& page, const PageRow& row, int Settings::* value, std::span<const int> allowed) {
    std::vector<std::wstring> names;
    std::ranges::transform(allowed, std::back_inserter(names), [](int number) { return std::to_wstring(number); });
    addChoice(page, row, value, allowed, names);
}

void SettingsWindow::addChoice(const Panel& page, const PageRow& row, int Settings::* value, std::span<const int> allowed,
                               const std::vector<std::wstring>& names) {
    ComboBox list;
    list.Header(winrt::box_value(words(row.label)));
    list.MinWidth(sizes::Choice);
    for (const std::wstring& name : names) {
        list.Items().Append(winrt::box_value(winrt::hstring(name)));
    }
    list.SelectionChanged([this, value, allowed](const auto& sender, const auto&) {
        const int place = sender.template as<ComboBox>().SelectedIndex();
        if (place >= 0 && allowed[static_cast<std::size_t>(place)] != settings_.*value) {
            change([&](Settings& settings) { settings.*value = allowed[static_cast<std::size_t>(place)]; });
        }
    });
    refreshers_.push_back([this, list, value, allowed] {
        const auto found = std::ranges::find(allowed, settings_.*value);
        list.SelectedIndex(static_cast<int>(found - allowed.begin()));
    });
    StackPanel both;
    both.Spacing(sizes::AboveHelp);
    both.Children().Append(list);
    if (row.help) {
        both.Children().Append(write(words(*row.help), look::font::Small, true));
        xaml::Automation::AutomationProperties::SetHelpText(list, words(*row.help));
    }
    page.Children().Append(both);
    lists_.push_back(list);
}

void SettingsWindow::addShortcut(const Panel& page, const PageRow& row) {
    const auto which = row.keys;
    StackPanel both;
    both.Orientation(Orientation::Horizontal);
    // Its name has a line of its own, or longer words would push the button away from those of the others.
    ToggleSwitch toggle = makeSwitch(row.label, (settings_.*which).isOn);
    toggle.Header(nullptr);
    xaml::Automation::AutomationProperties::SetName(toggle, words(row.label));
    toggle.Toggled([this, which](const auto& sender, const auto&) {
        switchShortcut(which, sender.template as<ToggleSwitch>().IsOn());
    });
    both.Children().Append(toggle);
    Button keys;
    keys.MinWidth(sizes::Keys);
    keys.VerticalAlignment(xaml::VerticalAlignment::Center);
    keys.Click([this, which](const auto&, const auto&) { chooseKeys(which); });
    keys.LostFocus([this, which](const auto&, const auto&) {
        if (choosing_ == which) {
            stopChoosing();
            refresh();
        }
    });
    both.Children().Append(keys);

    StackPanel all;
    all.Spacing(sizes::AboveHelp);
    all.Children().Append(write(words(row.label), look::font::Body));
    all.Children().Append(both);
    const TextBlock below = write({}, look::font::Small, true);
    all.Children().Append(below);
    page.Children().Append(all);
    shortcuts_.push_back({which, toggle, keys, below});
    refreshers_.push_back([this, now = shortcuts_.back(), help = row.help] { refreshShortcut(now, help); });
}

void SettingsWindow::refreshShortcut(const ShortcutRow& row, std::optional<Text> help) const {
    const Shortcut& now = settings_.*row.which;
    const std::wstring keys = choosing_ == row.which ? std::wstring(text(Text::PressNewKeys)) : keysOf(now);
    row.toggle.IsOn(now.isOn);
    row.keys.IsEnabled(now.isOn);
    row.keys.Content(winrt::box_value(winrt::hstring(keys)));
    xaml::Automation::AutomationProperties::SetName(
        row.keys, winrt::hstring(text(Text::KeysNamed, {text(nameOf(row.which)), keys})));
    const std::wstring below = problemWith_ == row.which              ? problem_
                               : now.isOn && store_.isTaken(row.which) ? std::wstring(text(Text::KeysTaken))
                               : help                                  ? std::wstring(text(*help))
                                                                       : std::wstring{};
    row.below.Text(winrt::hstring(below));
    row.below.Visibility(controls::visibleIf(!below.empty()));
    xaml::Automation::AutomationProperties::SetHelpText(row.keys, winrt::hstring(below));
}

void SettingsWindow::switchShortcut(Shortcut Settings::* which, bool on) {
    if ((settings_.*which).isOn == on) {
        return;  // the window itself has set it
    }
    problemWith_ = nullptr;
    if (const auto problem = on ? whyNot(which, settings_.*which) : std::nullopt) {
        // Another one got its keys meanwhile. That one has to change first, or this one.
        problemWith_ = which;
        problem_ = *problem;
        refresh();
        return;
    }
    change([&](Settings& settings) { (settings.*which).isOn = on; });
}

void SettingsWindow::chooseKeys(Shortcut Settings::* which) {
    const bool wasChoosing = choosing_ == which;
    stopChoosing();
    problemWith_ = nullptr;
    if (!wasChoosing) {
        choosing_ = which;
        // Windows waits for the key while this is called, so what follows comes after it.
        const auto isOver = std::make_shared<bool>(false);
        const auto pressed = [this, isOver](std::optional<Shortcut> keys) {
            window_.root().Dispatcher().RunAsync(winrt::Windows::UI::Core::CoreDispatcherPriority::High, [this, isOver, keys] {
                if (!*isOver) {
                    keysPressed(keys);
                }
            });
        };
        const auto listener = doors_.listenForKeys(pressed);
        listener_ = std::shared_ptr<void>(nullptr, [isOver, listener](void*) { *isOver = true; });
    }
    refresh();
}

void SettingsWindow::stopChoosing() {
    choosing_ = nullptr;
    listener_.reset();
}

void SettingsWindow::keysPressed(const std::optional<Shortcut>& keys) {
    const auto which = choosing_;
    const auto problem = keys ? whyNot(which, *keys) : std::nullopt;
    problemWith_ = problem ? which : nullptr;
    problem_ = problem.value_or(std::wstring{});
    if (problem) {
        refresh();  // and it goes on listening, for another try
    } else {
        stopChoosing();
        if (keys) {
            change([&](Settings& settings) { settings.*which = *keys; });
        }
        refresh();
    }
    const auto row = std::ranges::find(shortcuts_, which, &ShortcutRow::which);
    if (row != shortcuts_.end()) {
        controls::announce(row->keys, problem ? problem_ : keysOf(settings_.*which));
    }
}

std::optional<std::wstring> SettingsWindow::whyNot(Shortcut Settings::* which, const Shortcut& keys) const {
    if (!canBeShortcut(keys)) {
        return std::wstring(text(Text::KeysTooFew));
    }
    if (const auto other = otherWithSameKeys(settings_, which, keys)) {
        return text(Text::KeysInUse, {text(nameOf(other))});
    }
    // Its own are not free, because the app has them. Nor are those of Windows' own tool, which
    // the app gets in another way.
    const bool isOurs = (settings_.*which).isOn && hasSameKeys(keys, settings_.*which);
    const bool isWindowsOwn = which == &Settings::takeKeys && hasSameKeys(keys, Settings{}.takeKeys);
    if (!isOurs && !isWindowsOwn && !doors_.isFree(keys)) {
        return std::wstring(text(Text::KeysTaken));
    }
    return std::nullopt;
}

Button SettingsWindow::addButton(const Panel& page, Text label, std::function<void()> pressed) {
    Button button;
    button.Content(winrt::box_value(words(label)));
    button.Click([pressed = std::move(pressed)](const auto&, const auto&) { pressed(); });
    page.Children().Append(button);
    buttons_.push_back(button);
    return button;
}

void SettingsWindow::addFolders(const Panel& page) {
    StackPanel list;
    list.Spacing(sizes::BetweenFolders);
    page.Children().Append(list);
    Button add = addButton(page, Text::AddFolder, [this] {
        if (const auto picked = doors_.pickFolder()) {
            changeFolders([&](FolderSettings& folders) { folders.add(*picked); });
        }
    });
    refreshers_.push_back([this, list, add] {
        listFolders(list);
        // There are nine number keys, so there is no tenth folder.
        add.IsEnabled(std::ranges::any_of(folders_.numbered, &std::wstring::empty));
    });
}

void SettingsWindow::listFolders(const Panel& list) {
    list.Children().Clear();
    lists_.clear();
    std::erase_if(buttons_, [](const Button& button) { return button.Tag() != nullptr; });
    for (std::size_t i = 0; i < FolderSettings::Most; ++i) {
        const std::wstring& path = folders_.numbered[i];
        if (path.empty()) {
            continue;
        }
        const std::wstring name = folderName(path);
        StackPanel row;
        row.Orientation(Orientation::Horizontal);
        row.Spacing(sizes::BetweenFolders);

        ComboBox number;
        for (std::size_t n = 1; n <= FolderSettings::Most; ++n) {
            number.Items().Append(winrt::box_value(winrt::to_hstring(static_cast<std::uint32_t>(n))));
        }
        number.SelectedIndex(static_cast<int>(i));
        xaml::Automation::AutomationProperties::SetName(number, winrt::hstring(text(Text::NumberNamed, {name})));
        number.SelectionChanged([this, i](const auto& sender, const auto&) {
            const int place = sender.template as<ComboBox>().SelectedIndex();
            if (place >= 0 && static_cast<std::size_t>(place) != i) {
                // The one that has that number gets this one's, so none is ever lost.
                changeFolders([&](FolderSettings& folders) {
                    std::swap(folders.numbered[i], folders.numbered[static_cast<std::size_t>(place)]);
                });
            }
        });
        row.Children().Append(number);
        lists_.push_back(number);

        StackPanel about;
        about.Width(sizes::FolderName);
        TextBlock title = write(winrt::hstring(path == folders_.chosen ? name + L"  \u2022  " + std::wstring(text(Text::FolderInUse)) : name), look::font::Body);
        title.TextWrapping(xaml::TextWrapping::NoWrap);
        title.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
        about.Children().Append(title);
        TextBlock where = write(isGone(path) ? words(Text::FolderGone) : winrt::hstring(path), look::font::Small, true);
        where.TextWrapping(xaml::TextWrapping::NoWrap);
        where.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
        about.Children().Append(where);
        xaml::Controls::ToolTipService::SetToolTip(about, winrt::box_value(winrt::hstring(path)));
        row.Children().Append(about);

        Button remove = addButton(row, Text::RemoveFolder, [this, i] {
            // Only from this list. If it is in use, snips go on going there, because a silent stop
            // would cost some.
            changeFolders([&](FolderSettings& folders) { folders.numbered[i].clear(); });
        });
        remove.Tag(winrt::box_value(true));
        xaml::Automation::AutomationProperties::SetName(remove, winrt::hstring(text(Text::RemoveNamed, {name})));
        list.Children().Append(row);
    }
}

void SettingsWindow::addLive(const Panel& page, bool preview) {
    xaml::Controls::Image picture;
    picture.HorizontalAlignment(xaml::HorizontalAlignment::Left);
    picture.VerticalAlignment(xaml::VerticalAlignment::Top);
    xaml::Controls::Border room;  // as high as it can get, so that the switches below stay in place
    room.Child(picture);
    page.Children().Append(room);
    example_ = room;
    refreshers_.push_back([this, picture, room, preview] {
        const unsigned dpi = GetDpiForWindow(window_.window());
        const int textPercent = window_.look().textPercent;
        // Each as it will look, and the two can differ.
        const ui::Colors colors{.palette = preview ? window_.look().windows : window_.look().apps, .accent = window_.look().accent, .shades = window_.look().shades};
        const ui::MeasureWords measure = [this](std::wstring_view what, int size, int width) {
            return fonts_.measure(what, size, width);
        };
        // The one that is used, or was last, as it would stand there.
        const std::wstring& path = folders_.chosen.empty() ? folders_.lastUsed : folders_.chosen;
        const Folder folder = folderAt(path.empty() ? std::wstring(text(Text::SampleFolder)) : path);
        std::optional<Image> drawn;
        int most = 0;
        if (preview) {
            const Image page = ui::samplePage(1280, 720);
            const ui::PreviewSettings how{
                .dpi = dpi, .textPercent = textPercent, .likeWindows = lookOf(settings_) == Look::LikeWindows, .isOpen = true};
            Card card = sampleCard(folder);
            for (const Look look : {Look::WithExtras, Look::LikeWindows}) {
                Settings all = settings_;
                applyLook(all, look);
                Card each = card;
                keepWantedButtons(each, all);
                most = std::max(most, ui::layOutPreview(each, {1280, 720}, {dpi, textPercent, look == Look::LikeWindows, true}, measure).size.height);
            }
            keepWantedButtons(card, settings_);
            const auto layout = ui::layOutPreview(card, {1280, 720}, how, measure);
            drawn = ui::drawImage(layout.size, fonts_, [&](const ui::Canvas& canvas, ID2D1RenderTarget& target) {
                ui::paint(canvas, layout, colors, ui::toBitmap(target, page).Get());
            });
        } else {
            ui::PanelFacts facts = ui::samplePanel();
            facts.folder = folder.name;
            Settings all = settings_;
            for (const SettingSwitch& each : settingSwitches()) {
                if (each.onlyWith == &Settings::showPanel) {
                    all.*each.value = true;
                }
            }
            all.panelMinimal = false;
            most = ui::layOutPanel(all, facts, dpi, textPercent, measure).size.height;
            const auto layout = ui::layOutPanel(settings_, facts, dpi, textPercent, measure);
            if (settings_.showPanel && settings_.panelMinimal) {
                drawn = drawBesideCrosshair(fonts_, layout, colors, settings_.useAccent, dpi);
            } else if (settings_.showPanel && layout.size.width > 0) {
                drawn = ui::drawImage(layout.size, fonts_, [&](const ui::Canvas& canvas, ID2D1RenderTarget&) {
                    ui::paint(canvas, layout, colors);
                });
            }
        }
        // One pixel of the picture is one of the screen, whatever the scaling.
        const double scale = dpi / 96.0;
        room.MinHeight(most / scale);
        picture.Source(drawn ? toBitmap(*drawn) : nullptr);
        picture.Width(drawn ? drawn->width() / scale : 0);
        picture.Height(drawn ? drawn->height() / scale : 0);
    });
}

void SettingsWindow::addAbout(const Panel& page) {
    page.Children().Append(write(words(Text::AppName), look::font::Heading));
    page.Children().Append(write(winrt::hstring(text(Text::Version, {AppVersion})), look::font::Body));
    page.Children().Append(write(words(Text::ThanksToGifCam), look::font::Body, true));
    TextBlock done = write(words(Text::DetailsCopied), look::font::Body, true);
    done.Visibility(xaml::Visibility::Collapsed);
    xaml::Automation::AutomationProperties::SetLiveSetting(done, xaml::Automation::Peers::AutomationLiveSetting::Polite);
    (void)addButton(page, Text::CopyDetails, [this, done] {
        doors_.copyDetails(supportDetails());
        done.Visibility(xaml::Visibility::Visible);
    });
    page.Children().Append(done);
}

void SettingsWindow::change(const std::function<void(Settings&)>& how) {
    problemWith_ = nullptr;
    Settings after = settings_;
    how(after);
    store_.save(after, settings_);
    settings_ = after;
    refresh();
}

void SettingsWindow::changeFolders(const std::function<void(FolderSettings&)>& how) {
    FolderSettings after = folders_;
    how(after);
    store_.saveFolders(after, folders_);
    folders_ = after;
    refresh();
}

void SettingsWindow::readAgain() {
    store_.watch().listenAgain();
    const Settings settings = store_.load();
    const FolderSettings folders = store_.loadFolders();
    // Mostly it is our own change that comes back, and then nothing may move under the pointer. The
    // page of the shortcuts also shows what the app has to say about them, and nothing moves there.
    if (settings != settings_ || folders != folders_ || page_ == SettingsPage::Shortcuts) {
        settings_ = settings;
        folders_ = folders;
        refresh();
    }
}

void SettingsWindow::refresh() {
    colorIcons();
    for (const auto& each : refreshers_) {
        each();
    }
}

ToggleSwitch SettingsWindow::switchOf(bool Settings::* value) const {
    const auto found = std::ranges::find(switches_, value, &decltype(switches_)::value_type::first);
    return found == switches_.end() ? ToggleSwitch{nullptr} : found->second;
}

}  // namespace snip

#include "controls/TitleStrip.h"

#include "controls/Parts.h"
#include "theme/Look.h"
#include "win/Handle.h"

#include <dwmapi.h>
#include <shellapi.h>
#include <windowsx.h>

#include <algorithm>
#include <array>

namespace snip::controls {
namespace {

constexpr wchar_t CoverClass[] = L"SnippingTitle";

// Sizes and colors as in the title of Windows' own apps. Only Close has the colors of its own.
constexpr wchar_t StripMarkup[] = LR"(
<Grid xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation" xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml"
      Height="32" VerticalAlignment="Top" IsHitTestVisible="False" AutomationProperties.AccessibilityView="Raw">
  <Grid.Resources>
    <ResourceDictionary>
      <ResourceDictionary.ThemeDictionaries>
        <ResourceDictionary x:Key="Default">
          <SolidColorBrush x:Key="CloseGround" Color="#E81123"/>
          <SolidColorBrush x:Key="CloseSign" Color="#FFFFFF"/>
        </ResourceDictionary>
        <ResourceDictionary x:Key="HighContrast">
          <SolidColorBrush x:Key="CloseGround" Color="{ThemeResource SystemColorHighlightColor}"/>
          <SolidColorBrush x:Key="CloseSign" Color="{ThemeResource SystemColorHighlightTextColor}"/>
        </ResourceDictionary>
      </ResourceDictionary.ThemeDictionaries>
      <Style TargetType="FontIcon">
        <Setter Property="FontFamily" Value="{ThemeResource SymbolThemeFontFamily}"/>
        <Setter Property="FontSize" Value="10"/>
        <Setter Property="IsTextScaleFactorEnabled" Value="False"/>
        <Setter Property="Foreground" Value="{ThemeResource SystemControlForegroundBaseHighBrush}"/>
      </Style>
    </ResourceDictionary>
  </Grid.Resources>
  <Grid.ColumnDefinitions>
    <ColumnDefinition/>
    <ColumnDefinition Width="46"/>
    <ColumnDefinition Width="46"/>
    <ColumnDefinition Width="46"/>
  </Grid.ColumnDefinitions>
  <TextBlock x:Name="Title" Margin="12,0" VerticalAlignment="Center" FontSize="12" TextTrimming="CharacterEllipsis" TextWrapping="NoWrap"
             IsTextScaleFactorEnabled="False"/>
  <Grid x:Name="Minimize" Grid.Column="1">
    <Rectangle x:Name="MinimizeOver" Fill="{ThemeResource SystemControlHighlightListLowBrush}" Opacity="0"/>
    <Rectangle x:Name="MinimizeDown" Fill="{ThemeResource SystemControlHighlightListMediumBrush}" Opacity="0"/>
    <FontIcon Glyph="&#xE921;"/>
  </Grid>
  <Grid x:Name="Maximize" Grid.Column="2">
    <Rectangle x:Name="MaximizeOver" Fill="{ThemeResource SystemControlHighlightListLowBrush}" Opacity="0"/>
    <Rectangle x:Name="MaximizeDown" Fill="{ThemeResource SystemControlHighlightListMediumBrush}" Opacity="0"/>
    <FontIcon x:Name="MaximizeSign" Glyph="&#xE922;"/>
  </Grid>
  <Grid x:Name="Close" Grid.Column="3">
    <FontIcon Glyph="&#xE8BB;"/>
    <Grid x:Name="CloseOver" Opacity="0">
      <Rectangle Fill="{ThemeResource CloseGround}"/>
      <FontIcon Glyph="&#xE8BB;" Foreground="{ThemeResource CloseSign}"/>
    </Grid>
    <Rectangle x:Name="CloseDown" Fill="{ThemeResource SystemControlHighlightListMediumBrush}" Opacity="0"/>
  </Grid>
</Grid>)";

struct Button {
    LRESULT spot;  // as Windows calls it
    const wchar_t* name;
};
constexpr std::array Buttons{Button{HTMINBUTTON, L"Minimize"}, Button{HTMAXBUTTON, L"Maximize"}, Button{HTCLOSE, L"Close"}};

bool isButton(LRESULT spot) { return std::ranges::find(Buttons, spot, &Button::spot) != Buttons.end(); }

WPARAM commandOf(LRESULT button, HWND window) {
    switch (button) {
        case HTMINBUTTON: return SC_MINIMIZE;
        case HTMAXBUTTON: return IsZoomed(window) ? SC_RESTORE : SC_MAXIMIZE;
        default: return SC_CLOSE;
    }
}

int scaledFor(HWND window, int size) { return look::scaled(size, GetDpiForWindow(window)); }

// On this side of the screen, and only seen once the pointer comes there.
bool hidesTaskbar(HMONITOR screen, UINT side) {
    MONITORINFO monitor{.cbSize = sizeof monitor};
    if (!GetMonitorInfoW(screen, &monitor)) {
        return false;
    }
    APPBARDATA bar{.cbSize = sizeof bar, .uEdge = side, .rc = monitor.rcMonitor};
    return SHAppBarMessage(ABM_GETAUTOHIDEBAREX, &bar) != 0;
}

}  // namespace

TitleStrip::TitleStrip(HWND window)
    : window_(window), content_(xaml::Markup::XamlReader::Load(StripMarkup).as<xaml::Controls::Grid>()) {
    static const ATOM coverClass = [] {
        WNDCLASSW description{};
        description.style = CS_DBLCLKS;
        description.lpfnWndProc = onMouse;
        description.hInstance = GetModuleHandleW(nullptr);
        description.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        description.lpszClassName = CoverClass;
        return RegisterClassW(&description);
    }();
    content_.Visibility(xaml::Visibility::Collapsed);
    // It has no picture, so whatever is below it shows.
    cover_ = coverClass ? CreateWindowExW(WS_EX_LAYERED | WS_EX_NOREDIRECTIONBITMAP, CoverClass, L"", WS_CHILD, 0, 0, 0, 0, window, nullptr,
                                          GetModuleHandleW(nullptr), nullptr)
                        : nullptr;
    if (!cover_) {
        throwLastError("a window for the title");
    }
    SetWindowLongPtrW(cover_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    SetLayeredWindowAttributes(cover_, 0, 255, LWA_ALPHA);  // before this Windows sends it nothing
}

TitleStrip::~TitleStrip() {
    if (IsWindow(cover_)) {  // it goes with its parent
        SetWindowLongPtrW(cover_, GWLP_USERDATA, 0);
        DestroyWindow(cover_);
    }
}

void TitleStrip::show(bool isShown) {
    if (isShown == isShown_) {
        return;
    }
    isShown_ = isShown;
    content_.Visibility(visibleIf(isShown));
    point(HTNOWHERE, false);
    extendFrame();
    SetWindowPos(window_, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    fit();
}

void TitleStrip::setTitle(const std::wstring& title) const { part<xaml::Controls::TextBlock>(content_, L"Title").Text(title); }

// ---- The frame ----

int TitleStrip::frame() const {
    const UINT dpi = GetDpiForWindow(window_);
    return GetSystemMetricsForDpi(SM_CYSIZEFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
}

int TitleStrip::edge() const noexcept { return isShown_ && !IsZoomed(window_) ? 1 : 0; }

void TitleStrip::fit() {
    if (!isShown_) {
        ShowWindow(cover_, SW_HIDE);
        return;
    }
    RECT area{};
    GetClientRect(window_, &area);
    SetWindowPos(cover_, HWND_TOP, 0, 0, area.right, edge() + scaledFor(window_, Height), SWP_SHOWWINDOW | SWP_NOACTIVATE);
    // As it is called in Windows' icon font: ChromeRestore and ChromeMaximize.
    part<xaml::Controls::FontIcon>(content_, L"MaximizeSign").Glyph(IsZoomed(window_) ? L"\uE923" : L"\uE922");
}

// Without its title the window would have no edge at the top. Windows draws all that it would draw there, and the
// content covers it but for the first line.
void TitleStrip::extendFrame() const {
    RECT around{};
    const UINT dpi = GetDpiForWindow(window_);
    AdjustWindowRectExForDpi(&around, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);
    const MARGINS margins{.cyTopHeight = isShown_ ? static_cast<int>(-around.top) : 0};
    DwmExtendFrameIntoClientArea(window_, &margins);
}

std::optional<LRESULT> TitleStrip::fitClient(WPARAM wide, LPARAM data) const {
    if (!wide) {
        return std::nullopt;
    }
    RECT& place = reinterpret_cast<NCCALCSIZE_PARAMS*>(data)->rgrc[0];
    const LONG top = place.top;
    if (const LRESULT result = DefWindowProcW(window_, WM_NCCALCSIZE, wide, data); result != 0) {
        return result;
    }
    place.top = top;
    if (IsZoomed(window_)) {
        // Windows makes it larger than the screen then, by as much as its frame.
        place.top += frame();
        const HMONITOR screen = MonitorFromWindow(window_, MONITOR_DEFAULTTONEAREST);
        // A taskbar that hides only comes back if there is a line of the screen left for it.
        place.top += hidesTaskbar(screen, ABE_TOP) ? 1 : 0;
        place.bottom -= hidesTaskbar(screen, ABE_BOTTOM) ? 1 : 0;
        place.left += hidesTaskbar(screen, ABE_LEFT) ? 1 : 0;
        place.right -= hidesTaskbar(screen, ABE_RIGHT) ? 1 : 0;
    }
    return 0;
}

void TitleStrip::paintEdge() const {
    PAINTSTRUCT paint{};
    const HDC canvas = BeginPaint(window_, &paint);
    if (canvas) {
        RECT line = paint.rcPaint;
        line.bottom = std::min<LONG>(line.bottom, edge());
        FillRect(canvas, &line, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));  // black is clear there
        RECT rest = paint.rcPaint;
        rest.top = std::max<LONG>(rest.top, edge());
        FillRect(canvas, &rest, GetSysColorBrush(COLOR_WINDOW));  // only seen for a moment, while the window gets larger
    }
    EndPaint(window_, &paint);
}

std::optional<LRESULT> TitleStrip::handle(UINT message, WPARAM wide, LPARAM data) {
    if (!isShown_) {
        return std::nullopt;
    }
    switch (message) {
        case WM_NCCALCSIZE: return fitClient(wide, data);
        case WM_NCHITTEST: {
            const LRESULT usual = DefWindowProcW(window_, message, wide, data);
            return usual == HTCLIENT ? spotAt({GET_X_LPARAM(data), GET_Y_LPARAM(data)}) : usual;  // the other three sides are Windows'
        }
        case WM_NCACTIVATE:
            // Windows' own apps have a softer title while another window is in front.
            content_.Opacity(wide ? 1 : 0.6);
            return std::nullopt;
        case WM_DPICHANGED: extendFrame(); return std::nullopt;
        case WM_PAINT: paintEdge(); return 0;
        default: return std::nullopt;
    }
}

// ---- The mouse ----

LRESULT TitleStrip::spotAt(POINT onDesktop) const {
    RECT area{};
    GetWindowRect(cover_, &area);
    const int fromRight = static_cast<int>(area.right - onDesktop.x);
    const int width = scaledFor(window_, ButtonWidth);
    if (fromRight > 0 && fromRight <= 3 * width) {
        return Buttons[Buttons.size() - 1 - static_cast<std::size_t>((fromRight - 1) / width)].spot;
    }
    return !IsZoomed(window_) && onDesktop.y < area.top + frame() ? HTTOP : HTCAPTION;
}

void TitleStrip::point(LRESULT button, bool isDown) {
    pointed_ = button;
    pressed_ = isDown ? button : HTNOWHERE;
    for (const Button& each : Buttons) {
        const std::wstring name = each.name;
        part<xaml::UIElement>(content_, name + L"Over").Opacity(button == each.spot ? 1 : 0);
        part<xaml::UIElement>(content_, name + L"Down").Opacity(button == each.spot && isDown ? 1 : 0);
    }
}

// The menu that a right-click on any other title opens.
void TitleStrip::openMenu(POINT onDesktop) const {
    const HMENU menu = GetSystemMenu(window_, FALSE);
    const bool isMaximized = IsZoomed(window_) != 0;
    const auto turn = [menu](UINT command, bool isOn) { EnableMenuItem(menu, command, MF_BYCOMMAND | (isOn ? MF_ENABLED : MF_GRAYED)); };
    turn(SC_RESTORE, isMaximized);
    turn(SC_MOVE, !isMaximized);
    turn(SC_SIZE, !isMaximized);
    turn(SC_MAXIMIZE, !isMaximized);
    SetMenuDefaultItem(menu, SC_CLOSE, FALSE);
    const int command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, onDesktop.x, onDesktop.y, 0, window_, nullptr);
    if (command != 0) {
        PostMessageW(window_, WM_SYSCOMMAND, static_cast<WPARAM>(command), 0);
    }
}

LRESULT CALLBACK TitleStrip::onMouse(HWND cover, UINT message, WPARAM wide, LPARAM data) noexcept {
    auto* const self = reinterpret_cast<TitleStrip*>(GetWindowLongPtrW(cover, GWLP_USERDATA));
    try {
        return self ? self->hear(message, wide, data) : DefWindowProcW(cover, message, wide, data);
    } catch (...) {
        return DefWindowProcW(cover, message, wide, data);  // nothing may leave a window procedure
    }
}

LRESULT TitleStrip::hear(UINT message, WPARAM wide, LPARAM data) {
    const auto spot = static_cast<LRESULT>(wide);
    const POINT at{GET_X_LPARAM(data), GET_Y_LPARAM(data)};
    switch (message) {
        case WM_NCHITTEST: return spotAt(at);
        case WM_NCMOUSEMOVE: {
            const bool isHeld = isButton(spot) && pressed_ == spot && GetKeyState(VK_LBUTTON) < 0;
            if (spot != pointed_ || isHeld != (pressed_ != HTNOWHERE)) {
                point(isButton(spot) ? spot : HTNOWHERE, isHeld);
                TRACKMOUSEEVENT leaving{.cbSize = sizeof leaving, .dwFlags = TME_LEAVE | TME_NONCLIENT, .hwndTrack = cover_};
                TrackMouseEvent(&leaving);
            }
            return 0;
        }
        case WM_NCMOUSELEAVE: point(HTNOWHERE, false); return 0;
        case WM_NCLBUTTONDOWN:
        case WM_NCLBUTTONDBLCLK:
            if (isButton(spot)) {
                point(spot, true);
                return 0;
            }
            break;
        case WM_NCLBUTTONUP:
            if (isButton(spot)) {
                const bool isMeant = pressed_ == spot;
                point(spot, false);
                if (isMeant) {
                    PostMessageW(window_, WM_SYSCOMMAND, commandOf(spot, window_), data);
                }
                return 0;
            }
            break;
        case WM_NCRBUTTONUP:
            if (spot == HTCAPTION) {
                openMenu(at);
                return 0;
            }
            break;
        case WM_NCRBUTTONDOWN:
        case WM_NCRBUTTONDBLCLK: break;
        default: return DefWindowProcW(cover_, message, wide, data);
    }
    return SendMessageW(window_, message, wide, data);  // to be moved, sized or maximized by Windows
}

}  // namespace snip::controls

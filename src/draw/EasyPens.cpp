#include "draw/EasyPens.h"

#include "controls/Parts.h"
#include "win/Registry.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <utility>

namespace snip::draw {
namespace {

namespace xaml = controls::xaml;
using xaml::Controls::InkToolbarPenButton;
using xaml::Controls::InkToolbarTool;

// With what each of them draws until somebody has chosen something else, as in Windows' own app.
struct WindowsPen {
    InkToolbarTool tool{};
    const wchar_t* name = nullptr;
    std::uint32_t color = 0;
    int width = 0;
};
constexpr WindowsPen WindowsPens[] = {
    {InkToolbarTool::BallpointPen, L"Pen", 0xE61B1B, 4},
    {InkToolbarTool::Pencil, L"Pencil", 0x000000, 5},
    {InkToolbarTool::Highlighter, L"Highlighter", 0xFFE600, 12},
};
constexpr wchar_t ToolName[] = L"Tool";
constexpr wchar_t ColorName[] = L"Ink";  // after the name of the pen: 0xRRGGBB
constexpr wchar_t WidthName[] = L"Width";
constexpr wchar_t OldColorName[] = L"Color";  // the place in the list, as it was stored at first

int widthOf(const InkToolbarPenButton& pen) { return std::max(1, static_cast<int>(std::lround(pen.SelectedStrokeWidth()))); }

// 0xRRGGBB
std::uint32_t numberOf(winrt::Windows::UI::Color color) noexcept {
    return static_cast<std::uint32_t>(color.R) << 16 | static_cast<std::uint32_t>(color.G) << 8 | color.B;
}

// The place in the palette that comes nearest.
int nearestTo(const winrt::Windows::Foundation::Collections::IVector<xaml::Media::Brush>& palette, winrt::Windows::UI::Color wanted) {
    int nearest = 0;
    int least = 3 * 256;
    for (std::uint32_t i = 0; i < palette.Size(); ++i) {
        if (const auto brush = palette.GetAt(i).try_as<xaml::Media::SolidColorBrush>()) {
            const auto color = brush.Color();
            const int away = std::abs(color.R - wanted.R) + std::abs(color.G - wanted.G) + std::abs(color.B - wanted.B);
            if (away < least) {
                least = away;
                nearest = static_cast<int>(i);
            }
        }
    }
    return nearest;
}

}  // namespace

EasyPens::EasyPens(const xaml::Controls::InkToolbar& tools, const controls::ControlsWindow& window, std::wstring registry)
    : tools_(tools), window_(window), registry_(std::move(registry)) {}

EasyPens::~EasyPens() { *isThere_ = false; }

std::optional<std::uint32_t> EasyPens::read(const std::wstring& name) const noexcept { return readUserNumber(registry_.c_str(), name.c_str()); }

void EasyPens::find() {
    for (const auto& [tool, name, color, width] : WindowsPens) {
        if (const auto pen = tools_.GetToolButton(tool).try_as<InkToolbarPenButton>()) {
            pen.SelectedStrokeWidth(width);
            pens_.push_back({.button = pen, .name = name, .color = color});
        }
    }
}

// As the menu of a pen opens in high contrast, Windows shows other colors there, chooses the first of them,
// and says so as if a person had done it. From then on only what changes while the menu is open counts.
void EasyPens::colorChanged(std::size_t pen) {
    Pen& changed = pens_[pen];
    wasInHighContrast_ = wasInHighContrast_ || window_.look().highContrast;
    const auto brush = changed.button.SelectedBrush() ? changed.button.SelectedBrush().try_as<xaml::Media::SolidColorBrush>() : nullptr;
    if (brush && (changed.isMenuOpen || !wasInHighContrast_)) {
        const std::uint32_t now = numberOf(brush.Color());
        changed.isNew = changed.isNew || now != changed.color;
        changed.color = now;
    }
}

void EasyPens::bind(std::size_t pen) {
    pens_[pen].button.RegisterPropertyChangedCallback(InkToolbarPenButton::SelectedBrushProperty(),
                                                      [this, pen](const auto&, const auto&) { colorChanged(pen); });
    if (const auto menu = xaml::Controls::Primitives::FlyoutBase::GetAttachedFlyout(pens_[pen].button)) {
        // A moment later, when Windows is done with it.
        menu.Opened([this, pen, isThere = isThere_, here = tools_.Dispatcher()](const auto&, const auto&) {
            here.RunAsync(winrt::Windows::UI::Core::CoreDispatcherPriority::Low, [this, pen, isThere] {
                if (*isThere) {
                    pens_[pen].isMenuOpen = true;
                }
            });
        });
        menu.Closed([this, pen, isThere = isThere_](const auto&, const auto&) {
            if (*isThere) {
                pens_[pen].isMenuOpen = false;
            }
        });
    }
}

std::uint32_t EasyPens::loadLook(const Pen& pen) const {
    if (const auto width = read(pen.name + WidthName); width && *width >= pen.button.MinStrokeWidth() && *width <= pen.button.MaxStrokeWidth()) {
        pen.button.SelectedStrokeWidth(*width);
    }
    const auto stored = read(pen.name + ColorName);
    const auto place = read(pen.name + OldColorName);
    const auto palette = pen.button.Palette();
    const auto colors = palette ? palette.Size() : 0;
    if (!stored && place && *place < colors) {
        pen.button.SelectedBrushIndex(static_cast<int>(*place));
        const auto brush = palette.GetAt(*place).try_as<xaml::Media::SolidColorBrush>();
        return brush ? numberOf(brush.Color()) : pen.color;
    }
    const std::uint32_t color = stored.value_or(pen.color) & 0xFFFFFF;
    if (colors > 0) {
        pen.button.SelectedBrushIndex(nearestTo(palette, controls::toColor(color)));
    }
    return color;
}

void EasyPens::load() {
    const bool isFirst = pens_.empty();
    if (isFirst) {
        find();
    }
    for (std::size_t i = 0; i < pens_.size(); ++i) {
        pens_[i].color = loadLook(pens_[i]);  // after Windows has told of it as if a person had chosen it
        pens_[i].isNew = pens_[i].isMenuOpen = false;
        pens_[i].width = widthOf(pens_[i].button);
        if (isFirst) {
            bind(i);
        }
    }
    const auto last = read(ToolName);
    for (const WindowsPen& pen : WindowsPens) {
        if (last == static_cast<std::uint32_t>(pen.tool)) {
            tools_.ActiveTool(tools_.GetToolButton(pen.tool));
        }
    }
}

void EasyPens::save() const {
    if (pens_.empty()) {
        return;  // it was closed at once
    }
    const auto write = [this](const std::wstring& name, std::uint32_t value) {
        RegSetKeyValueW(HKEY_CURRENT_USER, registry_.c_str(), name.c_str(), REG_DWORD, &value, sizeof value);
    };
    for (const Pen& pen : pens_) {
        if (pen.isNew) {
            write(pen.name + ColorName, pen.color);
        }
        if (const int width = widthOf(pen.button); width != pen.width) {  // Pro mode has wider ones, and keeps them
            write(pen.name + WidthName, static_cast<std::uint32_t>(width));
        }
    }
    if (const auto active = tools_.ActiveTool()) {
        write(ToolName, static_cast<std::uint32_t>(active.ToolKind()));
    }
}

}  // namespace snip::draw

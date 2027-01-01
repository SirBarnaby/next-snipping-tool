#pragma once

#include "Picture.h"

#include "capture/Screen.h"
#include "core/Image.h"
#include "core/Rect.h"
#include "win/Com.h"

#include <windows.h>

#include <dwmapi.h>
#include <uiautomation.h>

#include <chrono>
#include <cwchar>
#include <optional>
#include <string>
#include <thread>
#include <vector>

// What a person sees of other programs' windows: which are there, what is in them and where, and
// pictures of the whole screen. For the probes that play a person.
namespace probe {

template <typename Holds>
bool waitUntil(Holds holds, int longestMs = 8000) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(longestMs);
    while (!holds()) {
        if (std::chrono::steady_clock::now() > end) {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
    }
    return true;
}

// The view is closed already then, and only fades. The mouse goes through it.
inline bool isLeavingView(HWND window, const wchar_t* kind) {
    return std::wcscmp(kind, L"SnippingView") == 0 && (GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TRANSPARENT) != 0;
}

// The first window of that kind that can be seen now, or the next one after another. Null if there is none.
inline HWND seenWindow(const wchar_t* kind, HWND after = nullptr) {
    for (HWND window = after; (window = FindWindowExW(nullptr, window, kind, nullptr)) != nullptr;) {
        DWORD cloaked = 0;
        DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
        if (IsWindowVisible(window) && cloaked == 0 && !isLeavingView(window, kind)) {
            return window;
        }
    }
    return nullptr;
}
inline std::vector<HWND> seenWindows(const wchar_t* kind) {
    std::vector<HWND> windows;
    for (HWND window = nullptr; (window = seenWindow(kind, window)) != nullptr;) {
        windows.push_back(window);
    }
    return windows;
}
inline snip::Rect placeOf(HWND window) {
    RECT place{};
    GetWindowRect(window, &place);
    return snip::capture::toRect(place);
}

// What the taskbar leaves of the main screen.
inline snip::Rect workArea() {
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    return snip::capture::toRect(work);
}

// What Narrator would find in a window.
class Reader {
public:
    struct Part {
        std::wstring name;
        snip::Rect place;
        bool isOn = false;
        bool isAway = false;
    };

    Reader() { snip::require(CoCreateInstance(CLSID_CUIAutomation8, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&automation_)), "UI Automation"); }

    // All of that kind, such as UIA_ButtonControlTypeId, whose name begins like this.
    [[nodiscard]] std::vector<Part> all(HWND window, CONTROLTYPEID kind, const std::wstring& begins = {}, bool alsoAway = false) const {
        std::vector<Part> parts;
        snip::ComPtr<IUIAutomationElement> root;
        snip::ComPtr<IUIAutomationCondition> isKind;
        snip::ComPtr<IUIAutomationElementArray> found;
        VARIANT value{};
        value.vt = VT_I4;
        value.lVal = kind;
        if (!window || FAILED(automation_->ElementFromHandle(window, &root)) || !root ||
            FAILED(automation_->CreatePropertyCondition(UIA_ControlTypePropertyId, value, &isKind)) ||
            FAILED(root->FindAll(TreeScope_Descendants, isKind.Get(), &found)) || !found) {
            return parts;
        }
        int count = 0;
        found->get_Length(&count);
        for (int i = 0; i < count; ++i) {
            snip::ComPtr<IUIAutomationElement> element;
            if (FAILED(found->GetElement(i, &element))) {
                continue;
            }
            if (auto part = partOf(*element.Get()); part && part->name.starts_with(begins) && (alsoAway || !part->isAway)) {
                parts.push_back(std::move(*part));
            }
        }
        return parts;
    }
    // Waits for the one that has this name, or whose name begins like this.
    [[nodiscard]] std::optional<Part> find(HWND window, CONTROLTYPEID kind, const std::wstring& name, bool isWhole = true,
                                           int longestMs = 8000) const {
        std::optional<Part> result;
        waitUntil([&] {
            for (const Part& part : all(window, kind, name)) {
                if (!isWhole || part.name == name) {
                    result = part;
                    return true;
                }
            }
            return false;
        }, longestMs);
        return result;
    }
    // A line of any menu that is open, whose name begins like this.
    [[nodiscard]] std::optional<Part> lineOfMenu(const std::wstring& begins, int longestMs = 4000) const {
        std::optional<Part> line;
        waitUntil([&] {
            const auto next = [](HWND after) { return FindWindowExW(nullptr, after, L"#32768", nullptr); };
            for (HWND menu = next(nullptr); menu && !line; menu = next(menu)) {
                if (const auto lines = all(menu, UIA_MenuItemControlTypeId, begins); IsWindowVisible(menu) && !lines.empty()) {
                    line = lines.front();
                }
            }
            return line.has_value();
        }, longestMs);
        return line;
    }
    // Where the keyboard is.
    [[nodiscard]] std::wstring focused() const {
        const std::vector<Part> around = aroundFocus();
        return around.empty() ? std::wstring{} : around.front().name;
    }
    // The same, and everything that it lies in, from the inside out. Narrator reads what is new of it whenever
    // the keyboard goes somewhere else.
    [[nodiscard]] std::vector<Part> aroundFocus() const {
        std::vector<Part> parts;
        snip::ComPtr<IUIAutomationTreeWalker> walker;
        snip::ComPtr<IUIAutomationElement> element;
        if (FAILED(automation_->get_ControlViewWalker(&walker)) || FAILED(automation_->GetFocusedElement(&element))) {
            return parts;
        }
        while (element) {
            if (auto part = partOf(*element.Get())) {
                parts.push_back(std::move(*part));
            }
            snip::ComPtr<IUIAutomationElement> next;
            if (FAILED(walker->GetParentElement(element.Get(), &next))) {
                break;
            }
            element = std::move(next);
        }
        return parts;
    }

private:
    static std::optional<Part> partOf(IUIAutomationElement& element) {
        BSTR name = nullptr;
        RECT place{};
        BOOL isOn = FALSE;
        BOOL isAway = TRUE;
        if (FAILED(element.get_CurrentName(&name))) {
            return std::nullopt;
        }
        std::wstring words = name ? name : L"";
        SysFreeString(name);
        element.get_CurrentBoundingRectangle(&place);
        element.get_CurrentIsEnabled(&isOn);
        element.get_CurrentIsOffscreen(&isAway);
        return Part{.name = std::move(words),
                    .place = snip::capture::toRect(place),
                    .isOn = isOn != FALSE,
                    .isAway = isAway != FALSE || place.right <= place.left};
    }

    snip::ComPtr<IUIAutomation> automation_;
};

// All of the main screen, as Windows puts it together. Windows that stay out of pictures aren't in it.
inline snip::Image pictureOfTheScreen() {
    const int width = GetSystemMetrics(SM_CXSCREEN);
    const int height = GetSystemMetrics(SM_CYSCREEN);
    snip::Image image(static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height));
    HDC const screen = GetDC(nullptr);
    HDC const memory = CreateCompatibleDC(screen);
    HBITMAP const bitmap = CreateCompatibleBitmap(screen, width, height);
    HGDIOBJ const before = SelectObject(memory, bitmap);
    BitBlt(memory, 0, 0, width, height, screen, 0, 0, SRCCOPY | CAPTUREBLT);
    CURSORINFO cursor{.cbSize = sizeof cursor};
    ICONINFO about{};
    if (GetCursorInfo(&cursor) && cursor.flags == CURSOR_SHOWING && GetIconInfo(cursor.hCursor, &about)) {
        DrawIconEx(memory, cursor.ptScreenPos.x - static_cast<int>(about.xHotspot), cursor.ptScreenPos.y - static_cast<int>(about.yHotspot),
                   cursor.hCursor, 0, 0, 0, nullptr, DI_NORMAL);
        DeleteObject(about.hbmMask);
        DeleteObject(about.hbmColor);
    }
    SelectObject(memory, before);
    BITMAPINFO format{};
    format.bmiHeader = {sizeof(BITMAPINFOHEADER), width, -height, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    GetDIBits(memory, bitmap, 0, static_cast<UINT>(height), image.pixels().data(), &format, DIB_RGB_COLORS);
    for (std::size_t i = snip::Image::BytesPerPixel - 1; i < image.pixels().size(); i += snip::Image::BytesPerPixel) {
        image.pixels()[i] = std::byte{0xFF};
    }
    DeleteObject(bitmap);
    DeleteDC(memory);
    ReleaseDC(nullptr, screen);
    return image;
}

// Where that is once it no longer moves. The card slides in, and so do menus, unless Windows' animations are off.
template <typename Find>
std::optional<Reader::Part> atRest(Find find) {
    std::optional<Reader::Part> part = find();
    waitUntil([&] {
        const std::optional<Reader::Part> before = part;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        part = find();
        return !part || (before && part->place == before->place);
    }, 3000);
    return part;
}

// Where to hold the bar at a recording to move its area.
inline std::optional<Reader::Part> arrowsIn(const Reader& reader, HWND bar) {
    return reader.find(bar, UIA_TextControlTypeId, L"Drag to move the area");
}

// A line in a list or a menu of Windows' controls, which can have a window of its own.
inline std::optional<Reader::Part> inAnyList(const Reader& reader, HWND window, const std::wstring& begins,
                                             const std::vector<CONTROLTYPEID>& kinds = {UIA_MenuItemControlTypeId, UIA_ListItemControlTypeId}) {
    const auto look = [&] {
        std::optional<Reader::Part> found;
        std::vector<HWND> windows{window};
        for (HWND list = nullptr; (list = FindWindowExW(nullptr, list, L"Xaml_WindowedPopupClass", nullptr)) != nullptr;) {
            windows.push_back(list);
        }
        for (const HWND each : windows) {
            for (const CONTROLTYPEID kind : kinds) {
                if (const auto parts = reader.all(each, kind, begins); !found && !parts.empty()) {
                    found = parts.front();
                }
            }
        }
        return found;
    };
    return waitUntil([&] { return look().has_value(); }, 4000) ? atRest(look) : std::nullopt;
}

}  // namespace probe

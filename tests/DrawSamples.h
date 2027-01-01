#pragma once

#include "KeysAndPresses.h"
#include "OnWindows.h"
#include "controls/Parts.h"
#include "draw/DrawWindow.h"
#include "draw/InkPaper.h"
#include "draw/SheetPainter.h"
#include "marks/InkStrokes.h"

#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.Numerics.h>
#include <winrt/Windows.UI.Input.Inking.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <functional>
#include <initializer_list>
#include <new>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

// For the tests of drawing on a snip: plain pictures, lines as Windows' ink has them, and the real window, which
// never reaches the screen here.
namespace snip::test {

namespace inking = winrt::Windows::UI::Input::Inking;

inline constexpr winrt::Windows::UI::Color Red{255, 255, 0, 0};
inline constexpr winrt::Windows::UI::Color Yellow{255, 255, 255, 0};
inline constexpr std::uint32_t White = 0xFFFFFFFF;

// A straight line from left to right, 10 wide.
inline draw::Strokes line(float y, winrt::Windows::UI::Color color = Red, bool isHighlighter = false, float from = 20, float to = 180) {
    inking::InkDrawingAttributes how;
    how.Color(color);
    how.Size({10, 10});
    how.IgnorePressure(true);
    how.DrawAsHighlighter(isHighlighter);
    inking::InkStrokeBuilder builder;
    builder.SetDefaultDrawingAttributes(how);
    const auto points = winrt::single_threaded_vector<inking::InkPoint>();
    for (int i = 0; i <= 10; ++i) {
        points.Append(inking::InkPoint({from + (to - from) * static_cast<float>(i) / 10, y}, 0.5f));
    }
    return winrt::single_threaded_vector<inking::InkStroke>(
        {builder.CreateStrokeFromInkPoints(points, winrt::Windows::Foundation::Numerics::float3x2::identity())});
}

inline std::uint32_t pixel(const Image& image, std::uint32_t x, std::uint32_t y) {
    std::uint32_t value = 0;
    std::memcpy(&value, image.row(y).data() + x * Image::BytesPerPixel, sizeof value);
    return value;
}

inline Image plain(std::uint32_t width, std::uint32_t height, std::uint32_t color = White) {
    Image image(width, height);
    auto* const pixels = reinterpret_cast<std::uint32_t*>(image.pixels().data());
    std::fill_n(pixels, std::size_t{width} * height, color);
    return image;
}

// Of both that the tests draw with: the pen's red and that of the shapes
inline int redIn(const Image& image, const Rect& area) {
    int red = 0;
    for (int y = area.top; y < area.bottom; ++y) {
        for (int x = area.left; x < area.right; ++x) {
            const std::uint32_t color = pixel(image, static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y));
            red += (color >> 16 & 0xFF) > 0xB0 && (color >> 8 & 0xFF) < 0x80 ? 1 : 0;
        }
    }
    return red;
}

// The window as the app has it, but nothing of it leaves this program.
struct Drawer {
    explicit Drawer(draw::Mode mode, Image picture = plain(200, 100), const link::Message::Saved& saved = {L"D:\\Work\\a.png", 5})
        : window({.picture = std::move(picture),
                  .snip = 7,
                  .saved = saved,
                  .mode = mode,
                  .registry = key.name(),
                  .isUnseen = true,
                  .write = [this](const Image& image) -> draw::DrawLife::Written {
                      if (hasNoMemory) {
                          throw std::bad_alloc();
                      }
                      if (isFull) {
                          return SaveFailure::DiskFull;
                      }
                      written.push_back(image);
                      return L"new.png";
                  },
                  .remove = [](const std::wstring&) {},
                  .isAppThere = [] { return true; },
                  .send =
                      [this](const link::Message& message) {
                          if (message.what == link::Message::What::RenewCopy && !isOnClipboard) {
                              return false;
                          }
                          if (message.what != link::Message::What::RenewCopy || !message.file.empty()) {
                              sent.push_back(message);
                          }
                          return true;
                      },
                  .startApp = [] {},
                  .choosePlace = [this](HWND, const std::wstring&) { return chosen; },
                  .keepMode = [this](draw::Mode chosenMode) { kept.push_back(chosenMode); },
                  .openSettings = [this] { ++settingsOpened; },
                  .chooseFile =
                      [this](HWND) {
                          ++filesAsked;
                          return file;
                      },
                  .choosePicture =
                      [this](HWND) {
                          if (isNoPicture) {
                              throw std::runtime_error("no picture");
                          }
                          return std::exchange(logo, std::nullopt);
                      },
                  .openWith = [this](HWND, const Image& image) { given.push_back(image); },
                  .print = [this](HWND, const Image& image) { given.push_back(image); },
                  .share = [this](HWND, const Image& image) { given.push_back(image); }}) {
        window.window().show();
        CHECK(until([this] { return content().IsLoaded() && content().ActualWidth() > 0; }));
    }

    void handle() {
        for (int i = 0; i < 5; ++i) {
            window.window().step(10);
        }
    }
    bool until(const std::function<bool()>& holds, DWORD longest = Patience) {
        return waitFor(holds, [this] { return window.window().step(10); }, longest);
    }
    // Whether it holds a moment after the key.
    bool afterKey(WORD which, std::initializer_list<int> held, const std::function<bool()>& holds) {
        pressKey(window.window().window(), which, held);
        const bool does = until(holds);
        BYTE none[256]{};
        SetKeyboardState(none);
        return does;
    }

    [[nodiscard]] controls::xaml::FrameworkElement content() { return window.face().content(); }
    template <typename Part>
    [[nodiscard]] Part part(const wchar_t* name) {
        return controls::part<Part>(content(), name);
    }
    [[nodiscard]] std::wstring focused() {
        const auto here = content().XamlRoot();
        const auto element = here ? controls::xaml::Input::FocusManager::GetFocusedElement(here) : nullptr;
        const auto found = element ? element.try_as<controls::xaml::FrameworkElement>() : nullptr;
        return found ? std::wstring(found.Name()) : std::wstring{};
    }
    [[nodiscard]] draw::DrawModel& model() { return window.model(); }
    [[nodiscard]] const marks::Marks& marks() { return window.model().sheet().marks; }
    [[nodiscard]] std::wstring title() {
        wchar_t words[256]{};
        GetWindowTextW(window.window().window(), words, 256);
        return words;
    }

    OwnKey key{L"Draw"};
    bool isFull = false;
    bool hasNoMemory = false;
    bool isOnClipboard = false;  // the snip, as far as the app says
    int settingsOpened = 0;
    int filesAsked = 0;
    std::optional<draw::NewSnip::Wanted> file;  // that the person chooses
    std::optional<Image> logo;                  // that is chosen to lie over the snip
    bool isNoPicture = false;
    std::vector<Image> given;     // to whatever else is there for pictures
    std::vector<Image> written;
    std::vector<link::Message> sent;
    std::vector<draw::Mode> kept;
    std::optional<std::wstring> chosen;
    draw::DrawWindow window;
};

}  // namespace snip::test

#pragma once

#include "Desktop.h"
#include "Hands.h"

#include "core/Image.h"
#include "files/Png.h"
#include "win/Clock.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

// Every picture that Windows makes of a part of the screen while something is done with the mouse, each with its
// time. Angles and lengths can be read from them.
namespace probe {

using snip::Image;

constexpr COLORREF Paper = RGB(0, 255, 0);  // nothing of Windows' own has this color, nor of ours

inline std::ofstream report;

inline void say(const std::string& line) {
    std::puts(line.c_str());
    std::fflush(stdout);
    report << line << '\n' << std::flush;
}

inline void save(const Image& image, const std::filesystem::path& file) {
    const auto bytes = snip::files::toPng(image);
    std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

// Squares whose corners can be found again in a turned picture
inline Image checkers(std::uint32_t width, std::uint32_t height, std::uint32_t side) {
    Image image(width, height);
    for (std::uint32_t y = 0; y < height; ++y) {
        for (std::uint32_t x = 0; x < width; ++x) {
            const bool isWhite = (x / side + y / side) % 2 == 0;
            const std::uint32_t pixel = isWhite ? 0xFFFFFFFF : 0xFF2040C0;
            std::memcpy(&image.row(y)[x * Image::BytesPerPixel], &pixel, sizeof pixel);
        }
    }
    return image;
}

// A part of the screen each time that Windows changes it. Only what differs is kept.
class Film {
public:
    struct Shot {
        snip::Time at;
        Image picture;
    };

    explicit Film(const Rect& part) : part_(part), thread_([this](const std::stop_token& stop) { run(stop); }) {}

    [[nodiscard]] std::vector<Shot> end() {
        thread_.request_stop();
        thread_.join();
        if (!failure_.empty()) {
            say("  the film stopped: " + failure_);
        }
        return std::move(shots_);
    }
    [[nodiscard]] int looks() const { return looks_; }

private:
    void run(const std::stop_token& stop) {
        try {
            const Screen screen = openScreen(true);
            const auto duplication = duplicate(screen);
            D3D11_TEXTURE2D_DESC description{};
            description.Width = static_cast<UINT>(part_.width());
            description.Height = static_cast<UINT>(part_.height());
            description.MipLevels = 1;
            description.ArraySize = 1;
            description.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            description.SampleDesc.Count = 1;
            description.Usage = D3D11_USAGE_STAGING;
            description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            ComPtr<ID3D11Texture2D> readable;
            require(screen.device->CreateTexture2D(&description, nullptr, &readable), "a texture to read");
            const D3D11_BOX box{static_cast<UINT>(part_.left), static_cast<UINT>(part_.top), 0, static_cast<UINT>(part_.right),
                                static_cast<UINT>(part_.bottom), 1};
            while (!stop.stop_requested()) {
                const Frame frame(duplication.Get(), 50);
                if (!frame.hasNewPicture()) {
                    continue;
                }
                ++looks_;
                screen.context->CopySubresourceRegion(readable.Get(), 0, 0, 0, 0, frame.texture(), 0, &box);
                D3D11_MAPPED_SUBRESOURCE mapped{};
                require(screen.context->Map(readable.Get(), 0, D3D11_MAP_READ, 0, &mapped), "reading the texture");
                Image picture = Image::fromRows(description.Width, description.Height,
                                                {static_cast<const std::byte*>(mapped.pData), std::size_t{mapped.RowPitch} * description.Height},
                                                mapped.RowPitch);
                screen.context->Unmap(readable.Get(), 0);
                if (shots_.empty() || !std::ranges::equal(shots_.back().picture.pixels(), picture.pixels())) {
                    shots_.push_back({snip::fromTicks(frame.presentedAt()), std::move(picture)});
                }
            }
        } catch (const std::exception& error) {
            failure_ = error.what();
        }
    }

    Rect part_;
    std::atomic<int> looks_ = 0;
    std::string failure_;
    std::vector<Shot> shots_;
    std::jthread thread_;
};

struct Step {
    const char* name;
    int ms;  // how long to look afterwards
    std::function<void()> act;
};

// Does one step after the other and says when each was, and when each picture.
inline void film(const std::filesystem::path& folder, const std::string& name, const Rect& part, const std::vector<Step>& steps) {
    Film film(part);
    sleepFor(300);  // until it looks
    std::vector<std::pair<snip::Time, std::string>> events;
    for (const Step& step : steps) {
        events.emplace_back(snip::now(), step.name);
        step.act();
        sleepFor(step.ms);
    }
    const int looks = film.looks();
    const auto shots = film.end();
    const auto ms = [&](snip::Time at) { return std::chrono::duration<double, std::milli>(at - events.front().first).count(); };
    say(std::format("{}: {} pictures of {} looks", name, shots.size(), looks));
    for (const auto& [at, what] : events) {
        say(std::format("  {:8.1f} ms  {}", ms(at), what));
    }
    std::ofstream times(folder / (name + ".txt"));
    for (const auto& [at, what] : events) {
        times << "event " << ms(at) << ' ' << what << '\n';
    }
    for (std::size_t i = 0; i < shots.size(); ++i) {
        const std::string file = std::format("{} {:03}.png", name, i);
        save(shots[i].picture, folder / file);
        times << "shot " << ms(shots[i].at) << ' ' << file << '\n';
    }
}

// Something of one color behind the notification. Not over the whole screen, since Windows holds notifications
// back while a program fills it.
class PaperWindow {
public:
    explicit PaperWindow(const Rect& place, COLORREF color = Paper) {
        WNDCLASSW description{};
        description.lpfnWndProc = handle;
        description.hInstance = GetModuleHandleW(nullptr);
        description.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        description.lpszClassName = L"SnippingProbePaper";
        RegisterClassW(&description);
        window_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST, description.lpszClassName, L"", WS_POPUP, place.left,
                                  place.top, place.width(), place.height(), nullptr, nullptr, description.hInstance, nullptr);
        SetWindowLongPtrW(window_, GWLP_USERDATA, static_cast<LONG_PTR>(color));
        ShowWindow(window_, SW_SHOWNOACTIVATE);
        UpdateWindow(window_);
    }
    ~PaperWindow() { DestroyWindow(window_); }
    PaperWindow(const PaperWindow&) = delete;
    PaperWindow& operator=(const PaperWindow&) = delete;

private:
    static LRESULT CALLBACK handle(HWND window, UINT message, WPARAM wide, LPARAM data) {
        if (message != WM_ERASEBKGND) {
            return DefWindowProcW(window, message, wide, data);
        }
        RECT all{};
        GetClientRect(window, &all);
        SetDCBrushColor(reinterpret_cast<HDC>(wide), static_cast<COLORREF>(GetWindowLongPtrW(window, GWLP_USERDATA)));
        FillRect(reinterpret_cast<HDC>(wide), &all, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        return 1;
    }

    HWND window_ = nullptr;
};

// Windows Server moves nothing at first.
inline void letWindowsMove() {
    BOOL before = FALSE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &before, 0);
    SystemParametersInfoW(SPI_SETCLIENTAREAANIMATION, 0, reinterpret_cast<void*>(TRUE), SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
    ANIMATIONINFO windows{.cbSize = sizeof windows, .iMinAnimate = TRUE};
    SystemParametersInfoW(SPI_SETANIMATION, sizeof windows, &windows, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
    say(std::format("animations were {}", before ? "on" : "off"));
    SystemParametersInfoW(SPI_GETDRAGFULLWINDOWS, 0, &before, 0);
    SystemParametersInfoW(SPI_SETDRAGFULLWINDOWS, TRUE, nullptr, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
    say(std::format("windows were dragged as {}", before ? "a whole" : "a frame"));
}

inline void sayWhichScreen() {
    DEVMODEW mode{.dmSize = sizeof mode};
    EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &mode);
    say(std::format("screen {}x{} at {} Hz, {} dpi", mode.dmPelsWidth, mode.dmPelsHeight, mode.dmDisplayFrequency, GetDpiForSystem()));
}

}  // namespace probe

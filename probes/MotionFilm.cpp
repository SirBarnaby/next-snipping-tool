// How Windows' own snipping bar and Windows' windows come and go, and ours beside them, picture by picture.
//
//   MotionFilm <folder> <SnippingInPictures.exe>

#include "Journey.h"

#include "core/Settings.h"
#include "settings/SettingsStore.h"
#include "win/Bitmap.h"
#include "win/Handle.h"

#include <cstdint>
#include <format>
#include <functional>
#include <string>
#include <thread>
#include <vector>

using namespace probe;
using snip::Settings;

namespace {

// A part of the screen each time that Windows changes it.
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
            say("        the film stopped: %s\n", failure_.c_str());
        }
        return std::move(shots_);
    }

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
                screen.context->CopySubresourceRegion(readable.Get(), 0, 0, 0, 0, frame.texture(), 0, &box);
                D3D11_MAPPED_SUBRESOURCE mapped{};
                require(screen.context->Map(readable.Get(), 0, D3D11_MAP_READ, 0, &mapped), "reading the texture");
                Image picture = Image::fromRows(description.Width, description.Height,
                                                {static_cast<const std::byte*>(mapped.pData), std::size_t{mapped.RowPitch} * description.Height},
                                                mapped.RowPitch);
                screen.context->Unmap(readable.Get(), 0);
                shots_.push_back({snip::fromTicks(frame.presentedAt()), std::move(picture)});
            }
        } catch (const std::exception& error) {
            failure_ = error.what();
        }
    }

    Rect part_;
    std::string failure_;
    std::vector<Shot> shots_;
    std::jthread thread_;
};

void pump(int ms) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    while (std::chrono::steady_clock::now() < end) {
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            DispatchMessageW(&message);
        }
        sleepFor(5);
    }
}

struct Move {
    const char* name;
    int ms;
    std::function<void()> act;
};
using Tell = std::function<std::string(const Image&)>;

void film(const char* name, const Rect& part, const std::vector<Move>& steps, const Tell& tell) {
    Film film(part);
    pump(300);
    std::vector<std::pair<snip::Time, std::string>> events;
    for (const Move& step : steps) {
        events.emplace_back(snip::now(), step.name);
        step.act();
        pump(step.ms);
    }
    const auto shots = film.end();
    const auto ms = [&](snip::Time at) { return std::chrono::duration<double, std::milli>(at - events.front().first).count(); };
    say("    %s, %zu pictures\n", name, shots.size());
    std::string before;
    auto event = events.begin();
    for (const auto& shot : shots) {
        for (; event != events.end() && event->first <= shot.at; ++event) {
            say("      %7.1f  -- %s\n", ms(event->first), event->second.c_str());
        }
        const std::string now = tell(shot.picture);
        if (now != before) {
            say("      %7.1f  %s\n", ms(shot.at), now.c_str());
            before = now;
        }
    }
}

void letWindowsMove(const Journey&) {
    BOOL before = FALSE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &before, 0);
    SystemParametersInfoW(SPI_SETCLIENTAREAANIMATION, 0, reinterpret_cast<void*>(TRUE), SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
    ANIMATIONINFO windows{.cbSize = sizeof windows, .iMinAnimate = TRUE};
    SystemParametersInfoW(SPI_SETANIMATION, sizeof windows, &windows, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
    BOOL dwm = FALSE;
    DwmIsCompositionEnabled(&dwm);
    say("        animations were %s, composition %s\n", before ? "on" : "off", dwm ? "on" : "off");
    (void)_wsystem(L"taskkill /f /im ShellExperienceHost.exe");
    sleepFor(3000);
}

// ---- How Windows closes windows

constexpr Rect Ground{200, 200, 900, 700};
constexpr Rect Place{400, 330, 700, 530};

HWND makeWindow(const wchar_t* kind, COLORREF color, DWORD style, DWORD extended, const Rect& place) {
    WNDCLASSW description{};
    description.lpfnWndProc = DefWindowProcW;
    description.hInstance = GetModuleHandleW(nullptr);
    description.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    description.hbrBackground = CreateSolidBrush(color);
    description.lpszClassName = kind;
    RegisterClassW(&description);
    return CreateWindowExW(extended | WS_EX_TOPMOST, kind, L"", style, place.left, place.top, place.width(), place.height(), nullptr, nullptr,
                           description.hInstance, nullptr);
}

void givePicture(HWND window) {
    SIZE size{Place.width(), Place.height()};
    const snip::Bitmap bitmap(size.cx, size.cy);
    for (int i = 0; i < size.cx * size.cy; ++i) {
        reinterpret_cast<std::uint32_t*>(bitmap.pixels)[i] = 0xFFFF0000;
    }
    const snip::Owned<HDC, DeleteDC> memory(CreateCompatibleDC(nullptr));
    const HGDIOBJ before = SelectObject(memory.get(), bitmap.handle.get());
    POINT start{};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    UpdateLayeredWindow(window, nullptr, nullptr, &size, memory.get(), &start, 0, &blend, ULW_ALPHA);
    SelectObject(memory.get(), before);
}

// Where red is, and how much of it in the middle.
std::string redIn(const Image& seen) {
    const int width = static_cast<int>(seen.width());
    const int height = static_cast<int>(seen.height());
    Rect box{width, height, 0, 0};
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            if ((pixelOf(seen, x, y) >> 16) > 6) {
                box = {std::min(box.left, x), std::min(box.top, y), std::max(box.right, x + 1), std::max(box.bottom, y + 1)};
            }
        }
    }
    if (box.left >= box.right) {
        return "nothing";
    }
    const std::uint32_t middle = pixelOf(seen, (box.left + box.right) / 2, (box.top + box.bottom) / 2);
    return std::format("{}x{} at {},{}  middle {:06X} = {:.2f}", box.width(), box.height(), box.left + Ground.left, box.top + Ground.top, middle,
                       (middle >> 16) / 255.0);
}

void closesWindows(const Journey&) {
    HWND const ground = makeWindow(L"ProbeGround", RGB(0, 255, 0), WS_POPUP, WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, Ground);
    ShowWindow(ground, SW_SHOWNOACTIVATE);
    UpdateWindow(ground);
    pump(400);
    struct Kind {
        const char* name;
        DWORD style;
        DWORD extended;
        bool hasPicture;
        bool hides;
    };
    for (const Kind& kind : {Kind{"a usual window", WS_OVERLAPPEDWINDOW, 0, false, false}, Kind{"a popup", WS_POPUP, 0, false, false},
                             Kind{"a popup with a caption", WS_POPUP | WS_CAPTION | WS_THICKFRAME, 0, false, false},
                             Kind{"a layered popup", WS_POPUP, WS_EX_LAYERED, true, false},
                             Kind{"a layered popup that is hidden", WS_POPUP, WS_EX_LAYERED, true, true},
                             Kind{"a layered one with a caption", WS_POPUP | WS_CAPTION | WS_THICKFRAME, WS_EX_LAYERED, true, false},
                             Kind{"a layered tool window", WS_POPUP, WS_EX_LAYERED | WS_EX_TOOLWINDOW, true, false}}) {
        HWND const window = makeWindow(L"ProbeRed", RGB(255, 0, 0), kind.style, kind.extended | WS_EX_NOACTIVATE, Place);
        const BOOL no = FALSE;
        DwmSetWindowAttribute(window, DWMWA_TRANSITIONS_FORCEDISABLED, &no, sizeof no);
        if (kind.hasPicture) {
            givePicture(window);
        }
        film(kind.name, Ground,
             {{"shown", 700, [&] { ShowWindow(window, SW_SHOWNOACTIVATE); UpdateWindow(window); }},
              {"closed", 700, [&] { kind.hides ? (void)ShowWindow(window, SW_HIDE) : (void)DestroyWindow(window); }}},
             redIn);
        if (kind.hides) {
            DestroyWindow(window);
        }
    }
    DestroyWindow(ground);
    pump(300);
}

// ---- The snipping bar

constexpr Rect Upper{0, 0, 1920, 520};
constexpr Rect Drawn{300, 300, 700, 500};

int greenOf(std::uint32_t color) { return static_cast<int>(color >> 8 & 0xFF); }
int partOf(const Image& seen, int x, int y) { return greenOf(pixelOf(seen, x, y)) * 100 / greenOf(colorAt(x, y)); }

std::string viewIn(const Image& seen) {
    const int column = 960 + 30;
    const double light = greenOf(pixelOf(seen, 20, 70)) / static_cast<double>(greenOf(colorAt(20, 70)));
    int bottom = 0;
    for (int y = 0; y < 80; ++y) {
        const std::uint32_t found = pixelOf(seen, column, y);
        const std::uint32_t paper = colorAt(column, y);
        for (int shift = 0; shift < 24; shift += 8) {
            const double wanted = (paper >> shift & 0xFF) * light;
            if (std::abs(wanted - (found >> shift & 0xFF)) > 14) {
                bottom = y + 1;
            }
        }
    }
    return std::format("light {:3} %  toolbar to {:2}  {:06X}  in the area {:3} %  edge {:06X} {:06X} {:06X}  at the screen's {:06X} {:06X}", partOf(seen, 20, 70),
                       bottom, pixelOf(seen, column, std::max(bottom - 5, 0)), partOf(seen, 500, 400), pixelOf(seen, 299, 400), pixelOf(seen, 300, 400), pixelOf(seen, 301, 400),
                       pixelOf(seen, 1, 300), pixelOf(seen, 8, 300));
}

void showsAView(const Journey& journey, bool isOurs) {
    const auto keys = [] { tapWith({VK_LWIN, VK_LSHIFT}, 'S'); };
    glideTo({960, 420});
    film("opens, and Esc", Upper, {{"Win+Shift+S", 1000, keys}, {"Esc", 700, [] { tap(VK_ESCAPE); }}}, viewIn);
    pump(1500);
    keys();
    pump(1200);
    glideTo({Drawn.left, Drawn.top});
    film("an area", Upper,
         {{"button down", 0, [] { sendMouse(MOUSEEVENTF_LEFTDOWN); }},
          {"dragged", 500, [] { glideTo({Drawn.right, Drawn.bottom}, 200); }},
          {"button up", 700, [] { sendMouse(MOUSEEVENTF_LEFTUP); }}},
         viewIn);
    pump(6500);  // until the notification has gone
    keys();
    pump(1200);
    if (isOurs) {
        const auto button = onTheToolbar(journey, L"Full screen snip");
        if (button) {
            glideTo(middleOf(button->place));
        }
    } else {
        glideTo({960 + 48, 25});
    }
    pump(300);
    film("the whole screen", Upper, {{"click", 900, [] { press(); letGo(); }}}, viewIn);
    pump(6500);
    tap(VK_ESCAPE);
    pump(1000);
}

void beside(const Journey& journey) {
    const snip::SettingsStore store(L"Software\\Snipping");
    const Settings ours = store.load();
    Settings windows = ours;
    windows.takeKeys.isOn = false;
    say("  Windows' own\n");
    store.save(ours, windows);
    pump(1000);
    showsAView(journey, false);
    say("  ours\n");
    store.save(windows, ours);
    pump(1000);
    showsAView(journey, true);
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    return play(argc, argv, {{"Animations on", letWindowsMove}, {"How Windows closes windows", closesWindows}, {"The view", beside}}, 0);
}

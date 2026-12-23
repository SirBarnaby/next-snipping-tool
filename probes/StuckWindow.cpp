// Can another thread take a window off the screen while the window's own thread hangs?
//
// The snip view covers the whole screen, so if it hangs, something else must take it away at
// once. This hangs the thread of a small colored square on purpose and tries each way.
//
//   StuckWindow [anyway] [noghosts]
//
// "anyway" also runs while the PC is locked. Windows still says what it did then, but nobody can
// see whether it is true. "noghosts" asks Windows not to show a "not responding" copy of a hung
// window (DisableProcessWindowsGhosting). Run it with and without.

#include "Desktop.h"

#include <dcomp.h>
#include <dwmapi.h>

#include <atomic>
#include <cstring>
#include <future>
#include <thread>

using probe::ComPtr;
using probe::require;
using probe::ticks;
using probe::toMs;

namespace {

constexpr int Side = 64;
constexpr COLORREF SquareColor = RGB(12, 200, 90);

// A square like our snip view: layered, on top, filled through DirectComposition.
class Square {
public:
    Square(const probe::Screen& screen, POINT place) : place_(place) {
        std::promise<void> ready;
        thread_ = std::thread([&, this] {
            create(screen);
            ready.set_value();
            MSG message;
            while (!hang_ && GetMessageW(&message, nullptr, 0, 0) > 0) {
                DispatchMessageW(&message);
            }
            while (hang_) {
                Sleep(10);  // answers nothing, like a thread that waits for something forever
            }
            DestroyWindow(window_);
        });
        ready.get_future().wait();
    }
    ~Square() {
        hang_ = false;
        PostMessageW(window_, WM_QUIT, 0, 0);
        thread_.join();
    }
    Square(const Square&) = delete;
    Square& operator=(const Square&) = delete;

    void hang() {
        hang_ = true;
        PostMessageW(window_, WM_NULL, 0, 0);
        Sleep(200);
    }
    [[nodiscard]] HWND window() const { return window_; }
    void empty() const {
        require(target_->SetRoot(nullptr), "SetRoot");
        require(device_->Commit(), "Commit");
    }
    [[nodiscard]] bool isSeen() const {
        HDC desktop = GetDC(nullptr);
        const COLORREF color = GetPixel(desktop, place_.x + Side / 2, place_.y + Side / 2);
        ReleaseDC(nullptr, desktop);
        return color == SquareColor;
    }

private:
    void create(const probe::Screen& screen) {
        WNDCLASSW description{};
        description.lpfnWndProc = DefWindowProcW;
        description.hInstance = GetModuleHandleW(nullptr);
        description.lpszClassName = L"ProbeStuck";
        RegisterClassW(&description);
        window_ = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_LAYERED |
                                      WS_EX_NOREDIRECTIONBITMAP,
                                  description.lpszClassName, L"", WS_POPUP, place_.x, place_.y, Side, Side, nullptr,
                                  nullptr, description.hInstance, nullptr);
        SetLayeredWindowAttributes(window_, 0, 255, LWA_ALPHA);
        ComPtr<IDXGIDevice> dxgi;
        require(screen.device.As(&dxgi), "IDXGIDevice");
        require(DCompositionCreateDevice(dxgi.Get(), IID_PPV_ARGS(&device_)), "DCompositionCreateDevice");
        require(device_->CreateTargetForHwnd(window_, TRUE, &target_), "CreateTargetForHwnd");
        ComPtr<IDCompositionVisual> visual;
        require(device_->CreateVisual(&visual), "CreateVisual");
        ComPtr<IDCompositionSurface> surface;
        require(device_->CreateSurface(Side, Side, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_ALPHA_MODE_IGNORE, &surface),
                "CreateSurface");
        ComPtr<ID3D11Texture2D> texture;
        POINT offset{};
        require(surface->BeginDraw(nullptr, IID_PPV_ARGS(&texture), &offset), "BeginDraw");
        std::vector<std::uint32_t> pixels(Side * Side, 0xFF0CC85Au);
        const D3D11_BOX box{static_cast<UINT>(offset.x),        static_cast<UINT>(offset.y),        0,
                            static_cast<UINT>(offset.x + Side), static_cast<UINT>(offset.y + Side), 1};
        screen.context->UpdateSubresource(texture.Get(), 0, &box, pixels.data(), Side * 4, 0);
        require(surface->EndDraw(), "EndDraw");
        require(visual->SetContent(surface.Get()), "SetContent");
        require(target_->SetRoot(visual.Get()), "SetRoot");
        require(device_->Commit(), "Commit");
        ShowWindow(window_, SW_SHOWNOACTIVATE);
    }

    POINT place_;
    HWND window_ = nullptr;
    std::atomic<bool> hang_ = false;
    ComPtr<IDCompositionDevice> device_;
    ComPtr<IDCompositionTarget> target_;
    std::thread thread_;
};

enum class Way { Nothing, Cloak, Transparent, Empty, HideAsync, MoveAsync };

const char* name(Way way) {
    switch (way) {
        case Way::Nothing: return "nothing (control)";
        case Way::Cloak: return "cloak (DWMWA_CLOAK)";
        case Way::Transparent: return "transparent (SetLayeredWindowAttributes)";
        case Way::Empty: return "empty its picture (DirectComposition)";
        case Way::HideAsync: return "hide (ShowWindowAsync)";
        default: return "move away (SetWindowPos, async)";
    }
}

const char* apply(Way way, const Square& square) {
    HWND window = square.window();
    BOOL worked = TRUE;
    const BOOL yes = TRUE;
    switch (way) {
        case Way::Nothing: break;
        case Way::Cloak: worked = SUCCEEDED(DwmSetWindowAttribute(window, DWMWA_CLOAK, &yes, sizeof yes)); break;
        case Way::Transparent: worked = SetLayeredWindowAttributes(window, 0, 0, LWA_ALPHA); break;
        case Way::Empty: square.empty(); break;
        case Way::HideAsync: worked = ShowWindowAsync(window, SW_HIDE); break;
        default:
            worked = SetWindowPos(window, nullptr, -30000, -30000, 0, 0,
                                  SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
    }
    return worked ? "accepted" : "refused";
}

void tryWay(const probe::Screen& screen, Way way, bool ghosts) {
    const RECT& area = screen.desc.DesktopCoordinates;
    Square square(screen, {area.right - 200, area.bottom - 200});
    Sleep(150);
    const bool before = square.isSeen();
    square.hang();
    const auto start = ticks();
    // On a thread of its own, so that a call that never returns is noticed too.
    auto call = std::async(std::launch::async, [&] { return apply(way, square); });
    const bool returned = call.wait_for(std::chrono::seconds(2)) == std::future_status::ready;
    const double took = toMs(ticks() - start);
    double gone = -1;
    while (toMs(ticks() - start) < 1000 && gone < 0) {
        gone = square.isSeen() ? -1 : toMs(ticks() - start);
        Sleep(1);
    }
    // Windows may put a "not responding" copy in place of a window that hangs for 5 seconds.
    Sleep(ghosts ? 6500 : 0);
    const bool seenLater = square.isSeen();
    DWORD cloaked = 0;
    DwmGetWindowAttribute(square.window(), DWMWA_CLOAKED, &cloaked, sizeof cloaked);
    std::printf("%-44s call: %s after %.2f ms   cloaked: %lu   ", name(way), returned ? call.get() : "NEVER RETURNED", took,
                cloaked);
    if (!before) {
        std::puts("NOT VISIBLE TO THE TEST, so it can't say whether it went away");
    } else if (gone < 0) {
        std::puts("still on screen after 1 s");
    } else {
        std::printf("gone after %.1f ms, back %s: %s\n", gone, ghosts ? "after 6.5 s" : "at once",
                    seenLater ? "YES" : "no");
    }
}

}  // namespace

int main(int argc, char** argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const auto isGiven = [&](const char* word) {
        return std::any_of(argv + 1, argv + argc, [&](const char* given) { return std::strcmp(given, word) == 0; });
    };
    const bool anyway = isGiven("anyway");
    if (isGiven("noghosts")) {
        DisableProcessWindowsGhosting();
        std::puts("without 'not responding' copies");
    }
    try {
        const probe::Screen screen = probe::openScreen(anyway);
        for (const Way way : {Way::Nothing, Way::Cloak, Way::Transparent, Way::Empty, Way::HideAsync, Way::MoveAsync}) {
            tryWay(screen, way, false);
        }
        std::puts("and whether it stays gone while Windows takes the program for hung");
        for (const Way way : {Way::Cloak, Way::Transparent, Way::Empty}) {
            tryWay(screen, way, true);
        }
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    return 0;
}
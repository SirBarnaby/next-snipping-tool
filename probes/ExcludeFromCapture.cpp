// Does a window marked WDA_EXCLUDEFROMCAPTURE stay out of our own pictures?
//
// Shows a small colored square in the lower right for under a minute, in the
// ways our windows could be built and revealed. It never takes focus or input.
//
// For each way it checks:
//  - an open duplication, while the square comes and goes
//  - a new duplication made just after the square appeared, as when S comes
//    before the first picture and the screen is dimmed first
//  - GDI
//  - what the mark reads after the square has gone again
// The same runs without the mark prove that the test can see the square at all.
//
// Found on Windows 10 19045: ShowWindow(SW_HIDE) drops the mark of a window that
// isn't layered. From then on it leaves a black area in the picture, also when it
// is marked again before or after showing. Layered windows keep the mark, and so
// do windows that stay shown and are only cloaked or emptied.

#include "Desktop.h"

#include <dcomp.h>
#include <dwmapi.h>

#include <array>
#include <cstdlib>
#include <string>

using probe::ComPtr;
using probe::Frame;
using probe::require;
using probe::Screen;
using probe::ticks;
using probe::toMs;

namespace {

constexpr int Side = 64;
constexpr std::uint32_t SquareBgr = 0x0CC85A;  // an unlikely green, as 0xRRGGBB

enum class Kind { Plain, Layered, Composed, ComposedLayered };

// How the square comes and goes between snips.
enum class Reveal {
    Show,           // ShowWindow
    MarkThenShow,   // ShowWindow, with the mark set again just before
    ShowThenMark,   // ShowWindow, with the mark set again just after
    Uncloak,        // always shown, hidden by DWMWA_CLOAK
    Content,        // always shown, but empty (DirectComposition only)
};

const char* name(Kind kind) {
    switch (kind) {
        case Kind::Plain: return "plain window";
        case Kind::Layered: return "layered window";
        case Kind::Composed: return "DirectComposition window";
        default: return "DirectComposition window, layered";
    }
}

const char* name(Reveal reveal) {
    switch (reveal) {
        case Reveal::Show: return "shown and hidden";
        case Reveal::MarkThenShow: return "marked again before showing";
        case Reveal::ShowThenMark: return "marked again after showing";
        case Reveal::Uncloak: return "cloaked and uncloaked";
        default: return "emptied and filled";
    }
}

void pump() {
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
        DispatchMessageW(&message);
    }
}

class Square {
public:
    Square(const Screen& screen, Kind kind, Reveal reveal, bool excluded, POINT place)
        : place_(place), reveal_(reveal), excluded_(excluded) {
        static const ATOM windowClass = registerClass();
        DWORD style = WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT;
        const bool layered = kind == Kind::Layered || kind == Kind::ComposedLayered;
        const bool composed = kind == Kind::Composed || kind == Kind::ComposedLayered;
        style |= layered ? WS_EX_LAYERED : 0;
        style |= composed ? WS_EX_NOREDIRECTIONBITMAP : 0;
        window_ = CreateWindowExW(style, MAKEINTATOM(windowClass), L"", WS_POPUP, place.x, place.y, Side, Side, nullptr,
                                  nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!window_) {
            throw std::runtime_error("CreateWindowEx failed");
        }
        const BOOL still = TRUE;
        DwmSetWindowAttribute(window_, DWMWA_TRANSITIONS_FORCEDISABLED, &still, sizeof still);
        if (layered) {
            SetLayeredWindowAttributes(window_, 0, 255, LWA_ALPHA);
        }
        if (composed) {
            compose(screen);
        }
        mark();
        if (reveal_ == Reveal::Uncloak || reveal_ == Reveal::Content) {
            disappear();
            ShowWindow(window_, SW_SHOWNOACTIVATE);
            pump();
        }
    }
    ~Square() { DestroyWindow(window_); }
    Square(const Square&) = delete;
    Square& operator=(const Square&) = delete;

    [[nodiscard]] DWORD affinity() const {
        DWORD affinity = 0;
        if (!GetWindowDisplayAffinity(window_, &affinity)) {
            throw std::runtime_error("GetWindowDisplayAffinity failed: " + std::to_string(GetLastError()));
        }
        return affinity;
    }
    void appear() const {
        if (reveal_ == Reveal::Uncloak) {
            cloak(FALSE);
        } else if (reveal_ == Reveal::Content) {
            fill(visual_.Get());
        } else {
            if (reveal_ == Reveal::MarkThenShow) {
                mark();
            }
            ShowWindow(window_, SW_SHOWNOACTIVATE);
            if (reveal_ == Reveal::ShowThenMark) {
                mark();
            }
            UpdateWindow(window_);
        }
        pump();
    }
    void disappear() const {
        if (reveal_ == Reveal::Uncloak) {
            cloak(TRUE);
        } else if (reveal_ == Reveal::Content) {
            fill(nullptr);
        } else {
            ShowWindow(window_, SW_HIDE);
        }
        pump();
    }
    [[nodiscard]] POINT middle() const { return {place_.x + Side / 2, place_.y + Side / 2}; }

private:
    static ATOM registerClass() {
        WNDCLASSW description{};
        description.lpfnWndProc = DefWindowProcW;
        description.hInstance = GetModuleHandleW(nullptr);
        description.hbrBackground =
            CreateSolidBrush(RGB(SquareBgr >> 16 & 0xFF, SquareBgr >> 8 & 0xFF, SquareBgr & 0xFF));
        description.lpszClassName = L"ProbeSquare";
        return RegisterClassW(&description);
    }

    void mark() const {
        if (!SetWindowDisplayAffinity(window_, excluded_ ? WDA_EXCLUDEFROMCAPTURE : WDA_NONE)) {
            throw std::runtime_error("SetWindowDisplayAffinity failed: " + std::to_string(GetLastError()));
        }
    }
    void cloak(BOOL cloaked) const {
        require(DwmSetWindowAttribute(window_, DWMWA_CLOAK, &cloaked, sizeof cloaked), "DWMWA_CLOAK");
    }
    void fill(IDCompositionVisual* visual) const {
        require(target_->SetRoot(visual), "SetRoot");
        require(composition_->Commit(), "Commit");
    }

    void compose(const Screen& screen) {
        ComPtr<IDXGIDevice> dxgi;
        require(screen.device.As(&dxgi), "IDXGIDevice");
        require(DCompositionCreateDevice(dxgi.Get(), IID_PPV_ARGS(&composition_)), "DCompositionCreateDevice");
        require(composition_->CreateTargetForHwnd(window_, TRUE, &target_), "CreateTargetForHwnd");
        require(composition_->CreateVisual(&visual_), "CreateVisual");
        ComPtr<IDCompositionSurface> surface;
        require(composition_->CreateSurface(Side, Side, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_ALPHA_MODE_IGNORE, &surface),
                "CreateSurface");
        ComPtr<ID3D11Texture2D> texture;
        POINT offset{};
        require(surface->BeginDraw(nullptr, IID_PPV_ARGS(&texture), &offset), "BeginDraw");
        std::array<std::uint32_t, Side * Side> pixels;
        pixels.fill(0xFF000000u | SquareBgr);
        const D3D11_BOX box{static_cast<UINT>(offset.x),        static_cast<UINT>(offset.y),        0,
                            static_cast<UINT>(offset.x + Side), static_cast<UINT>(offset.y + Side), 1};
        screen.context->UpdateSubresource(texture.Get(), 0, &box, pixels.data(), Side * 4, 0);
        require(surface->EndDraw(), "EndDraw");
        require(visual_->SetContent(surface.Get()), "SetContent");
        fill(visual_.Get());
    }

    HWND window_ = nullptr;
    POINT place_;
    Reveal reveal_;
    bool excluded_;
    ComPtr<IDCompositionDevice> composition_;
    ComPtr<IDCompositionTarget> target_;
    ComPtr<IDCompositionVisual> visual_;
};

enum class Found { Square, Black, Behind };

Found classify(std::uint32_t pixel) {
    const std::uint32_t color = pixel & 0xFFFFFF;
    return color == SquareBgr ? Found::Square : color == 0 ? Found::Black : Found::Behind;
}

struct Tally {
    int square = 0;
    int black = 0;
    int behind = 0;
    void add(Found found) {
        square += found == Found::Square ? 1 : 0;
        black += found == Found::Black ? 1 : 0;
        behind += found == Found::Behind ? 1 : 0;
    }
};

class PixelReader {
public:
    explicit PixelReader(const Screen& screen)
        : screen_(screen), pixel_(probe::makeTexture(screen, 1, 1, true)) {}

    // The point is on the desktop; the first screen need not start at 0, 0.
    [[nodiscard]] std::uint32_t read(ID3D11Texture2D* picture, POINT at) const {
        const auto x = static_cast<UINT>(at.x - screen_.desc.DesktopCoordinates.left);
        const auto y = static_cast<UINT>(at.y - screen_.desc.DesktopCoordinates.top);
        const D3D11_BOX box{x, y, 0, x + 1, y + 1, 1};
        screen_.context->CopySubresourceRegion(pixel_.Get(), 0, 0, 0, 0, picture, 0, &box);
        D3D11_MAPPED_SUBRESOURCE map{};
        require(screen_.context->Map(pixel_.Get(), 0, D3D11_MAP_READ, 0, &map), "Map");
        const auto value = *static_cast<const std::uint32_t*>(map.pData);
        screen_.context->Unmap(pixel_.Get(), 0);
        return value;
    }

private:
    const Screen& screen_;
    ComPtr<ID3D11Texture2D> pixel_;
};

std::uint32_t readWithGdi(POINT at) {
    HDC desktop = GetDC(nullptr);
    const COLORREF color = GetPixel(desktop, at.x, at.y);  // a one-pixel BitBlt from the screen
    ReleaseDC(nullptr, desktop);
    return static_cast<std::uint32_t>(GetRValue(color) << 16 | GetGValue(color) << 8 | GetBValue(color));
}

// Looks at every new picture for a while.
Tally watch(IDXGIOutputDuplication* duplication, const PixelReader& reader, POINT at, double ms) {
    Tally tally;
    const auto start = ticks();
    while (toMs(ticks() - start) < ms) {
        pump();
        const Frame frame(duplication, 5);
        if (frame.hasNewPicture()) {
            tally.add(classify(reader.read(frame.texture(), at)));
        }
    }
    return tally;
}

void add(Tally& total, const Tally& part) {
    total.square += part.square;
    total.black += part.black;
    total.behind += part.behind;
}

void print(const char* what, const Tally& tally) {
    std::printf("    %-44s square %3d   black %3d   what is behind %3d\n", what, tally.square, tally.black,
                tally.behind);
}

struct Case {
    Kind kind;
    Reveal reveal;
    bool excluded;
};

constexpr Case Cases[] = {
    {Kind::Plain, Reveal::Show, false},
    {Kind::Plain, Reveal::Show, true},
    {Kind::Plain, Reveal::MarkThenShow, true},
    {Kind::Plain, Reveal::ShowThenMark, true},
    {Kind::Layered, Reveal::Show, false},
    {Kind::Layered, Reveal::Show, true},
    {Kind::Composed, Reveal::Show, false},
    {Kind::Composed, Reveal::Show, true},
    {Kind::Composed, Reveal::MarkThenShow, true},
    {Kind::Composed, Reveal::ShowThenMark, true},
    {Kind::Composed, Reveal::Uncloak, false},
    {Kind::Composed, Reveal::Uncloak, true},
    {Kind::Composed, Reveal::Content, false},
    {Kind::Composed, Reveal::Content, true},
    {Kind::ComposedLayered, Reveal::Show, false},
    {Kind::ComposedLayered, Reveal::Show, true},
    {Kind::ComposedLayered, Reveal::Content, true},
};

void test(const Screen& screen, const Case& now, int rounds) {
    const RECT& area = screen.desc.DesktopCoordinates;
    const Square square(screen, now.kind, now.reveal, now.excluded, {area.right - 200, area.bottom - 200});
    const PixelReader reader(screen);
    Tally open;
    Tally fresh;
    Tally gdi;
    probe::Samples wait("    appearing to a new duplication's picture");
    int noPicture = 0;
    int markNone = 0;
    int markMonitor = 0;
    int markExclude = 0;

    {
        const auto duplication = probe::duplicate(screen);
        for (int round = 0; round < rounds; ++round) {
            square.appear();
            add(open, watch(duplication.Get(), reader, square.middle(), 80));
            gdi.add(classify(readWithGdi(square.middle())));
            square.disappear();
            const DWORD affinity = square.affinity();
            markNone += affinity == WDA_NONE ? 1 : 0;
            markMonitor += affinity == WDA_MONITOR ? 1 : 0;
            markExclude += affinity == WDA_EXCLUDEFROMCAPTURE ? 1 : 0;
            (void)watch(duplication.Get(), reader, square.middle(), 40);
        }
    }
    for (int round = 0; round < rounds; ++round) {
        const auto appeared = ticks();
        square.appear();
        {
            const auto duplication = probe::duplicate(screen);
            bool found = false;
            for (const auto start = ticks(); !found && toMs(ticks() - start) < 500;) {
                pump();
                const Frame frame(duplication.Get(), 20);
                found = frame.hasNewPicture();
                if (found) {
                    wait.add(toMs(ticks() - appeared));
                    fresh.add(classify(reader.read(frame.texture(), square.middle())));
                }
            }
            noPicture += found ? 0 : 1;
        }
        square.disappear();
        Sleep(30);
    }

    std::printf("%s, %s, %s\n", name(now.kind), name(now.reveal),
                now.excluded ? "left out of capture" : "not marked (control)");
    print("open duplication, every new picture", open);
    print("new duplication, first picture", fresh);
    print("GDI", gdi);
    std::printf("    mark once gone: none %d, black (monitor) %d, left out %d\n", markNone, markMonitor, markExclude);
    std::printf("    new duplications without a picture in 500 ms: %d of %d\n", noPicture, rounds);
    wait.print();
}
}  // namespace

int main(int argc, char** argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const int rounds = argc > 1 ? std::max(1, std::atoi(argv[1])) : 12;
    try {
        const Screen screen = probe::openScreen();
        for (const Case& now : Cases) {
            test(screen, now, rounds);
        }
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    return 0;
}

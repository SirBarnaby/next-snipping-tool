// Times reading the screen, without showing a window or keeping a picture.
//
// Questions it answers:
//  - What does a new desktop duplication cost, and how long until its first
//    real picture?
//  - Does that picture come from before or after the duplication was made, and
//    does it also come while the screen is quiet?
//  - What does the same picture cost through GDI?
//  - What does it cost to bring the picture back to system memory?

#include "Desktop.h"

#include <cstdlib>
#include <memory>
#include <random>

using probe::ComPtr;
using probe::Frame;
using probe::require;
using probe::Samples;
using probe::Screen;
using probe::ticks;
using probe::toMs;

namespace {

// Pauses of uneven length, so runs don't all start at the same point of a redraw.
class Pause {
public:
    void operator()() { Sleep(length_(random_)); }

private:
    std::minstd_rand random_{1};
    std::uniform_int_distribution<DWORD> length_{10, 35};
};

// Only a double check: a real screen of one flat colour is a valid picture.
bool isOneColor(const Screen& screen, ID3D11Texture2D* staging) {
    D3D11_MAPPED_SUBRESOURCE map{};
    require(screen.context->Map(staging, 0, D3D11_MAP_READ, 0, &map), "Map");
    const auto* base = static_cast<const std::byte*>(map.pData);
    const auto pixel = [&](UINT x, UINT y) {
        return *reinterpret_cast<const std::uint32_t*>(base + std::size_t{y} * map.RowPitch + std::size_t{x} * 4);
    };
    const std::uint32_t first = pixel(0, 0);
    bool same = true;
    for (UINT y = 0; y < screen.height() && same; y += 7) {
        for (UINT x = 0; x < screen.width() && same; x += 7) {
            same = pixel(x, y) == first;
        }
    }
    screen.context->Unmap(staging, 0);
    return same;
}

void timeNewDuplication(const Screen& screen, int runs) {
    Samples create("new duplication: create");
    Samples picture("new duplication: start to first picture");
    Samples held("new duplication: start to our own copy");
    Samples copy("copy on the graphics chip, finished");
    Samples back("read back to system memory");
    int emptyFirst = 0;
    int fromBefore = 0;
    int oneColor = 0;
    int none = 0;
    const auto kept = probe::makeTexture(screen, screen.width(), screen.height(), false);
    const auto staging = probe::makeTexture(screen, screen.width(), screen.height(), true);
    Pause pause;

    for (int run = 0; run < runs; ++run) {
        pause();
        const auto start = ticks();
        const auto duplication = probe::duplicate(screen);
        create.add(toMs(ticks() - start));
        bool found = false;
        for (int number = 0; !found && toMs(ticks() - start) < 1000; ++number) {
            const Frame frame(duplication.Get(), 200);
            found = frame.hasNewPicture();
            emptyFirst += number == 0 && frame.arrived() && !found ? 1 : 0;
            if (!found) {
                continue;
            }
            const auto arrived = ticks();
            screen.context->CopyResource(kept.Get(), frame.texture());
            probe::waitForGpu(screen);
            const auto copied = ticks();
            screen.context->CopyResource(staging.Get(), kept.Get());
            D3D11_MAPPED_SUBRESOURCE map{};
            require(screen.context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &map), "Map");
            screen.context->Unmap(staging.Get(), 0);
            const auto returned = ticks();
            picture.add(toMs(arrived - start));
            held.add(toMs(copied - start));
            copy.add(toMs(copied - arrived));
            back.add(toMs(returned - copied));
            fromBefore += frame.presentedAt() < start ? 1 : 0;
        }
        none += found ? 0 : 1;
        oneColor += found && isOneColor(screen, staging.Get()) ? 1 : 0;
    }
    create.print();
    picture.print();
    held.print();
    copy.print();
    back.print();
    std::printf("first frame empty: %d of %d, no picture within 1 s: %d\n", emptyFirst, runs, none);
    std::printf("picture dated before the start: %d, pictures of one flat color: %d\n", fromBefore, oneColor);
}

// How busy the screen is on its own. If few redraws bring a change here while
// every new duplication still gets its picture, a quiet screen is no obstacle.
void timeOpenDuplication(const Screen& screen, double ms) {
    const auto duplication = probe::duplicate(screen);
    Samples poll("open duplication: ask for changes");
    Samples gap("time between changes of the screen");
    std::int64_t last = 0;
    for (const auto start = ticks(); toMs(ticks() - start) < ms;) {
        {
            const auto asked = ticks();
            const Frame frame(duplication.Get(), 0);
            poll.add(toMs(ticks() - asked));
            if (frame.hasNewPicture()) {
                if (last != 0) {
                    gap.add(toMs(frame.presentedAt() - last));
                }
                last = frame.presentedAt();
            }
        }
        Sleep(5);
    }
    poll.print();
    gap.print();
}

struct DeleteDcAfter {
    using pointer = HDC;
    void operator()(HDC dc) const { DeleteDC(dc); }
};
struct ReleaseScreenDcAfter {
    using pointer = HDC;
    void operator()(HDC dc) const { ReleaseDC(nullptr, dc); }
};
struct DeleteBitmapAfter {
    using pointer = HBITMAP;
    void operator()(HBITMAP bitmap) const { DeleteObject(bitmap); }
};

void timeGdi(const Screen& screen, int runs) {
    const auto width = static_cast<int>(screen.width());
    const auto height = static_cast<int>(screen.height());
    BITMAPINFO info{};
    info.bmiHeader = {sizeof(BITMAPINFOHEADER), width, -height, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    void* bits = nullptr;
    // The bitmap is declared first, so it goes last, after the DC that holds it.
    const std::unique_ptr<HDC, ReleaseScreenDcAfter> desktop(GetDC(nullptr));
    const std::unique_ptr<HBITMAP, DeleteBitmapAfter> bitmap(
        CreateDIBSection(desktop.get(), &info, DIB_RGB_COLORS, &bits, nullptr, 0));
    const std::unique_ptr<HDC, DeleteDcAfter> memory(CreateCompatibleDC(desktop.get()));
    if (!desktop || !memory || !bitmap || !SelectObject(memory.get(), bitmap.get())) {
        throw std::runtime_error("GDI set-up failed");
    }
    Samples blit("GDI BitBlt to system memory");
    int failed = 0;
    Pause pause;
    for (int run = 0; run < runs; ++run) {
        pause();
        const auto start = ticks();
        const BOOL ok = BitBlt(memory.get(), 0, 0, width, height, desktop.get(), screen.desc.DesktopCoordinates.left,
                               screen.desc.DesktopCoordinates.top, SRCCOPY);
        GdiFlush();
        blit.add(toMs(ticks() - start));
        failed += ok ? 0 : 1;
    }
    blit.print();
    std::printf("BitBlt failures: %d\n", failed);
}

}  // namespace

int main(int argc, char** argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    // 300 runs with none over a limit show "1 in 100" with 95% confidence.
    const int runs = argc > 1 ? std::max(1, std::atoi(argv[1])) : 300;
    try {
        const Screen screen = probe::openScreen();
        timeOpenDuplication(screen, 3000);
        timeNewDuplication(screen, runs);
        timeOpenDuplication(screen, 3000);
        timeGdi(screen, runs);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    return 0;
}

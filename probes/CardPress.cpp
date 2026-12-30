// How our own card answers the mouse, filmed in the same way as Windows' own notification, see WindowsPress.
// Presses real buttons, so it refuses to start where somebody works.
//
//   CardPress <folder>

#include "Eyes.h"
#include "Film.h"
#include "Hands.h"

#include "core/Saving.h"
#include "ui/PreviewWindow.h"
#include "win/WindowsLook.h"

#include <windows.h>

#include <objbase.h>

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <thread>

namespace {

using namespace probe;
using namespace std::chrono_literals;
using snip::ui::PreviewWindow;

// The card on a thread of its own, as in the app. A click opens nothing here, but what it opens would be there
// after a while.
class CardThread {
public:
    CardThread() : thread_([this] { run(); }) { id_ = ready_.get_future().get(); }
    ~CardThread() {
        PostThreadMessageW(id_, WM_QUIT, 0, 0);
        thread_.join();
    }
    CardThread(const CardThread&) = delete;
    CardThread& operator=(const CardThread&) = delete;

    // Gives back where it is.
    Rect show() {
        std::promise<Rect> place;
        tell([&](PreviewWindow& card) {
            const auto picture = std::make_shared<const Image>(checkers(364, 220, 26));
            snip::Saving saving({L"C:\\Screenshots", L"Screenshots"});
            (void)saving.snipTaken(1);
            card.setAside(false);
            card.show(saving.card().value(), picture, {100, 100, 464, 320});
            RECT there{};
            GetWindowRect(card.window(), &there);
            place.set_value({there.left, there.top, there.right, there.bottom});
        });
        return place.get_future().get();
    }
    [[nodiscard]] Rect picture() {
        std::promise<Rect> place;
        tell([&](PreviewWindow& card) { place.set_value(card.layout().picture); });
        return place.get_future().get();
    }

private:
    using Work = std::function<void(PreviewWindow&)>;
    static constexpr UINT WorkMessage = WM_APP + 77;

    void tell(Work work) { PostThreadMessageW(id_, WorkMessage, 0, reinterpret_cast<LPARAM>(new Work(std::move(work)))); }

    void run() {
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        std::optional<PreviewWindow> card;
        UINT_PTR timer = 0;
        card.emplace(PreviewWindow::Events{.pressed = [](snip::Card::Button) { say("  a button"); },
                                           .clicked =
                                               [&] {
                                                   say("  clicked");
                                                   timer = SetTimer(nullptr, 0, 400, nullptr);
                                               },
                                           .draggedOut = [] { say("  dragged out"); },
                                           .menuWanted = [](POINT) {},
                                           .closed = [] { say("  closed"); },
                                           .playWanted = [] {}},
                     PreviewWindow::Options{.leastStay = 60s});
        card->setLook(snip::readWindowsLook(), false);
        MSG message;
        PeekMessageW(&message, nullptr, 0, 0, PM_NOREMOVE);
        ready_.set_value(GetCurrentThreadId());
        while (GetMessageW(&message, nullptr, 0, 0) > 0) {
            if (!message.hwnd && message.message == WorkMessage) {
                const std::unique_ptr<Work> work(reinterpret_cast<Work*>(message.lParam));
                (*work)(*card);
            } else if (!message.hwnd && message.message == WM_TIMER && message.wParam == timer) {
                KillTimer(nullptr, timer);
                card->setAside(true);
            } else {
                DispatchMessageW(&message);
            }
        }
        card.reset();
        CoUninitialize();
    }

    std::promise<DWORD> ready_;
    DWORD id_ = 0;
    std::thread thread_;
};

void filmCard(const std::filesystem::path& folder) {
    const Rect work = workArea();
    const Rect part{work.right - 460, work.bottom - 460, work.right, work.bottom};
    const PaperWindow paper(part);
    CardThread card;
    const Point away{work.left + 200, work.top + 200};
    struct Place {
        const char* name;
        double right;
        double down;
    };
    for (const Place& place : {Place{"upper left", 0.06, 0.08}, Place{"upper right", 0.94, 0.08}, Place{"lower left", 0.06, 0.92},
                               Place{"lower right", 0.94, 0.92}, Place{"middle", 0.5, 0.5}, Place{"left", 0.06, 0.5}}) {
        glideTo(away);
        const Rect seen = card.show();
        const Rect picture = card.picture();
        const Point at{seen.left + picture.left + static_cast<int>(picture.width() * place.right),
                       seen.top + picture.top + static_cast<int>(picture.height() * place.down)};
        say(std::format("card at {},{} {}x{}, pressed at {},{}", seen.left - part.left, seen.top - part.top, seen.width(), seen.height(), at.x - part.left,
                        at.y - part.top));
        sleepFor(300);
        film(folder, std::string("card ") + place.name, part,
             {{"pointer comes", 500, [&] { moveTo(at); }},
              {"down", 700, [] { sendMouse(MOUSEEVENTF_LEFTDOWN); }},
              {"up", 1200, [] { sendMouse(MOUSEEVENTF_LEFTUP); }}});
    }
    const auto middle = [&] {
        glideTo(away);
        const Rect seen = card.show();
        const Rect picture = card.picture();
        sleepFor(300);
        return Point{seen.left + picture.left + picture.width() / 4, seen.top + picture.top + picture.height() / 4};
    };
    const Point tapped = middle();
    film(folder, "card tap", part,
         {{"pointer comes", 500, [&] { moveTo(tapped); }}, {"down", 20, [] { sendMouse(MOUSEEVENTF_LEFTDOWN); }}, {"up", 1200, [] { sendMouse(MOUSEEVENTF_LEFTUP); }}});
    const Point pushed = middle();
    film(folder, "card push", part,
         {{"pointer comes", 500, [&] { moveTo(pushed); }},
          {"down", 400, [] { sendMouse(MOUSEEVENTF_LEFTDOWN); }},
          {"to the right", 300, [&] { glideTo({pushed.x + 60, pushed.y}, 400); }},
          {"up", 700, [] { sendMouse(MOUSEEVENTF_LEFTUP); }}});
}

}  // namespace

int wmain(int count, wchar_t** words) {
    if (count < 2 || !mayPlayAPerson()) {
        std::puts("Only for a machine on which nobody works.");
        return 2;
    }
    try {
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        const std::filesystem::path folder = std::filesystem::absolute(words[1]);
        std::filesystem::create_directories(folder);
        report.open(folder / "report.txt");
        sayWhichScreen();
        letWindowsMove();
        filmCard(folder);
        return 0;
    } catch (const std::exception& error) {
        std::puts(error.what());
        return 1;
    }
}

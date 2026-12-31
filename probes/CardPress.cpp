// How our own card answers the mouse, filmed in the same way as Windows' own notification, see WindowsPress.
// Presses real buttons, so it refuses to start where somebody works.
//
//   CardPress <folder>

#include "Eyes.h"
#include "Film.h"
#include "Hands.h"

#include "app/Shell.h"
#include "core/Saving.h"
#include "ui/PreviewWindow.h"
#include "ui/Sample.h"
#include "win/Bitmap.h"
#include "win/Com.h"
#include "win/WindowsLook.h"

#include <windows.h>

#include <ole2.h>
#include <shellapi.h>
#include <shlguid.h>
#include <shlobj.h>
#include <shobjidl.h>

#include <array>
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

// Whether Windows takes a picture for the pointer at all
void sayWhetherItCanHang(const std::filesystem::path& path) {
    snip::ComPtr<IShellItem> file;
    snip::ComPtr<IDataObject> data;
    snip::ComPtr<IDragSourceHelper> helper;
    (void)SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&file));
    (void)file->BindToHandler(nullptr, BHID_DataObject, IID_PPV_ARGS(&data));
    const HRESULT found = CoCreateInstance(CLSID_DragDropHelper, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&helper));
    snip::Bitmap bitmap(96, 60);
    SHDRAGIMAGE how{.sizeDragImage = {96, 60}, .ptOffset = {48, 60}, .hbmpDragImage = bitmap.handle.get(), .crColorKey = CLR_NONE};
    const HRESULT taken = helper ? helper->InitializeFromBitmap(&how, data.Get()) : E_FAIL;
    if (SUCCEEDED(taken)) {
        (void)bitmap.handle.release();
    }
    say(std::format("  helper {:x}, picture {:x}", static_cast<unsigned long>(found), static_cast<unsigned long>(taken)));
}

// The card on a thread of its own, as in the app. A click opens nothing here, but what it opens would be there
// after a while.
class CardThread {
public:
    // Whatever it is dropped on gets `dragged`.
    explicit CardThread(std::filesystem::path dragged) : dragged_(std::move(dragged)), thread_([this] { run(); }) { id_ = ready_.get_future().get(); }
    ~CardThread() {
        PostThreadMessageW(id_, WM_QUIT, 0, 0);
        thread_.join();
    }
    CardThread(const CardThread&) = delete;
    CardThread& operator=(const CardThread&) = delete;

    // Gives back where it is once it has come in.
    Rect show(Image snip) {
        const auto picture = std::make_shared<const Image>(std::move(snip));
        std::promise<Rect> place;
        tell([picture](PreviewWindow& card) {
            snip::Saving saving({L"C:\\Screenshots", L"Screenshots"});
            (void)saving.snipTaken(1);
            card.setAside(false);
            card.setSnipping(true);  // so that it comes up anew, above whatever is there by now
            card.setSnipping(false);
            card.show(saving.card().value(), picture, {100, 100, 464, 320});
        });
        sleepFor(600);
        tell([&](PreviewWindow& card) {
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
        (void)OleInitialize(nullptr);
        std::optional<PreviewWindow> card;
        UINT_PTR timer = 0;
        card.emplace(PreviewWindow::Events{.pressed = [](snip::Card::Button) { say("  a button"); },
                                           .clicked =
                                               [&] {
                                                   say("  clicked");
                                                   timer = SetTimer(nullptr, 0, 400, nullptr);
                                               },
                                           .draggedOut =
                                               [this] {
                                                   say("  dragged out");
                                                   sayWhetherItCanHang(dragged_);
                                                   snip::app::dragOut(dragged_, snip::ui::samplePage(96, 60));
                                               },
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
        OleUninitialize();
    }

    std::filesystem::path dragged_;
    std::promise<DWORD> ready_;
    DWORD id_ = 0;
    std::thread thread_;
};

// All windows at this place, from above
void sayWhatIsThere(Point at) {
    for (HWND each = GetTopWindow(nullptr); each; each = GetWindow(each, GW_HWNDNEXT)) {
        RECT there{};
        GetWindowRect(each, &there);
        const POINT place{at.x, at.y};
        if (IsWindowVisible(each) && PtInRect(&there, place)) {
            std::array<char, 100> name{};
            GetClassNameA(each, name.data(), static_cast<int>(name.size()));
            say(std::format("  there: {} {},{} {}x{}, style {:x}", name.data(), there.left, there.top, there.right - there.left, there.bottom - there.top,
                            static_cast<unsigned long>(GetWindowLongW(each, GWL_EXSTYLE))));
        }
    }
}

void filmCard(const std::filesystem::path& folder) {
    const Rect work = workArea();
    const Rect part{work.right - 460, work.bottom - 460, work.right, work.bottom};
    const PaperWindow paper(part);
    save(snip::ui::samplePage(960, 600), folder / "dragged.png");
    CardThread card(folder / "dragged.png");
    const Point away{work.left + 200, work.top + 200};
    struct Place {
        const char* name;
        double right;
        double down;
    };
    // Beside the buttons, which come with the pointer
    for (const Place& place : {Place{"upper left", 0.06, 0.08}, Place{"upper right", 0.85, 0.08}, Place{"lower left", 0.06, 0.7},
                               Place{"lower right", 0.94, 0.7}, Place{"middle", 0.5, 0.5}, Place{"left", 0.06, 0.5}}) {
        glideTo(away);
        const Rect seen = card.show(checkers(364, 220, 26));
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
    const auto showAt = [&](Image snip, double right, double down) {
        glideTo(away);
        const Rect seen = card.show(std::move(snip));
        const Rect picture = card.picture();
        sleepFor(300);
        return Point{seen.left + picture.left + static_cast<int>(picture.width() * right), seen.top + picture.top + static_cast<int>(picture.height() * down)};
    };
    const auto upperLeft = [&](Image snip) { return showAt(std::move(snip), 0.25, 0.25); };
    const Point tapped = upperLeft(checkers(364, 220, 26));
    film(folder, "card tap", part,
         {{"pointer comes", 500, [&] { moveTo(tapped); }}, {"down", 20, [] { sendMouse(MOUSEEVENTF_LEFTDOWN); }}, {"up", 1200, [] { sendMouse(MOUSEEVENTF_LEFTUP); }}});
    const Point pushed = upperLeft(checkers(364, 220, 26));
    film(folder, "card push", part,
         {{"pointer comes", 500, [&] { moveTo(pushed); }},
          {"down", 400, [] { sendMouse(MOUSEEVENTF_LEFTDOWN); }},
          {"to the right", 300, [&] { glideTo({pushed.x + 60, pushed.y}, 400); }},
          {"up", 700, [] { sendMouse(MOUSEEVENTF_LEFTUP); }}});
    // As it looks with a real snip on it, and on a desktop
    const PaperWindow desktop(part, RGB(0x0B, 0x4A, 0x8A));
    for (const Place& place : {Place{"page upper left", 0.2, 0.3}, Place{"page lower right", 0.85, 0.65}, Place{"page middle", 0.5, 0.5}}) {
        const Point at = showAt(snip::ui::samplePage(960, 600), place.right, place.down);
        say(std::format("{} at {},{}", place.name, at.x - part.left, at.y - part.top));
        film(folder, place.name, part,
             {{"pointer comes", 500, [&] { moveTo(at); }}, {"down", 300, [] { sendMouse(MOUSEEVENTF_LEFTDOWN); }}, {"up", 1200, [] { sendMouse(MOUSEEVENTF_LEFTUP); }}});
    }
    // What hangs on the pointer while it is dragged out. It is let go where nothing takes it.
    const Point dragged = upperLeft(snip::ui::samplePage(960, 600));
    std::filesystem::create_directories(folder / "dropped");
    ShellExecuteW(nullptr, L"open", (folder / "dropped").c_str(), nullptr, nullptr, SW_SHOWNOACTIVATE);
    HWND explorer = nullptr;
    for (int i = 0; i < 50 && !(explorer = FindWindowW(L"CabinetWClass", nullptr)); ++i) {
        sleepFor(200);
    }
    SetWindowPos(explorer, HWND_TOPMOST, work.left + 200, work.top + 60, 560, 420, SWP_NOACTIVATE);
    sleepFor(1500);
    film(folder, "drag", {work.left + 300, work.top + 100, work.left + 700, work.top + 400},
         {{"down", 300, [&] {
               moveTo(dragged);
               sendMouse(MOUSEEVENTF_LEFTDOWN);
           }},
          {"away", 700, [&] { glideTo({work.left + 500, work.top + 250}, 700); }},
          {"on", 500, [&] {
               glideTo({work.left + 540, work.top + 270}, 200);
               sayWhatIsThere({work.left + 520, work.top + 230});
           }},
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
        const snip::ComHere com;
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

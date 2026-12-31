// How Windows' own snipping bar and notification come and go, and ours beside them, picture by picture.
//
//   MotionFilm <folder> <SnippingInPictures.exe>

#include "Journey.h"

#include "core/Settings.h"
#include "settings/SettingsStore.h"
#include "win/Bitmap.h"
#include "graphics/Composition.h"
#include "ui/LeavingPins.h"
#include "ui/PictureWindow.h"
#include "win/ClickThrough.h"
#include "win/Handle.h"

#include <uxtheme.h>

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

// ---- What Windows says itself about how things fade

void saysItsOwn(const Journey&) {
    HTHEME const animations = OpenThemeData(nullptr, L"Animations");
    HTHEME const timing = OpenThemeData(nullptr, L"TimingFunction");
    say("        themes %s %s\n", animations ? "there" : "missing", timing ? "there" : "missing");
    for (int story = 1; story <= 50; ++story) {
        for (int target = 1; target <= 6; ++target) {
            DWORD count = 0;
            DWORD size = 0;
            if (FAILED(GetThemeAnimationProperty(animations, story, target, TAP_TRANSFORMCOUNT, &count, sizeof count, &size))) {
                continue;
            }
            for (DWORD i = 0; i < count; ++i) {
                std::vector<std::byte> room(256);
                auto* const transform = reinterpret_cast<TA_TRANSFORM*>(room.data());
                if (FAILED(GetThemeAnimationTransform(animations, story, target, i, transform, static_cast<DWORD>(room.size()), &size))) {
                    continue;
                }
                std::string values;
                if (transform->eTransformType == TATT_OPACITY) {
                    const auto& opacity = *reinterpret_cast<const TA_TRANSFORM_OPACITY*>(transform);
                    values = std::format("opacity {} to {}", opacity.rOpacity, opacity.rInitialOpacity);
                } else {
                    const auto& two = *reinterpret_cast<const TA_TRANSFORM_2D*>(transform);
                    values = std::format("{} {} {} from {} {}", transform->eTransformType == TATT_SCALE_2D ? "scale" : "move or clip", two.rX, two.rY, two.rInitialX, two.rInitialY);
                }
                std::vector<std::byte> curve(256);
                auto* const function = reinterpret_cast<TA_TIMINGFUNCTION*>(curve.data());
                std::string shape = "straight";
                if (SUCCEEDED(GetThemeTimingFunction(timing, static_cast<int>(transform->dwTimingFunctionId), function, static_cast<DWORD>(curve.size()), &size)) &&
                    function->eTimingFunctionType == TTFT_CUBIC_BEZIER) {
                    const auto& bezier = *reinterpret_cast<const TA_CUBIC_BEZIER*>(function);
                    shape = std::format("{} {} {} {}", bezier.rX0, bezier.rY0, bezier.rX1, bezier.rY1);
                }
                say("        story %d, target %d: from %lu ms for %lu ms, %s, curve %s\n", story, target, transform->dwStartTime, transform->dwDurationTime,
                    values.c_str(), shape.c_str());
            }
        }
    }
    CloseThemeData(animations);
    CloseThemeData(timing);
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
        glideTo({960 + 24, 25});
    }
    pump(300);
    film("the whole screen", Upper, {{"click", 900, [] { press(); letGo(); }}}, viewIn);
    pump(6500);
    tap(VK_ESCAPE);
    pump(1000);
}

// Where the notification begins, from the right edge of the screen
constexpr Rect Lower{1420, 640, 1920, 1040};

std::string cardIn(const Image& seen) {
    const int row = static_cast<int>(seen.height()) - 60;
    const int width = static_cast<int>(seen.width());
    int from = width;
    for (int x = width - 1; x >= 0; --x) {
        if (pixelOf(seen, x, row) != (colorAt(Lower.left + x, Lower.top + row) & 0xFFFFFF)) {
            from = x;
        }
    }
    int to = from;
    while (to < width && pixelOf(seen, to, row) != (colorAt(Lower.left + to, Lower.top + row) & 0xFFFFFF)) {
        ++to;
    }
    return from == width ? "nothing" : std::format("from {:3} to {:3}  {:06X}", width - from, width - to, pixelOf(seen, std::min(from + 20, width - 1), row));
}

void showsACard() {
    tapWith({VK_LWIN, VK_LSHIFT}, 'S');
    pump(1200);
    glideTo({Drawn.left, Drawn.top});
    sendMouse(MOUSEEVENTF_LEFTDOWN);
    glideTo({Drawn.right, Drawn.bottom}, 200);
    film("the notification", Lower, {{"button up", 14000, [] { sendMouse(MOUSEEVENTF_LEFTUP); }}}, cardIn);
    pump(1500);
}

// Only ours has these.
void showsAPin(const Journey& journey) {
    tapWith({VK_LWIN, VK_LSHIFT}, 'S');
    pump(1200);
    glideTo({Drawn.left, Drawn.top});
    sendMouse(MOUSEEVENTF_LEFTDOWN);
    glideTo({Drawn.right, Drawn.bottom}, 200);
    sendMouse(MOUSEEVENTF_LEFTUP);
    pump(1500);
    tapWith({VK_LWIN, VK_LSHIFT}, 'D');
    HWND const pin = journey.window(L"SnippingPin", "the pin doesn't come");
    drag(middleOf(Drawn), {middleOf(Drawn).x + 200, middleOf(Drawn).y - 60});
    pump(500);
    const Rect place = placeOf(pin);
    const Point middle = middleOf(place);
    glideTo({place.left + 30, place.top + 30});
    pump(300);
    int all = 0;
    const auto tell = [&](const Image& seen) {
        const auto away = [&](int x) { return std::abs(greenOf(pixelOf(seen, x, middle.y)) - greenOf(colorAt(x, middle.y))); };
        if (all == 0) {
            all = away(middle.x);
        }
        int left = place.left - 40;
        int right = place.right + 40;
        while (left < middle.x && away(left) < 12) {
            ++left;
        }
        while (right > middle.x && away(right) < 12) {
            --right;
        }
        return std::format("there {:3} %  from {} to {}  shadow {:06X}", away(middle.x) * 100 / std::max(all, 1), left, right,
                           pixelOf(seen, middle.x, place.bottom + 6));
    };
    const auto twice = [] {
        press();
        letGo();
        press();
        EnumWindows([](HWND window, LPARAM) -> BOOL {
            wchar_t name[64]{};
            GetClassNameW(window, name, 64);
            if (std::wstring_view(name) == L"SnippingPicture") {
                const Rect at = placeOf(window);
                DWORD cloak = 0;
                DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloak, sizeof cloak);
                say("    a picture window from %d, %d to %d, %d, %s, cloaked %lu, styles %llX\n", at.left, at.top, at.right, at.bottom,
                    IsWindowVisible(window) ? "shown" : "hidden", cloak, static_cast<unsigned long long>(GetWindowLongPtrW(window, GWL_EXSTYLE)));
            }
            return TRUE;
        }, 0);
        letGo();
    };
    say("    a pin at %d to %d\n", place.left, place.right);
    film("a pin, and a double click", Upper, {{"double click", 900, twice}}, tell);
}

void showsStrips(const Journey& journey) {
    glideTo({960, 420});
    tapWith({VK_LWIN, VK_LSHIFT}, 'S');
    pump(1200);
    glideTo({Drawn.left, Drawn.top});
    sendMouse(MOUSEEVENTF_LEFTDOWN);
    glideTo({Drawn.right, Drawn.bottom}, 200);
    sendMouse(MOUSEEVENTF_LEFTUP);
    pump(1500);
    const Rect card = placeOf(journey.window(L"SnippingPreview", "the card doesn't come"));
    const auto tell = [&](const Image& seen) {
        const int column = middleOf(card).x - Lower.left;
        const auto isPaper = [&](int y) { return pixelOf(seen, column, y) == (colorAt(Lower.left + column, Lower.top + y) & 0xFFFFFF); };
        int top = 0;
        while (top + 1 < static_cast<int>(seen.height()) && isPaper(top)) {
            ++top;
        }
        const int bottom = card.bottom - Lower.top;
        return std::format("{:3} high  {:06X} at the top, {:06X} in the middle, {:06X} at the bottom", bottom - top, pixelOf(seen, column, top + 6),
                           pixelOf(seen, column, bottom - card.height() / 2), pixelOf(seen, column - 100, bottom - 6));
    };
    film("the strips", Lower,
         {{"pointed at", 700, [&] { glideTo(middleOf(card)); }}, {"not any more", 700, [&] { glideTo({card.left - 200, card.top}); }}}, tell);
    pump(6500);
}

// In which order a window for pictures has to get its styles to be seen, and a pin that leaves without the app around it
void whatIsSeen(const Journey&) {
    const Rect place{300, 300, 700, 600};
    const Rect part{200, 200, 800, 700};
    Image red(400, 300);
    std::fill_n(reinterpret_cast<std::uint32_t*>(red.pixels().data()), 400U * 300U, 0xFFFF2010U);
    const auto tell = [&](const Image& seen) {
        const int y = middleOf(place).y - part.top;
        int wide = 0;
        for (int x = 0; x < part.width(); ++x) {
            wide += pixelOf(seen, x, y) != (colorAt(part.left + x, part.top + y) & 0xFFFFFF) ? 1 : 0;
        }
        return std::format("{:06X} in the middle, {} wide", pixelOf(seen, middleOf(place).x - part.left, y), wide);
    };
    constexpr LONG_PTR Both = WS_EX_TRANSPARENT | WS_EX_LAYERED;
    const auto styles = [](HWND window) { SetWindowLongPtrW(window, GWL_EXSTYLE, GetWindowLongPtrW(window, GWL_EXSTYLE) | Both); };
    const auto attributes = [](HWND window) { SetLayeredWindowAttributes(window, 0, 255, LWA_ALPHA); };
    struct Way {
        const char* name;
        bool early;
        bool earlyAttributes;
        bool late;
        bool lateAttributes;
    };
    for (const Way& way : {Way{"neither", false, false, false, false}, Way{"styles before", true, false, false, false}, Way{"both before", true, true, false, false},
                           Way{"styles before, attributes after", true, false, false, true}, Way{"styles after", false, false, true, false},
                           Way{"both after", false, false, true, true}}) {
        auto window = snip::ui::makePictureWindow(place, false);
        SetWindowDisplayAffinity(window.get(), WDA_NONE);
        way.early ? styles(window.get()) : void();
        way.earlyAttributes ? attributes(window.get()) : void();
        snip::graphics::Composition all(snip::graphics::createDevice(), window.get());
        snip::graphics::Composition::Group group;
        snip::graphics::Composition::Layer layer;
        all.add(group);
        all.add(layer, group);
        all.drawWhole(layer, red, false);
        all.put(layer, {0, 0});
        film(way.name, part, {{"shown", 200, [&] {
                                   all.show();
                                   SetWindowPos(window.get(), HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
                                   way.late ? styles(window.get()) : void();
                                   way.lateAttributes ? attributes(window.get()) : void();
                               }},
                              {"fades", 300, [&] {
                                   all.fade(group, {1, {snip::motion::Length(200), 0}});
                                   all.show();
                               }}}, tell);
    }
    // The same step by step as a pin that leaves
    const auto print = [&](const char* when, HWND window) {
        const HDC memory = CreateCompatibleDC(nullptr);
        const snip::Bitmap bitmap(400, 300);
        HGDIOBJ const before = SelectObject(memory, bitmap.handle.get());
        DwmFlush();
        DwmFlush();
        SetLastError(0);
        const BOOL worked = PrintWindow(window, memory, PW_RENDERFULLCONTENT);
        const DWORD error = GetLastError();
        GdiFlush();
        std::uint32_t pixel = 0;
        std::memcpy(&pixel, reinterpret_cast<const std::byte*>(bitmap.pixels) + (150 * 400 + 200) * 4, 4);
        say("      printed %s: %d, error %lu, %06X\n", when, worked, error, pixel & 0xFFFFFF);
        SelectObject(memory, before);
        DeleteDC(memory);
    };
    struct Turned {
        const char* name;
        bool layered;
        bool afterItself;
        bool hasTwo;
        bool turns;
    };
    for (const Turned& way : {Turned{"turned", false, false, false, true}, Turned{"turned, layered", true, false, false, true}, Turned{"after itself", true, true, false, false},
                              Turned{"after itself, turned", true, true, false, true}, Turned{"two layers", true, false, true, false},
                              Turned{"two layers, turned", true, false, true, true}}) {
        auto window = snip::ui::makePictureWindow(place, false);
        SetWindowDisplayAffinity(window.get(), WDA_NONE);
        snip::graphics::Composition all(snip::graphics::createDevice(), window.get());
        snip::graphics::Composition::Group group;
        snip::graphics::Composition::Layer under;
        snip::graphics::Composition::Layer layer;
        all.add(group);
        way.hasTwo ? all.add(under, group) : void();
        all.add(layer, group);
        if (way.hasTwo) {
            all.setSmooth(under, true);
            all.drawWhole(under, red, false);
        }
        all.drawWhole(layer, red, false);
        all.put(layer, {0, 0});
        if (way.layered) {
            snip::letMouseThrough(window.get(), true);
        }
        film(way.name, part, {{"shown", 200, [&] {
                                   all.show();
                                   SetWindowPos(window.get(), way.afterItself ? window.get() : HWND_TOPMOST, 0, 0, 0, 0,
                                                SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
                                   say("      the first above it: %p, itself %p, error %lu\n", static_cast<void*>(GetWindow(window.get(), GW_HWNDPREV)),
                                       static_cast<void*>(window.get()), GetLastError());
                               }},
                              {"goes", 300, [&] {
                                   try {
                                       if (way.hasTwo) {
                                           all.put(under, {0, 0});
                                       }
                                       all.setSmooth(layer, true);
                                       if (way.turns) {
                                           snip::CardMotion motion;
                                           motion.scale = snip::motion::pin::Shrinks;
                                           motion.opacity = snip::motion::pin::Fades;
                                           all.turn(group, motion, layer.place, 1000);
                                       } else {
                                           all.fade(group, snip::motion::pin::Fades);
                                       }
                                       all.show();
                                   } catch (const std::exception& error) {
                                       say("      it failed: %s\n", error.what());
                                   }
                               }}}, tell);
        all.fade(group, snip::motion::staysAt(1));
        all.show();
        print("as it is", window.get());
        SetWindowLongPtrW(window.get(), GWL_EXSTYLE, GetWindowLongPtrW(window.get(), GWL_EXSTYLE) & ~static_cast<LONG_PTR>(WS_EX_LAYERED));
        print("without the style", window.get());
    }
    snip::ui::PinPainter painter;
    snip::ui::LeavingPins leaving(painter, false);
    auto pin = std::make_unique<snip::ui::PinWindow>(painter, snip::ui::PinWindow::Events{}, std::make_shared<const Image>(red), place, snip::WindowsLook{},
                                                     snip::ui::PinWindow::Options{.name = L"A pin"});
    pump(300);
    HWND const old = pin->window();
    film("a pin leaves", part, {{"closed", 700, [&] {
                                     leaving.add(std::move(pin));
                                     SetWindowDisplayAffinity(leaving.window(0), WDA_NONE);
                                     say("      the picture is %p, and above the pin is %p\n", static_cast<void*>(leaving.window(0)),
                                         static_cast<void*>(GetWindow(old, GW_HWNDPREV)));
                                     while (IsWindow(old)) {
                                         pump(1);
                                     }
                                     say("      the pin has gone, and %zu pictures are there\n", leaving.count());
                                 }}}, tell);
}

void beside(const Journey& journey) {
    const snip::SettingsStore store(L"Software\\Snipping");
    const Settings before = store.load();
    Settings windows = before;
    windows.takeKeys.isOn = false;
    say("  ours\n");
    showsAView(journey, true);
    pump(6000);
    showsACard();
    showsAPin(journey);
    showsStrips(journey);
    say("  Windows' own\n");
    store.save(before, windows);
    pump(1000);
    showsAView(journey, false);
    showsACard();
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    return play(argc, argv, {{"What Windows says", saysItsOwn}, {"Animations on", letWindowsMove}, {"What is seen", whatIsSeen}, {"Ours and Windows' own", beside}}, 0);
}

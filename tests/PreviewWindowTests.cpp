// Uses the real preview, which never reaches the screen here. It is pressed by messages to its own
// window, never by real input.

#include "Check.h"
#include "OnWindows.h"
#include "Printed.h"
#include "Spoken.h"
#include "core/Saving.h"
#include "ui/PreviewWindow.h"
#include "win/OutOfPictures.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

using namespace snip;
using namespace snip::ui;
using namespace std::chrono_literals;

namespace {

const Rect Snipped{100, 100, 500, 400};

std::shared_ptr<const Image> picture() {
    Image image(400, 300);
    for (std::byte& value : image.pixels()) {
        value = std::byte{0xFF};
    }
    return std::make_shared<const Image>(std::move(image));
}

void handleMessages(std::chrono::milliseconds time) {
    const ULONGLONG end = GetTickCount64() + static_cast<ULONGLONG>(time.count());
    do {
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            DispatchMessageW(&message);
        }
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 5, QS_ALLINPUT);
    } while (GetTickCount64() < end);
}

struct Tested {
    explicit Tested(PreviewStay::Time stay = 60s) : window(events(), {.leastStay = stay, .unseen = true, .pointer = [this] { return PointerPlace{.at = {pointer.x, pointer.y}, .isLeftBehind = isLeftBehind}; }}) {
        setMoving(false);  // most of these look at where it ends up
    }

    void setMoving(bool isMoving) {
        WindowsLook look = readWindowsLook();
        look.animations = isMoving;
        window.setLook(look, false);
    }

    PreviewWindow::Events events() {
        return {.pressed = [this](Card::Button button) { heard.push_back(L"button " + std::to_wstring(static_cast<int>(button))); },
                .clicked = [this] { heard.emplace_back(L"click"); },
                .draggedOut = [this] { heard.emplace_back(L"drag"); },
                .menuWanted = [this](POINT) { heard.emplace_back(L"menu"); },
                .closed = [this] { heard.emplace_back(L"closed"); },
                .playWanted = [this] { heard.emplace_back(L"play"); }};
    }

    void send(UINT message, Point at) { SendMessageW(window.window(), message, 0, MAKELPARAM(at.x, at.y)); }
    void click(Point at) {
        send(WM_LBUTTONDOWN, at);
        send(WM_LBUTTONUP, at);
    }
    // The pointer comes onto the card, so that its buttons are there.
    void point() {
        RECT area{};
        GetClientRect(window.window(), &area);
        send(WM_MOUSEMOVE, {area.right / 2, area.bottom / 2});
    }
    void show(Card card, std::shared_ptr<const Image> shown, const Rect& snipped) {
        window.show(std::move(card), std::move(shown), snipped);
        point();
    }
    // Until something of it is to be seen, which nobody could press before
    void arrive() {
        CHECK(test::waitFor(
            [&] {
                BYTE alpha = 0;
                return GetLayeredWindowAttributes(window.window(), nullptr, &alpha, nullptr) && alpha == 255;
            },
            test::handleMessages));
    }
    static Point middle(const Rect& rect) { return {(rect.left + rect.right) / 2, (rect.top + rect.bottom) / 2}; }

    // On the desktop, where the card is now.
    [[nodiscard]] Point onDesktop(Point at) const {
        RECT place{};
        GetWindowRect(window.window(), &place);
        return {at.x + place.left, at.y + place.top};
    }
    void clickOnDesktop(Point at) {
        for (const UINT message : {WM_LBUTTONDOWN, WM_LBUTTONUP}) {
            const Point corner = onDesktop({0, 0});  // it may grow with the first
            send(message, {at.x - corner.x, at.y - corner.y});
        }
    }

    std::vector<std::wstring> heard;
    Point pointer{-10000, -10000};  // far away
    bool isLeftBehind = false;      // by a finger or a pen
    PreviewWindow window;
};

Card seriesCard() {
    Saving saving({L"C:\\Screenshots", L"Screenshots"});
    saving.choose(Folder{L"D:\\Client work", L"Client work"});
    (void)saving.snipTaken(1);
    saving.saved(1);
    return saving.card().value();
}

std::wstring buttonName(Card::Button button) {
    return L"button " + std::to_wstring(static_cast<int>(button));
}

void isNoOrdinaryWindow() {
    Tested tested;
    HWND window = tested.window.window();
    CHECK(!IsWindowVisible(window));
    const HWND before = GetForegroundWindow();
    tested.window.show(seriesCard(), picture(), Snipped);
    handleMessages(50ms);
    CHECK(IsWindowVisible(window) && tested.window.isVisible());
    CHECK(GetForegroundWindow() == before);  // nobody loses the keyboard
    CHECK(SendMessageW(window, WM_MOUSEACTIVATE, 0, 0) == MA_NOACTIVATE);
    CHECK(isOutOfPictures(window));
    const LONG_PTR style = GetWindowLongPtrW(window, GWL_EXSTYLE);
    CHECK((style & WS_EX_TOOLWINDOW) != 0 && (style & WS_EX_TOPMOST) != 0 && (style & WS_EX_APPWINDOW) == 0);

    RECT place{};
    GetWindowRect(window, &place);
    MONITORINFO about{};
    about.cbSize = sizeof about;
    GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY), &about);
    CHECK(place.right < about.rcWork.right && place.bottom < about.rcWork.bottom && place.left > about.rcWork.right / 2);
    CHECK(place.right - place.left == tested.window.layout().size.width);
}

void hearsEachButtonOnce() {
    Tested tested;
    tested.show(seriesCard(), picture(), Snipped);
    const auto buttons = tested.window.layout().buttons;
    CHECK(buttons.size() == 5);
    for (const auto& button : buttons) {
        tested.click(Tested::middle(button.place));
    }
    CHECK((tested.heard == std::vector{buttonName(Card::Button::StopSaving), buttonName(Card::Button::Move),
                                       buttonName(Card::Button::Pin), buttonName(Card::Button::Draw), buttonName(Card::Button::More)}));
    tested.heard.clear();
    tested.send(WM_LBUTTONDOWN, Tested::middle(buttons[0].place));
    tested.send(WM_LBUTTONUP, Tested::middle(buttons[1].place));  // slid off, so it doesn't count
    CHECK(tested.heard.empty());

    // The same buttons again, as during a series, can be pressed right away.
    tested.show(seriesCard(), picture(), Snipped);
    tested.click(Tested::middle(buttons[2].place));
    CHECK((tested.heard == std::vector{buttonName(Card::Button::Pin)}));
}

// Somebody who is quick, or knows already where Edit will be.
void hearsAQuickClick() {
    Tested tested;
    tested.show(seriesCard(), picture(), Snipped);
    handleMessages(100ms);
    tested.point();
    const auto buttons = tested.window.layout().buttons;
    tested.click(Tested::middle(buttons[3].place));
    CHECK((tested.heard == std::vector{buttonName(Card::Button::Draw)}));

    // From another button, too.
    tested.pointer = tested.onDesktop(Tested::middle(buttons[1].place));
    tested.window.hide();
    tested.heard.clear();
    tested.show(seriesCard(), picture(), Snipped);
    tested.click(Tested::middle(buttons[3].place));
    CHECK((tested.heard == std::vector{buttonName(Card::Button::Draw)}));
}

// The first of two clicks was for something else, such as a window that lay there. Then the card comes up
// under the pointer, and the second click isn't for any of its buttons.
void doesntHearTheSecondOfTwoClicks() {
    Tested tested;
    tested.show(seriesCard(), picture(), Snipped);
    const auto buttons = tested.window.layout().buttons;
    const Rect draw = buttons[3].place;
    const Point corner = tested.onDesktop({0, 0});  // it always comes up there
    const auto comesUpUnder = [&](Point at) {
        tested.window.hide();
        handleMessages(300ms);  // until it has slid away
        tested.heard.clear();
        tested.pointer = {at.x + corner.x, at.y + corner.y};
        tested.show(seriesCard(), picture(), Snipped);
    };
    const Point middle = Tested::middle(draw);
    struct Clicks {
        Point first;
        Point second;
    };
    // A hand moves a little between them, on the button or onto it.
    for (const auto& [first, second] : {Clicks{middle, middle}, Clicks{middle, {middle.x + 3, middle.y - 2}}, Clicks{middle, {draw.right - 2, middle.y}},
                                        Clicks{{draw.left - 2, middle.y}, {draw.left + 1, middle.y + 1}}, Clicks{{middle.x, draw.bottom + 1}, {middle.x, draw.bottom - 2}}}) {
        comesUpUnder(first);
        tested.click(second);
        CHECK(tested.heard.empty());
        tested.click(Tested::middle(buttons[2].place));  // this one is meant
        CHECK((tested.heard == std::vector{buttonName(Card::Button::Pin)}));
    }
    // After the time that Windows gives two clicks it is one of its own.
    comesUpUnder(middle);
    Sleep(GetDoubleClickTime() + 30);
    tested.click(middle);
    CHECK((tested.heard == std::vector{buttonName(Card::Button::Draw)}));

    // Under the pointer lies the cross that closes it.
    const Point close = Tested::middle(tested.window.layout().close);
    comesUpUnder(close);
    tested.click(close);
    CHECK(tested.heard.empty() && tested.window.isVisible());
}

// It had only stepped aside, for the editor or while a snip was chosen. Who has closed that with the keyboard
// has the pointer still on the button.
void hearsAClickAsItComesBack() {
    Tested tested;
    tested.show(seriesCard(), picture(), Snipped);
    const Point draw = Tested::middle(tested.window.layout().buttons[3].place);
    const Point onScreen = tested.pointer = tested.onDesktop(draw);
    Sleep(GetDoubleClickTime() + 30);
    for (const auto stepAside : {&PreviewWindow::setAside, &PreviewWindow::setSnipping}) {
        tested.heard.clear();
        (tested.window.*stepAside)(true);
        handleMessages(100ms);
        CHECK(!tested.window.isVisible());
        (tested.window.*stepAside)(false);
        CHECK(tested.window.isVisible());
        tested.clickOnDesktop(onScreen);
        CHECK((tested.heard == std::vector{buttonName(Card::Button::Draw)}));
    }
}

// The first of two clicks was on "Stop saving", and the second one hits what is there now: Undo, or the card itself.
void doesntHitWhatTookThePlace() {
    Saving saving({L"C:\\Screenshots", L"Screenshots"});
    saving.choose(Folder{L"D:\\Client work", L"Client work"});
    (void)saving.snipTaken(1);
    saving.saved(1);
    const Card series = saving.card().value();
    saving.choose(std::nullopt);
    const Card stopped = saving.card().value();
    CHECK(stopped.offers.size() == 2 && stopped.offers[0].button == Card::Button::Undo);
    Card two = series;
    two.offers.resize(2);  // so that the buttons of both cards lie in the same places
    for (const Card& before : {series, two}) {
        Tested tested;
        tested.show(before, picture(), Snipped);
        const Point stop = tested.pointer = tested.onDesktop(Tested::middle(tested.window.layout().buttons[0].place));
        Sleep(GetDoubleClickTime() + 30);
        tested.clickOnDesktop(stop);
        CHECK((tested.heard == std::vector{buttonName(Card::Button::StopSaving)}));
        tested.show(stopped, nullptr, Snipped);
        tested.clickOnDesktop(stop);
        CHECK(tested.heard.size() == 1);
        const auto buttons = tested.window.layout().buttons;
        tested.click(Tested::middle(buttons[1].place));  // a quick "Open folder" is meant
        CHECK(tested.heard.size() == 2 && tested.heard.back() == buttonName(Card::Button::OpenFolder));
    }
}

// The card changes between down and up.
void keepsAPressThatIsUnderWay() {
    Tested tested;
    const Card card = seriesCard();
    tested.show(card, picture(), Snipped);
    const Point draw = Tested::middle(tested.window.layout().buttons[3].place);
    const auto pressWhile = [&](const Card& next, std::shared_ptr<const Image> shown) {
        tested.show(card, picture(), Snipped);
        tested.heard.clear();
        tested.send(WM_LBUTTONDOWN, draw);
        tested.show(next, std::move(shown), Snipped);
        tested.send(WM_LBUTTONUP, draw);
        return !tested.heard.empty();
    };
    Card other = card;
    other.lines = {L"2 saved to Client work"};
    CHECK(pressWhile(other, nullptr));  // only the words are new
    CHECK(!pressWhile(other, picture()));  // it is about another snip now
    other.offers.erase(other.offers.begin());
    CHECK(!pressWhile(other, nullptr));
}

void tellsClicksSwipesAndDrags() {
    Tested tested;
    tested.show(seriesCard(), picture(), Snipped);
    const Point on = Tested::middle(tested.window.layout().picture);
    tested.click(on);
    tested.send(WM_RBUTTONUP, on);
    CHECK((tested.heard == std::vector<std::wstring>{L"click", L"menu"}));
    tested.heard.clear();

    tested.send(WM_LBUTTONDOWN, on);
    tested.send(WM_MOUSEMOVE, {on.x + 40, on.y});
    tested.send(WM_LBUTTONUP, {on.x + 40, on.y});
    CHECK(tested.heard.empty() && tested.window.isVisible());  // not far enough, so it goes back
    RECT place{};
    GetWindowRect(tested.window.window(), &place);
    const LONG home = place.left;

    tested.send(WM_LBUTTONDOWN, on);
    tested.send(WM_MOUSEMOVE, {on.x, on.y - 60});
    CHECK((tested.heard == std::vector<std::wstring>{L"drag"}));
    tested.send(WM_LBUTTONUP, {on.x, on.y - 60});
    CHECK(tested.heard.size() == 1);  // no click after it
    tested.heard.clear();

    tested.send(WM_LBUTTONDOWN, on);
    tested.send(WM_MOUSEMOVE, {on.x + 150, on.y});
    GetWindowRect(tested.window.window(), &place);
    CHECK(place.left == home + 150);  // it follows the pointer
    // The mouse says where it is on the card, which has moved along.
    tested.send(WM_MOUSEMOVE, on);
    GetWindowRect(tested.window.window(), &place);
    CHECK(place.left == home + 150);
    tested.send(WM_LBUTTONUP, on);
    CHECK((tested.heard == std::vector<std::wstring>{L"closed"}) && !tested.window.isVisible());

    tested.heard.clear();
    tested.show(seriesCard(), picture(), Snipped);
    GetWindowRect(tested.window.window(), &place);
    CHECK(place.left == home);
    tested.click(Tested::middle(tested.window.layout().close));
    CHECK((tested.heard == std::vector<std::wstring>{L"closed"}) && !tested.window.isVisible());
}

// Pushed to the right, it stays under the pointer, which a real one then says again from where the card is by now.
void followsAndSpringsBack() {
    Tested tested;
    PreviewWindow& window = tested.window;
    window.show(seriesCard(), picture(), Snipped);
    const auto left = [&] { return tested.onDesktop({0, 0}).x; };
    const LONG home = left();
    tested.arrive();
    tested.setMoving(true);
    const Point on = Tested::middle(window.layout().picture);
    tested.send(WM_LBUTTONDOWN, on);
    tested.send(WM_MOUSEMOVE, {on.x + 80, on.y});
    CHECK(left() == home + 80);
    tested.send(WM_MOUSEMOVE, on);  // the pointer hasn't moved, only the card
    CHECK(left() == home + 80);
    tested.send(WM_LBUTTONUP, on);
    CHECK(tested.heard.empty() && left() > home);
    CHECK(test::waitFor([&] { return left() == home; }, test::handleMessages));
    handleMessages(100ms);
    CHECK(left() == home && window.isVisible());

    // Caught on its way back, it stays there until it is let go.
    tested.send(WM_LBUTTONDOWN, on);
    tested.send(WM_MOUSEMOVE, {on.x + 80, on.y});
    tested.send(WM_LBUTTONUP, on);
    tested.send(WM_LBUTTONDOWN, on);
    const LONG caught = left();
    handleMessages(100ms);
    CHECK(caught > home && left() == caught);
    tested.send(WM_LBUTTONUP, on);
    CHECK((tested.heard == std::vector<std::wstring>{L"click"}));
    CHECK(test::waitFor([&] { return left() == home; }, test::handleMessages));

    // Nothing moves where nothing is to.
    tested.setMoving(false);
    tested.send(WM_LBUTTONDOWN, on);
    tested.send(WM_MOUSEMOVE, {on.x + 80, on.y});
    tested.send(WM_LBUTTONUP, on);
    CHECK(left() == home);
}

void goesWhenItsTimeIsUp() {
    ULONG seconds = 0;
    SystemParametersInfoW(SPI_GETMESSAGEDURATION, 0, &seconds, 0);
    Tested tested(100ms);
    Card failure = seriesCard();
    failure.staysOpen = true;
    tested.window.show(failure, picture(), Snipped);
    handleMessages(300ms);
    CHECK(tested.window.isVisible() && tested.heard.empty());
    tested.window.setSnipping(true);
    CHECK(!IsWindowVisible(tested.window.window()));
    tested.window.setSnipping(false);
    CHECK(IsWindowVisible(tested.window.window()));
    if (seconds > 10) {
        std::puts("Windows' notifications stay for long here, so the end of its time was not waited for");
        return;
    }
    const ULONGLONG start = GetTickCount64();  // before, because a busy PC may take a while for it
    tested.window.show(seriesCard(), nullptr, {});  // only the words change
    CHECK(!tested.window.layout().picture.empty());
    while (tested.heard.empty() && GetTickCount64() - start < 12000) {
        tested.window.setPicture(picture());  // a GIF that plays is no reason to stay longer
        handleMessages(20ms);
    }
    CHECK((tested.heard == std::vector<std::wstring>{L"closed"}) && !tested.window.isVisible());
    CHECK(GetTickCount64() - start >= seconds * 1000ull);  // at least as long as Windows' own
}

// After a press Windows can say that the pointer has gone while it rests on the card, and then it says nothing more.
void staysOpenWhileThePointerRestsOnIt() {
    Tested tested(100ms);
    PreviewWindow& window = tested.window;
    window.show(seriesCard(), picture(), Snipped);
    tested.point();
    const Point middle = Tested::middle(window.layout().buttons[2].place);
    tested.pointer = tested.onDesktop(middle);
    tested.click(middle);
    CHECK((tested.heard == std::vector{buttonName(Card::Button::Pin)}));
    SendMessageW(window.window(), WM_MOUSELEAVE, 0, 0);
    handleMessages(300ms);
    CHECK(window.layout().buttons.size() == 5);

    // It really goes, and nobody but the card itself can find out. Its time runs from then on.
    tested.pointer = {-10000, -10000};
    CHECK(test::waitFor([&] { return window.layout().buttons.empty(); }, test::handleMessages, 5000));
    ULONG seconds = 0;
    SystemParametersInfoW(SPI_GETMESSAGEDURATION, 0, &seconds, 0);
    if (seconds <= 10) {
        tested.heard.clear();
        CHECK(test::waitFor([&] { return !tested.heard.empty(); }, test::handleMessages) && (tested.heard == std::vector<std::wstring>{L"closed"}));
    }

    // It is taken away with the pointer on it, and nothing is left over from that when it is back.
    window.show(seriesCard(), picture(), Snipped);
    tested.point();
    tested.pointer = tested.onDesktop(middle);
    SendMessageW(window.window(), WM_MOUSELEAVE, 0, 0);
    window.setSnipping(true);
    handleMessages(300ms);
    window.setSnipping(false);
    CHECK(window.layout().buttons.empty());
}

// Windows doesn't say when a finger or a pen goes, and leaves the pointer where they were.
void goesAfterATap() {
    Tested tested(100ms);
    PreviewWindow& window = tested.window;
    window.show(seriesCard(), picture(), Snipped);
    tested.point();
    const Rect button = window.layout().buttons[2].place;
    const Point pin = Tested::middle(button);
    const auto face = [&] {
        UpdateWindow(window.window());
        return test::pixelOf(test::drawnIn(window.window()), button.left + 4, pin.y);
    };
    const auto atRest = face();
    const auto isAtRest = [&] { return face() == atRest; };
    // Somewhere another window moves all the time, and with each step Windows says that the pointer is here.
    const auto comesTo = [&](auto what) {
        return test::waitFor(
            [&] {
                tested.send(WM_MOUSEMOVE, pin);
                return what();
            },
            test::handleMessages);
    };

    // As Windows does it: the tap comes once the finger has gone.
    tested.pointer = tested.onDesktop(pin);
    tested.isLeftBehind = true;
    SetMessageExtraInfo(0xFF515780);
    tested.send(WM_MOUSEMOVE, pin);
    tested.click(pin);
    SetMessageExtraInfo(0);
    CHECK((tested.heard == std::vector{buttonName(Card::Button::Pin)}) && !isAtRest());
    CHECK(comesTo(isAtRest));  // nothing points at the button any more
    CHECK(window.layout().buttons.size() == 5);  // but they stay for the next tap
    ULONG seconds = 0;
    SystemParametersInfoW(SPI_GETMESSAGEDURATION, 0, &seconds, 0);
    if (seconds <= 10) {
        tested.heard.clear();
        CHECK(comesTo([&] { return !tested.heard.empty(); }) && (tested.heard == std::vector<std::wstring>{L"closed"}));
    }
    window.hide();

    // The next one comes up where the finger was.
    window.show(seriesCard(), picture(), Snipped);
    tested.point();
    CHECK(window.layout().buttons.empty());

    // Or under a pen that is near. That one is there, also if it doesn't move.
    tested.isLeftBehind = false;
    tested.point();
    tested.send(WM_MOUSEMOVE, pin);
    handleMessages(300ms);
    CHECK(!isAtRest());
    tested.isLeftBehind = true;
    CHECK(comesTo(isAtRest));
    // Something else is tapped, and that Windows does say.
    tested.pointer = {-10000, -10000};
    SendMessageW(window.window(), WM_MOUSELEAVE, 0, 0);
    CHECK(window.layout().buttons.empty());
}

void tellsNarratorWhatThereIs() {
    Tested tested;
    tested.show(seriesCard(), std::make_shared<const Image>(300, 200), Snipped);
    std::vector<std::wstring> names;
    std::vector<std::wstring> expected;
    for (const auto& line : tested.window.layout().lines) {
        expected.push_back(line.words);
    }
    for (const auto& button : tested.window.layout().buttons) {
        expected.push_back(button.words);
    }
    expected.emplace_back(L"Close");
    // It is asked from another thread, and this one has to answer.
    const auto ask = [&](auto act) {
        auto asking = std::async(std::launch::async, act);
        while (asking.wait_for(1ms) != std::future_status::ready) {
            handleMessages(1ms);
        }
        return asking.get();
    };
    names = ask([&] { return test::namesIn(tested.window.window()); });
    tested.window.setGif(L"GIF, 3 seconds", true);
    auto withGif = expected;
    const auto afterLines = withGif.begin() + static_cast<std::ptrdiff_t>(tested.window.layout().lines.size());
    withGif.insert(afterLines, {L"GIF, 3 seconds", L"Play"});
    CHECK(ask([&] { return test::namesIn(tested.window.window()); }) == withGif);
    CHECK(ask([&] { return test::pressIn(tested.window.window(), L"Play"); }));
    handleMessages(20ms);
    CHECK(tested.heard == std::vector<std::wstring>{L"play"});
    tested.heard.clear();
    tested.window.setGif(L"GIF, 3 seconds", false);
    CHECK(names == expected && names.size() >= 4);
    CHECK(ask([&] { return test::pressIn(tested.window.window(), expected[1]); }));
    handleMessages(20ms);
    CHECK(tested.heard.size() == 1 && tested.heard[0] != L"closed");
    CHECK(ask([&] { return test::pressIn(tested.window.window(), L"Close"); }));
    handleMessages(20ms);
    CHECK(tested.heard.back() == L"closed" && !tested.window.isVisible());
}

std::shared_ptr<const Image> plain(std::uint32_t color, std::uint32_t width, std::uint32_t height) {
    Image image(width, height);
    std::fill_n(reinterpret_cast<std::uint32_t*>(image.pixels().data()), std::size_t{width} * height, color);
    return std::make_shared<const Image>(std::move(image));
}

// What is really there, on every kind of machine.
void isDrawnAtOnce() {
    Tested tested;
    for (const auto& snip : {plain(0xFF3060A0, 300, 200), plain(0xFF803020, 1920, 1080)}) {
        tested.window.show(seriesCard(), snip, Snipped);
        const Image card = test::drawnIn(tested.window.window());
        const Point middle = Tested::middle(tested.window.layout().picture);
        const std::uint32_t inPicture = test::pixelOf(card, middle.x, middle.y) & 0xFFFFFF;
        const std::uint32_t beside = test::pixelOf(card, 1, static_cast<int>(card.height()) - 2) & 0xFFFFFF;
        std::printf("the card shows %06X in its picture and %06X beside it\n", inPicture, beside);
        CHECK(inPicture == (test::pixelOf(*snip, 0, 0) & 0xFFFFFF) && beside != 0);
    }
}

// A freeform snip has nothing around its line. There the card shows, and no black.
void showsTheCardAroundAFreeformSnip() {
    Tested tested;
    const auto shaped = [](std::uint32_t color) {
        Image image = *plain(color, 364, 200);
        for (std::uint32_t y = 0; y < image.height(); ++y) {
            std::ranges::fill(image.row(y).subspan(std::size_t{182} * Image::BytesPerPixel), std::byte{0});
        }
        return std::make_shared<const Image>(std::move(image));
    };
    for (const bool likeWindows : {false, true}) {
        WindowsLook look;
        look.animations = false;
        look.windows.surface = look::rgb(0xF2F2F2);
        tested.window.setLook(look, likeWindows);
        const auto isRight = [&](std::uint32_t color) {
            const Rect place = tested.window.layout().picture;
            const Image card = test::drawnIn(tested.window.window());
            const int y = (place.top + place.bottom) / 2;
            return (test::pixelOf(card, place.left + place.width() / 4, y) & 0xFFFFFF) == color &&
                   (test::pixelOf(card, place.right - place.width() / 4, y) & 0xFFFFFF) == 0xF2F2F2;
        };
        tested.window.show(seriesCard(), shaped(0xFF3060A0), Snipped);
        CHECK(isRight(0x3060A0));
        tested.window.setPicture(shaped(0xFF20A040));  // the next one of the same size
        UpdateWindow(tested.window.window());
        CHECK(isRight(0x20A040));
        tested.point();
        CHECK(isRight(0x20A040));
    }
}

// On a black desktop nobody could see otherwise where the card ends, or what its buttons are.
void hasAnEdge() {
    Tested tested;
    WindowsLook contrast;
    contrast.animations = false;
    contrast.highContrast = true;
    contrast.windows.surface = contrast.windows.button = look::rgb(0x000000);
    contrast.windows.edge = look::rgb(0xFFFF00);
    tested.window.setLook(contrast, true);
    tested.window.show(seriesCard(), plain(0xFF3060A0, 300, 200), Snipped);
    const Image card = test::drawnIn(tested.window.window());
    const auto at = [&](int x, int y) { return test::pixelOf(card, x, y) & 0xFFFFFF; };
    const int right = static_cast<int>(card.width()) - 1;
    const int bottom = static_cast<int>(card.height()) - 1;
    CHECK(at(0, 0) == 0xFFFF00 && at(right, bottom) == 0xFFFF00 && at(right / 2, 0) == 0xFFFF00 && at(0, bottom / 2) == 0xFFFF00);
    const Rect button = tested.window.layout().buttons.front().place;
    CHECK(at(button.left, button.top) == 0xFFFF00 && at(button.left - 3, button.top) == 0);
    // Otherwise it is as quiet as the panel's, and the buttons have none.
    tested.window.setLook({.animations = false}, true);
    const Image usual = test::drawnIn(tested.window.window());
    const auto usualAt = [&](int x, int y) { return test::pixelOf(usual, x, y) & 0xFFFFFF; };
    CHECK(usualAt(0, 0) == 0x484848 && usualAt(right, bottom) == 0x484848 && usualAt(1, 1) == 0x1F1F1F && usualAt(right - 1, bottom - 1) == 0x1F1F1F);
    CHECK(usualAt(button.left, button.top) == usualAt(button.left + 2, button.top + 2));
}

void slidesInAndOut() {
    Tested tested;
    PreviewWindow& window = tested.window;
    tested.setMoving(true);
    const auto left = [&] { return tested.onDesktop({0, 0}).x; };
    const auto alpha = [&] {
        BYTE value = 0;
        GetLayeredWindowAttributes(window.window(), nullptr, &value, nullptr);
        return value;
    };
    // How much of it shows, from its left
    const auto shown = [&] {
        RECT box{};
        const int kind = GetWindowRgnBox(window.window(), &box);
        return kind == ERROR ? window.layout().size.width : kind == NULLREGION ? 0 : static_cast<int>(box.right);
    };
    const auto colorNow = [&] {
        UpdateWindow(window.window());  // if the last step showed more of it, that may still have to be drawn
        const Image seen = test::drawnIn(window.window());
        const Point at = Tested::middle(window.layout().picture);
        return test::pixelOf(seen, at.x, at.y) & 0xFFFFFF;
    };
    MONITORINFO about{};
    about.cbSize = sizeof about;
    GetMonitorInfoW(MonitorFromWindow(window.window(), MONITOR_DEFAULTTOPRIMARY), &about);
    const int edge = about.rcWork.right;

    // From the edge of the screen to its place, and it is solid all the way. Nothing of it shows before Windows has
    // its picture for certain, or that could still be the one from before.
    window.show(seriesCard(), plain(0xFF3060A0, 300, 200), Snipped);
    const int width = window.layout().size.width;
    CHECK(IsWindowVisible(window.window()) && left() == edge && alpha() == 0);
    int before = left();
    int steps = 0;
    const auto isThere = [&] {
        const int now = left();
        if (now > before || shown() != std::clamp(edge - now, 0, width)) {
            std::printf("it is at %d after %d, and %d of %d show up to %d\n", now, before, shown(), width, edge);
        }
        CHECK(now <= before && shown() == std::clamp(edge - now, 0, width) && alpha() == (now < edge || steps > 0 ? 255 : alpha()));
        steps += now < before ? 1 : 0;
        before = now;
        return now == edge - width - look::scaled(look::preview::FromScreenEdge, GetDpiForWindow(window.window()));
    };
    CHECK(test::waitFor(isThere, test::handleMessages) && colorNow() == 0x3060A0);
    std::printf("it came in %d steps\n", steps);
    const int usual = left();

    // Something new on it, and nothing moves.
    window.show(seriesCard(), plain(0xFF20A040, 300, 200), Snipped);
    CHECK(left() == usual && colorNow() == 0x20A040);

    // Out again, to where nothing of it shows. Clicks go through it at once.
    tested.point();
    tested.click(Tested::middle(window.layout().close));
    CHECK(tested.heard == std::vector<std::wstring>{L"closed"} && !window.isVisible());
    window.hide();  // as the app says too, once it has heard of it
    CHECK((GetWindowLongPtrW(window.window(), GWL_EXSTYLE) & WS_EX_TRANSPARENT) != 0);
    before = left();
    CHECK(test::waitFor(
        [&] {
            CHECK(!IsWindowVisible(window.window()) || (left() >= before && alpha() == 255));
            before = left();
            return !IsWindowVisible(window.window());
        },
        test::handleMessages));

    // The next one comes in like the first, also in the middle of that, and what was cut off is drawn.
    for (int i = 0; i < 2; ++i) {
        window.show(seriesCard(), plain(0xFF802060, 300, 200), Snipped);
        CHECK(IsWindowVisible(window.window()) && left() == edge && alpha() == 0);
        CHECK((GetWindowLongPtrW(window.window(), GWL_EXSTYLE) & WS_EX_TRANSPARENT) == 0);
        CHECK(test::waitFor([&] { return left() == usual; }, test::handleMessages) && colorNow() == 0x802060);
        window.hide();
        handleMessages(50ms);
    }
    // What changes on its way in shows too, also before any of it is to be seen.
    for (const auto after : {0ms, 30ms}) {
        window.show(seriesCard(), plain(0xFF3060A0, 300, 200), Snipped);
        if (after > 0ms) {
            handleMessages(after);
        }
        window.setPicture(plain(0xFF20A040, 300, 200));
        CHECK(test::waitFor([&] { return left() == usual; }, test::handleMessages) && colorNow() == 0x20A040);
        window.hide();
        window.setSnipping(true);  // so that it goes at once
        window.setSnipping(false);
    }
    // And it can turn back.
    window.show(seriesCard(), plain(0xFF20A040, 300, 200), Snipped);
    window.setSnipping(true);
    window.setSnipping(false);
    handleMessages(60ms);
    const int there = left();
    window.hide();
    handleMessages(60ms);
    CHECK(there == usual || !IsWindowVisible(window.window()) || left() >= there);

    // Gone at once when the next snip is chosen, and where nothing is to move.
    window.show(seriesCard(), plain(0xFF20A040, 300, 200), Snipped);
    window.setSnipping(true);
    CHECK(!IsWindowVisible(window.window()));
    window.setSnipping(false);
    CHECK(IsWindowVisible(window.window()));
    window.hide();
    window.setSnipping(true);
    CHECK(!IsWindowVisible(window.window()));
    window.setSnipping(false);
    tested.setMoving(false);
    window.show(seriesCard(), plain(0xFF20A040, 300, 200), Snipped);
    CHECK(left() == usual && shown() == width && alpha() == 0);  // it only waits until its picture is there
    CHECK(test::waitFor([&] { return alpha() == 255; }, test::handleMessages) && left() == usual && shown() == width);
    window.hide();
    CHECK(!IsWindowVisible(window.window()));
}

// Pressed, it turns there, and meanwhile the card itself is out of sight. A click still counts like any other.
void swaysWhenPressed() {
    Tested tested;
    PreviewWindow& window = tested.window;
    const auto alpha = [&] {
        BYTE value = 0;
        GetLayeredWindowAttributes(window.window(), nullptr, &value, nullptr);
        return value;
    };
    WindowsLook look = readWindowsLook();
    look.animations = false;
    window.setLook(look, false);
    window.show(seriesCard(), plain(0xFF3060A0, 300, 200), Snipped);
    const Rect picture = window.layout().picture;
    const Point corner{picture.left + 5, picture.top + 5};
    tested.send(WM_LBUTTONDOWN, corner);
    CHECK(!window.sway().isShown());  // where nothing is to move
    tested.send(WM_LBUTTONUP, corner);

    look.animations = true;
    window.setLook(look, false);
    tested.heard.clear();
    tested.send(WM_MOUSEMOVE, corner);
    handleMessages(300ms);  // until the graphics chip is ready for it
    tested.send(WM_LBUTTONDOWN, corner);
    handleMessages(300ms);
    CHECK(window.sway().isShown() && alpha() == 1 && IsWindowVisible(window.window()));
    // It shows what the card does.
    const Image turned = test::printed(window.sway().window());
    CHECK((test::pixelOf(turned, static_cast<int>(turned.width()) / 2, picture.top + picture.height() / 2) & 0xFFFFFF) == 0x3060A0);
    tested.send(WM_LBUTTONUP, corner);
    CHECK((tested.heard == std::vector<std::wstring>{L"click"}));
    CHECK(test::waitFor([&] { return !window.sway().isShown(); }, test::handleMessages) && alpha() == 255);

    // A button answers by itself.
    tested.point();
    tested.send(WM_LBUTTONDOWN, Tested::middle(window.layout().buttons[0].place));
    CHECK(!window.sway().isShown());
    tested.send(WM_LBUTTONUP, corner);

    // What it was clicked for is there, so it goes, and comes back as it was.
    tested.click(corner);
    window.setAside(true);
    CHECK(!window.isVisible() && window.sway().isLeaving());
    CHECK(test::waitFor([&] { return !window.sway().isShown(); }, test::handleMessages) && !IsWindowVisible(window.window()));
    window.setAside(false);
    CHECK(IsWindowVisible(window.window()) && test::waitFor([&] { return alpha() == 255; }, test::handleMessages));

    // Nothing of it is left over when a snip begins or another one comes.
    window.setAside(true);
    window.setSnipping(true);
    CHECK(!window.sway().isShown() && !IsWindowVisible(window.window()));
    window.setSnipping(false);
    window.setAside(false);
    tested.send(WM_LBUTTONDOWN, corner);
    CHECK(window.sway().isShown());
    window.show(seriesCard(), plain(0xFF20A040, 300, 200), Snipped);
    CHECK(!window.sway().isShown() && alpha() == 255);
    tested.send(WM_LBUTTONUP, corner);
}

// The card and its picture that sways, with what comes in between
void leavesNothingBehind() {
    Tested tested;
    PreviewWindow& window = tested.window;
    tested.setMoving(true);
    const Card card = seriesCard();
    const auto isGone = [&] { return !window.sway().isShown() && !IsWindowVisible(window.window()); };

    // It comes up and has to step aside in the same moment, since its snip is open for drawing. Nobody sees it.
    window.show(card, picture(), Snipped);
    window.setAside(true);
    CHECK(isGone());
    window.setAside(false);
    handleMessages(600ms);

    // It leaves, and is told once more what is on it, before its picture lies over it for certain.
    window.setAside(true);
    CHECK(window.sway().isLeaving());
    window.show(card, nullptr, {});
    window.setAside(true);
    CHECK(window.sway().isLeaving());
    CHECK(test::waitFor(isGone, test::handleMessages));
    window.setAside(false);
    handleMessages(600ms);

    // Or it says something else by then, which nobody is to see either.
    window.setAside(true);
    Card other = card;
    other.lines.emplace_back(L"Something new");
    window.show(other, nullptr, {});
    CHECK(isGone());
    window.setAside(false);
    handleMessages(600ms);

    // The next one has no picture, and comes while this one is still on its way out.
    window.hide();
    CHECK(IsWindowVisible(window.window()) && window.picture());
    window.show(noticeCard(Text::CouldNotCopySnip, std::nullopt), nullptr, {});
    CHECK(!window.picture() && window.layout().picture.empty());
}

bool isAbove(HWND upper, HWND lower) {
    HWND below = upper;
    while (below && below != lower) {
        below = GetWindow(below, GW_HWNDNEXT);
    }
    return below != nullptr;
}

// A menu can reach over the card, its own one always does.
void staysBelowWhatOpensOverIt() {
    Tested tested;
    PreviewWindow& window = tested.window;
    Tested other;  // stands for the menu, which is above everything too
    const auto isCovered = [&] { return isAbove(other.window.window(), window.window()); };
    window.show(seriesCard(), plain(0xFF3060A0, 300, 200), Snipped);
    other.window.show(seriesCard(), plain(0xFF20A040, 300, 200), Snipped);
    CHECK(isCovered());
    // Windows says so as soon as the menu has the pointer.
    SendMessageW(window.window(), WM_MOUSELEAVE, 0, 0);
    CHECK(isCovered());
    window.show(seriesCard(), plain(0xFF803020, 300, 100), Snipped);
    window.setPicture(plain(0xFF803020, 100, 100));
    CHECK(isCovered());
    // Nor does its picture come up over that while it is pressed.
    tested.arrive();
    tested.setMoving(true);
    tested.point();
    tested.send(WM_LBUTTONDOWN, Tested::middle(window.layout().picture));
    CHECK(window.sway().isShown() && isAbove(other.window.window(), window.sway().window()) && isAbove(window.sway().window(), window.window()));
    // Pushed to the right it ends where its screen does.
    const HMONITOR screen = MonitorFromWindow(window.window(), MONITOR_DEFAULTTONEAREST);
    MONITORINFO about{};
    about.cbSize = sizeof about;
    GetMonitorInfoW(screen, &about);
    const Point start = Tested::middle(window.layout().picture);
    tested.send(WM_MOUSEMOVE, {start.x + 60, start.y});
    RECT swaying{};
    GetWindowRect(window.sway().window(), &swaying);
    CHECK(swaying.right == about.rcWork.right && swaying.left < swaying.right);
    tested.send(WM_LBUTTONUP, start);
    handleMessages(600ms);
    tested.setMoving(false);
    CHECK(isCovered());
    // With the next snip it comes up anew.
    window.setSnipping(true);
    window.setSnipping(false);
    CHECK(IsWindowVisible(window.window()) && !isCovered());
}

void keepsClearOfTheRecordingBar() {
    Tested tested;
    tested.window.show(seriesCard(), plain(0xFF3060A0, 300, 200), Snipped);
    const auto place = [&] {
        RECT now{};
        GetWindowRect(tested.window.window(), &now);
        return Rect{now.left, now.top, now.right, now.bottom};
    };
    const Rect usual = place();
    const Rect bar{usual.left - 100, usual.bottom - 40, usual.right, usual.bottom};
    tested.window.keepClearOf(bar);
    CHECK(place().bottom < bar.top && place().height() == usual.height());
    tested.window.show(seriesCard(), plain(0xFF20A040, 300, 200), Snipped);
    CHECK(place().bottom < bar.top);
    tested.window.keepClearOf({});
    CHECK(place() == usual);

    // The bar is dragged somewhere else while the card comes up, which doesn't hold it back.
    tested.window.setSnipping(true);
    tested.window.setSnipping(false);
    BYTE alpha = 0;
    for (int i = 0; i < 100 && alpha != 255; ++i) {
        tested.window.keepClearOf({10 + i, 10, 200 + i, 50});
        handleMessages(10ms);
        GetLayeredWindowAttributes(tested.window.window(), nullptr, &alpha, nullptr);
    }
    CHECK(alpha == 255 && place() == usual);
}

void showsAGif() {
    Tested tested;
    PreviewWindow& window = tested.window;
    window.show(seriesCard(), plain(0xFF202020, 300, 200), Snipped);
    const auto colorAt = [&](Point at) {
        handleMessages(1ms);
        SendMessageW(window.window(), WM_MOUSELEAVE, 0, 0);  // or its strips would lie there
        return test::pixelOf(test::drawnIn(window.window()), at.x, at.y) & 0xFFFFFF;
    };
    const Rect picture = window.layout().picture;
    const Point corner{picture.left + 2, picture.top + 2};
    window.setGif(L"GIF, 3 seconds", true);
    const Rect play = placeOfPlay(picture, GetDpiForWindow(window.window()));
    CHECK(!play.empty() && colorAt(corner) == 0x202020 && colorAt({play.left + 1, play.top + 1}) == 0x0D0D0D);
    tested.click(Tested::middle(play));
    CHECK(tested.heard == std::vector<std::wstring>{L"play"});
    window.setGif(L"GIF, 3 seconds", false);
    window.setPicture(plain(0xFF3060A0, 300, 200));
    CHECK(colorAt(corner) == 0x3060A0 && colorAt({play.left + 1, play.top + 1}) == 0x3060A0);
    tested.click(Tested::middle(play));  // the card itself again
    CHECK(tested.heard.back() == L"click");
    // Windows changes the screens, and says so to each window.
    SendMessageW(window.window(), WM_DISPLAYCHANGE, 32, MAKELPARAM(1920, 1080));
    CHECK(colorAt(corner) == 0x3060A0);
    // Another size, as after cropping
    window.setPicture(plain(0xFF20A040, 100, 100));
    CHECK(window.layout().picture.width() == 100 && colorAt(Tested::middle(window.layout().picture)) == 0x20A040);
    window.hide();
    window.setPicture(plain(0xFF20A040, 100, 100));  // one that was still on its way
    CHECK(!window.isVisible());
    // The next card is about a snip.
    window.show(seriesCard(), plain(0xFF202020, 300, 200), Snipped);
    const Point middle = Tested::middle(window.layout().picture);
    CHECK(colorAt(middle) == 0x202020);
}

// Close and play show it too when they are pointed at and held down, not only the buttons with an icon.
void whateverCanBePressedShowsIt() {
    Tested tested;
    PreviewWindow& window = tested.window;
    WindowsLook look = readWindowsLook();
    look.animations = false;
    look.highContrast = false;
    look.windows = look::Dark;
    window.setLook(look, false);
    window.show(seriesCard(), plain(0xFF202020, 364, 200), Snipped);
    window.setGif(L"GIF, 3 seconds", true);
    tested.point();
    const auto blueAt = [&](Point at) {
        UpdateWindow(window.window());
        return test::pixelOf(test::drawnIn(window.window()), at.x, at.y) & 0xFF;
    };
    const auto answers = [&](const Rect& place) {
        const Point corner{place.left + 4, place.top + 4};
        const Point middle = Tested::middle(place);
        tested.point();
        tested.send(WM_MOUSEMOVE, {2, window.layout().above.bottom + 2});
        const auto usual = blueAt(corner);
        tested.send(WM_MOUSEMOVE, middle);
        const auto pointed = blueAt(corner);
        tested.send(WM_LBUTTONDOWN, middle);
        const auto held = blueAt(corner);
        tested.send(WM_MOUSEMOVE, {2, window.layout().above.bottom + 2});  // off it, so nothing comes of it
        const bool isUsual = blueAt(corner) == usual;
        tested.send(WM_LBUTTONUP, {2, window.layout().above.bottom + 2});
        return usual < pointed && pointed < held && isUsual;
    };
    CHECK(answers(window.layout().close) && answers(window.layout().play) && answers(window.layout().buttons[0].place));
    CHECK(tested.heard.empty() && window.isVisible());
    tested.click(Tested::middle(window.layout().play));
    tested.click(Tested::middle(window.layout().close));
    CHECK((tested.heard == std::vector<std::wstring>{L"play", L"closed"}));
}

// Only the picture and its label, until something points at it.
void opensUnderThePointer() {
    Tested tested;
    PreviewWindow& window = tested.window;
    const auto place = [&] {
        RECT now{};
        GetWindowRect(window.window(), &now);
        return Rect{now.left, now.top, now.right, now.bottom};
    };
    window.show(seriesCard(), plain(0xFF3060A0, 364, 100), Snipped);
    const Rect rest = place();
    CHECK(window.layout().buttons.empty() && window.placeOf(Card::Button::Pin).width() > 0);
    tested.point();
    const Rect open = place();
    CHECK(window.layout().buttons.size() == 5 && open.bottom == rest.bottom && open.top < rest.top && open.left == rest.left && open.right == rest.right);
    const Rect pin = window.layout().buttons[2].place;
    CHECK(window.placeOf(Card::Button::Pin) == pin.moved(open.left, open.top));
    CHECK((test::pixelOf(test::drawnIn(window.window()), 5, 5) & 0xFFFFFF) != 0x3060A0);
    SendMessageW(window.window(), WM_MOUSELEAVE, 0, 0);
    CHECK(place() == rest && window.layout().buttons.empty());
    // A press where a button comes up is for that button.
    tested.clickOnDesktop({pin.left + open.left + 5, pin.top + open.top + 5});
    CHECK((tested.heard == std::vector{buttonName(Card::Button::Pin)}));
    // Windows sometimes says in the middle of a press that the pointer has gone, and the press counts all the same.
    tested.heard.clear();
    tested.send(WM_LBUTTONDOWN, Tested::middle(pin));
    SendMessageW(window.window(), WM_MOUSELEAVE, 0, 0);
    CHECK(place() == open);
    tested.send(WM_LBUTTONUP, Tested::middle(pin));
    CHECK((tested.heard == std::vector{buttonName(Card::Button::Pin)}));
    // It stays open for its menu, although the pointer is somewhere else.
    window.hold(true);
    SendMessageW(window.window(), WM_MOUSELEAVE, 0, 0);
    CHECK(place() == open);
    window.hold(false);
    CHECK(place() == rest);

    // What it is there for has to be in sight, and so has everything if nothing can point.
    Card undo = seriesCard();
    undo.offers = {{.button = Card::Button::Undo, .words = L"Undo", .aboutSaving = true}};
    window.show(undo, plain(0xFF3060A0, 364, 100), Snipped);
    CHECK(window.layout().buttons.size() == 1);
    Card byTouch = seriesCard();
    byTouch.showsButtons = true;
    window.show(byTouch, plain(0xFF3060A0, 364, 100), Snipped);
    CHECK(window.layout().buttons.size() == 5);
    window.show(seriesCard(), plain(0xFF3060A0, 364, 100), Snipped);
    CHECK(window.layout().buttons.empty());

    // In high contrast nothing shows through the strips.
    WindowsLook contrast;
    contrast.animations = false;
    contrast.highContrast = true;
    contrast.windows.surface = look::rgb(0x000000);
    contrast.windows.text = contrast.windows.panelEdge = look::rgb(0xFFFFFF);
    contrast.windows.edge = look::rgb(0xFFFF00);
    window.setLook(contrast, false);
    tested.point();
    CHECK((test::pixelOf(test::drawnIn(window.window()), 200, 60) & 0xFFFFFF) == 0x3060A0);
    CHECK((test::pixelOf(test::drawnIn(window.window()), 8, 34) & 0xFFFFFF) == 0x000000);
}

// They come and go gently, and still everything on them can be pressed from the first moment.
void fadesItsStrips() {
    Tested tested;
    PreviewWindow& window = tested.window;
    window.show(seriesCard(), plain(0xFFC0C0C0, 364, 220), Snipped);
    tested.arrive();
    tested.setMoving(true);
    const int middle = window.layout().size.width / 2;
    const auto light = [&] { return static_cast<int>(test::pixelOf(test::drawnIn(window.window()), middle, 2) & 0xFF); };
    constexpr int Rest = 0xC0;
    constexpr int Open = 0xC0 * 34 / 100;
    // Every light on the way there, which never goes back. On a busy PC most of it can be over between two looks.
    const auto watch = [&](int to) {
        std::vector<int> seen{light()};
        Time looked = now();
        Time longest{};
        const bool isThere = test::waitFor(
            [&] {
                longest = std::max(longest, now() - std::exchange(looked, now()));
                if (const int now = light(); now != seen.back()) {
                    CHECK((now < seen.back()) == (to < seen.front()));
                    seen.push_back(now);
                }
                return std::abs(seen.back() - to) <= 1;
            },
            test::handleMessages);
        std::printf("the strips take %zu steps from %d to %d\n", seen.size() - 1, seen.front(), seen.back());
        CHECK(isThere && (seen.size() > 2 || longest > 50ms));
    };
    CHECK(light() == Rest);
    tested.point();
    CHECK(window.layout().buttons.size() == 5 && light() > (Rest + Open) / 2);
    tested.click(Tested::middle(window.layout().buttons[2].place));
    CHECK((tested.heard == std::vector{buttonName(Card::Button::Pin)}));
    watch(Open);
    SendMessageW(window.window(), WM_MOUSELEAVE, 0, 0);
    CHECK(light() < (Rest + Open) / 2);
    watch(Rest);
    CHECK(test::waitFor([&] { return window.layout().buttons.empty(); }, test::handleMessages) && light() == Rest);

    // It comes back before they are gone, and they go on from there.
    tested.point();
    watch(Open);
    SendMessageW(window.window(), WM_MOUSELEAVE, 0, 0);
    CHECK(test::waitFor([&] { return light() > Open + 20; }, test::handleMessages));
    const int before = light();
    tested.point();
    const int turned = light();
    CHECK(turned < before + 40 && !window.layout().buttons.empty());  // on a busy PC it went on a little until then
    test::handleMessages();
    CHECK(light() <= turned);
    handleMessages(400ms);
    CHECK(std::abs(light() - Open) <= 1);

    // A low one grows as they come.
    window.show(seriesCard(), plain(0xFFC0C0C0, 364, 100), Snipped);
    SendMessageW(window.window(), WM_MOUSELEAVE, 0, 0);
    handleMessages(400ms);
    const auto height = [&] {
        RECT box{};
        return GetWindowRgnBox(window.window(), &box) == ERROR ? window.layout().size.height : static_cast<int>(box.bottom - box.top);
    };
    const int low = height();
    tested.point();
    CHECK(window.layout().size.height > low && height() < (low + window.layout().size.height) / 2);
    int least = height();
    CHECK(test::waitFor(
        [&] {
            CHECK(height() >= least);
            least = height();
            return least == window.layout().size.height;
        },
        test::handleMessages));
    SendMessageW(window.window(), WM_MOUSELEAVE, 0, 0);
    CHECK(test::waitFor([&] { return window.layout().size.height == low && height() == low; }, test::handleMessages));

    // Closed while they fade, it goes as it looks.
    tested.point();
    window.hide();
    CHECK(test::waitFor([&] { return !IsWindowVisible(window.window()); }, test::handleMessages));
    window.show(seriesCard(), plain(0xFFC0C0C0, 364, 220), Snipped);
    CHECK(window.layout().buttons.empty() && light() == Rest);
}

// The first one in a process, while Windows still loads what it draws with.
void saysHowQuickTheFirstIs() {
    Tested tested;
    const auto start = std::chrono::steady_clock::now();
    tested.window.show(seriesCard(), std::make_shared<const Image>(1920, 1080), Snipped);
    std::printf("the first one takes %.1f ms\n",
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
}

void saysHowQuickItIs() {
    Tested tested;
    const auto screen = plain(0xFF404040, 1920, 1080);
    std::vector<double> times;
    for (int i = 0; i < 20; ++i) {
        const auto start = std::chrono::steady_clock::now();
        tested.window.show(seriesCard(), i % 2 == 0 ? screen : picture(), Snipped);
        times.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
    }
    std::ranges::sort(times);
    std::printf("showing it takes %.1f ms, slowest of 20: %.1f ms\n", times[10], times.back());
}

}  // namespace

int main() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    saysHowQuickTheFirstIs();
    tellsNarratorWhatThereIs();
    isDrawnAtOnce();
    showsTheCardAroundAFreeformSnip();
    hasAnEdge();
    opensUnderThePointer();
    fadesItsStrips();
    slidesInAndOut();
    swaysWhenPressed();
    leavesNothingBehind();
    staysBelowWhatOpensOverIt();
    keepsClearOfTheRecordingBar();
    showsAGif();
    whateverCanBePressedShowsIt();
    isNoOrdinaryWindow();
    hearsEachButtonOnce();
    hearsAQuickClick();
    doesntHearTheSecondOfTwoClicks();
    hearsAClickAsItComesBack();
    doesntHitWhatTookThePlace();
    keepsAPressThatIsUnderWay();
    tellsClicksSwipesAndDrags();
    followsAndSpringsBack();
    goesWhenItsTimeIsUp();
    staysOpenWhileThePointerRestsOnIt();
    goesAfterATap();
    saysHowQuickItIs();
    return test::checkResult();
}

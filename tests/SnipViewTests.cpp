// The whole view with its thread and windows, on two screens that don't exist. Nothing reaches the
// real screen, and the mouse and the keys are messages to it alone.

#include "Check.h"
#include "OnWindows.h"
#include "Printed.h"
#include "Spoken.h"
#include "capture/Screen.h"
#include "view/SnipView.h"

#include <dwmapi.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

using namespace snip;
using namespace snip::view;
using test::pixelOf;
using Kind = KeyAction::Kind;
using Purpose = SnipView::Purpose;
using Do = SnipScene::Wish::Do;

namespace {

constexpr Rect Left{6000, 100, 7920, 1180};
constexpr Rect Right{7920, 100, 9200, 900};  // smaller, so there is a place that neither shows

// Each pixel says where it is, so that every shift would show.
std::uint32_t colorAt(int x, int y) {
    return 0xFF000000u | static_cast<std::uint32_t>(x & 0xFFF) << 12 | static_cast<std::uint32_t>(y & 0xFFF);
}

// Most of these look at what is there in the end, and not at how it comes.
WindowsLook lookThat(bool isMoving) {
    WindowsLook look;
    look.animations = isMoving;
    return look;
}

struct Tested {
    explicit Tested(const graphics::Device& chip, Settings settings = {}, bool isMoving = false) : device(chip) {
        view.emplace([this] { return std::vector<Sight>{sight(0, Left, 96), sight(1, Right, 144)}; },
                     SnipView::Doors{.ready = [this](bool is) { note([&] { isReady = is; }); },
                                     .open =
                                         [this](bool is) {
                                             note([&] {
                                                 isOpen = is;
                                                 closes += is ? 0 : 1;
                                                 openedAt = std::chrono::steady_clock::now();
                                             });
                                         },
                                     .hears = [this](bool is) { note([&] { isHearing = is; }); },
                                     .taken =
                                         [this](SnipView::Snip snip) {
                                             note([&] {
                                                 taken.push_back(std::move(snip));
                                                 wasOpenThen = isOpen;
                                                 takenAt = std::chrono::steady_clock::now();
                                             });
                                         },
                                     .recordingComes = [this] { note([&] { wasOpenBefore = isOpen; }); },
                                     .record = [this](const Rect& area) { note([&] { recorded.push_back(area); }); },
                                     .wished = [this](const SnipScene::Wish& wish) { note([&] { wishes.push_back(wish); }); },
                                     .ask =
                                         [this](const SnipScene::Wish& wish, HWND) {
                                             note([&] { wishes.push_back(wish); });
                                             if (inMenu) {
                                                 inMenu();
                                             }
                                         },
                                     .movePointer = [this](Point to) { note([&] { moved.push_back(to); }); },
                                     .tipSeen = [this](bool wasLong) { note([&] { tipsSeen.push_back(wasLong); }); },
                                     .drawPointer =
                                         [](Image& picture, const capture::Pointer& pointer) {
                                             constexpr std::uint32_t Green = 0xFF00FF00;
                                             const Rect whole{0, 0, static_cast<int>(picture.width()), static_cast<int>(picture.height())};
                                             if (whole.contains(pointer.corner)) {
                                                 std::memcpy(picture.row(static_cast<std::uint32_t>(pointer.corner.y)).data() +
                                                                 static_cast<std::size_t>(pointer.corner.x) * 4,
                                                             &Green, sizeof Green);
                                             }
                                         }},
                     SnipView::Known{.settings = settings, .folder = {}, .look = lookThat(isMoving)}, true);
    }

    // What Windows would bring from that screen.
    void show(std::size_t screen) {
        const Rect area = screen == 0 ? Left : Right;
        Image image(static_cast<std::uint32_t>(area.width()), static_cast<std::uint32_t>(area.height()));
        auto* pixels = reinterpret_cast<std::uint32_t*>(image.pixels().data());
        for (int y = 0; y < area.height(); ++y) {
            for (int x = 0; x < area.width(); ++x) {
                *pixels++ = colorAt(area.left + x, area.top + y);
            }
        }
        auto picture = std::make_shared<capture::ScreenPicture>();
        picture->texture = graphics::makeTexture(device, image.width(), image.height(), false);
        picture->screen = area;
        if (drawnAt && area.contains(*drawnAt)) {
            // As on a screen without a pointer of its own
            const std::uint32_t red = 0xFFFF0000;
            std::memcpy(image.row(static_cast<std::uint32_t>(drawnAt->y - area.top)).data() + static_cast<std::size_t>(drawnAt->x - area.left) * 4, &red, sizeof red);
            picture->hasPointer = true;
        }
        device.context->UpdateSubresource(picture->texture.Get(), 0, nullptr, image.pixels().data(), static_cast<UINT>(image.stride()), 0);
        const std::scoped_lock lock(mutex);
        if (followers[screen]) {
            followers[screen]->take({.picture = std::move(picture), .pictureChanged = true, .changed = {}, .pointer = pointers[screen]});
        }
    }
    void showBoth() {
        show(0);
        show(1);
    }

    void key(Kind kind, int folder = 0) {
        bool isDone = false;
        view->hear({.kind = kind, .folder = folder}, [&] { note([&] { isDone = true; }); });
        CHECK(until([&] { return isDone; }));
    }
    void mouse(UINT message, Point at) const {
        const Rect& first = Left;  // while the button is held, all of it goes to the first window
        SendMessageW(view->windows().front(), message, 0, MAKELPARAM(at.x - first.left, at.y - first.top));
    }
    void drag(Point from, Point to) const {
        mouse(WM_MOUSEMOVE, from);
        mouse(WM_LBUTTONDOWN, from);
        mouse(WM_MOUSEMOVE, {(from.x + to.x) / 2, (from.y + to.y) / 2});
        mouse(WM_MOUSEMOVE, to);
        mouse(WM_LBUTTONUP, to);
    }
    template <typename Holds>
    bool until(Holds holds, DWORD longestMs = test::Patience) {
        return test::waitFor(
            [&] {
                const std::scoped_lock lock(mutex_);
                return holds();
            },
            test::sleepBriefly, longestMs);
    }
    template <typename What>
    void note(What what) {
        const std::scoped_lock lock(mutex_);
        what();
    }
    [[nodiscard]] int following() {
        const std::scoped_lock lock(mutex);
        return static_cast<int>(std::ranges::count_if(followers, [](const auto* each) { return each != nullptr; }));
    }
    // Processor time of its thread so far, in milliseconds. Unlike a clock this says the same on a busy PC.
    [[nodiscard]] double workOfView() const {
        const Handle thread(OpenThread(THREAD_QUERY_INFORMATION, FALSE, GetWindowThreadProcessId(view->windows().front(), nullptr)));
        FILETIME times[4]{};
        GetThreadTimes(thread.get(), &times[0], &times[1], &times[2], &times[3]);
        const auto of = [](const FILETIME& time) { return (std::uint64_t{time.dwHighDateTime} << 32 | time.dwLowDateTime) / 1e4; };
        return of(times[2]) + of(times[3]);
    }
    [[nodiscard]] Image print(std::size_t screen) const { return test::printed(view->windows()[screen]); }

    graphics::Device device;
    std::mutex mutex;  // for the followers
    capture::Follower* followers[2]{};
    capture::Pointer pointers[2];
    std::optional<Point> drawnAt;  // Windows has drawn the pointer into the picture there
    bool isLocked = false;         // so it can't be read without it any more
    bool isReady = false;
    bool isOpen = false;
    int closes = 0;
    bool isHearing = false;
    std::vector<SnipView::Snip> taken;
    std::chrono::steady_clock::time_point takenAt;
    std::chrono::steady_clock::time_point openedAt;
    std::vector<Rect> recorded;
    bool wasOpenBefore = false;  // when it was told that a recording comes
    bool wasOpenThen = false;    // when the last snip came
    std::vector<SnipScene::Wish> wishes;
    std::vector<Point> moved;
    std::vector<bool> tipsSeen;  // the hint about folders came and went, and how long it was there
    std::function<void()> inMenu;
    std::optional<SnipView> view;

private:
    [[nodiscard]] Sight sight(std::size_t number, const Rect& area, unsigned dpi) {
        return {.area = area, .dpi = dpi, .device = device, .follow = [this, number](capture::Follower& follower) -> std::shared_ptr<void> {
                    const std::scoped_lock lock(mutex);
                    followers[number] = &follower;
                    return {&follower, [this, number](void*) {
                                const std::scoped_lock leaving(mutex);
                                followers[number] = nullptr;
                            }};
                },
                .readApart = [this, area](const Rect& place) {
                    CHECK(place == area);
                    if (isLocked) {
                        throw std::runtime_error("the PC is locked");
                    }
                    Image image(static_cast<std::uint32_t>(area.width()), static_cast<std::uint32_t>(area.height()));
                    auto* pixels = reinterpret_cast<std::uint32_t*>(image.pixels().data());
                    for (int y = 0; y < area.height(); ++y) {
                        for (int x = 0; x < area.width(); ++x) {
                            *pixels++ = colorAt(area.left + x, area.top + y);
                        }
                    }
                    return image;
                }};
    }
    std::mutex mutex_;  // for what was heard
};

bool isCutFrom(const SnipView::Snip& snip) {
    if (static_cast<int>(snip.picture->width()) != snip.where.width() || static_cast<int>(snip.picture->height()) != snip.where.height()) {
        return false;
    }
    for (int y = 0; y < snip.where.height(); ++y) {
        for (int x = 0; x < snip.where.width(); ++x) {
            const Point at{snip.where.left + x, snip.where.top + y};
            const bool isSeen = Left.contains(at) || Right.contains(at);
            if (pixelOf(*snip.picture, x, y) != (isSeen ? colorAt(at.x, at.y) : 0xFF000000u)) {
                return false;
            }
        }
    }
    return true;
}

void takesWhatIsDragged(const graphics::Device& device) {
    Tested tested(device);
    CHECK(tested.isReady && !tested.isOpen && tested.following() == 0);
    tested.key(Kind::Prepare);
    CHECK(tested.following() == 2);
    tested.showBoth();
    tested.key(Kind::Snip);
    CHECK(tested.isOpen && tested.isHearing);
    CHECK(tested.until([&] { return tested.following() == 0; }));  // each has its picture
    tested.drag({6100, 200}, {6400, 350});
    CHECK(tested.until([&] { return tested.taken.size() == 1 && !tested.isOpen; }) && !tested.isHearing);
    CHECK(tested.wasOpenThen);  // the snip goes first, or the card with the last one would be back for a moment
    CHECK((tested.taken[0].where == Rect{6100, 200, 6400, 350}) && isCutFrom(tested.taken[0]));

    // The keys are still held, so the next one is prepared already.
    CHECK(tested.following() == 2);
    tested.showBoth();
    tested.key(Kind::Snip);
    tested.drag({7800, 150}, {8100, 1000});  // over both screens and a place that no screen shows
    CHECK(tested.until([&] { return tested.taken.size() == 2; }) && isCutFrom(tested.taken[1]));
    tested.key(Kind::Release);
    CHECK(tested.following() == 0);
    tested.mouse(WM_MOUSEMOVE, {6200, 300});  // it means nothing any more
    tested.mouse(WM_LBUTTONUP, {6200, 300});
    CHECK(tested.taken.size() == 2);
}

void takesTheSameAreaAgain(const graphics::Device& device) {
    Tested tested(device);
    tested.key(Kind::Snip);
    tested.key(Kind::Again);
    CHECK(tested.isOpen);  // nothing was taken yet
    tested.showBoth();
    tested.drag({6100, 200}, {6400, 350});
    CHECK(tested.until([&] { return tested.taken.size() == 1; }));
    tested.key(Kind::Snip);
    tested.showBoth();
    tested.key(Kind::Again);
    CHECK(tested.until([&] { return tested.taken.size() == 2 && !tested.isOpen; }) && tested.wasOpenThen);
    CHECK((tested.taken[1].where == Rect{6100, 200, 6400, 350}) && isCutFrom(tested.taken[1]));
}

void takesThePointerIfAsked(const graphics::Device& device) {
    capture::PointerShape dot;
    dot.width = dot.height = 1;
    const capture::Pointer pointer{.shape = std::make_shared<const capture::PointerShape>(dot), .corner = {200, 100}, .visible = true};
    const Point at{Left.left + 200, Left.top + 100};
    for (const bool isWanted : {false, true}) {
        Settings settings;
        settings.pointerInSnips = isWanted;
        Tested tested(device, settings);
        tested.pointers[0] = pointer;
        tested.key(Kind::Prepare);
        tested.showBoth();
        tested.key(Kind::Snip);
        CHECK(tested.until([&] { return tested.following() == 0; }));
        // Whoever chooses sees it too.
        const auto isGreen = [&] { return (pixelOf(tested.print(0), 200, 100) & 0xFF00) > 0x50 && (pixelOf(tested.print(0), 200, 100) & 0xFF00FF) == 0; };
        CHECK(!isWanted || test::waitFor(isGreen, test::sleepBriefly));
        tested.drag({Left.left + 150, Left.top + 50}, {Left.left + 300, Left.top + 150});
        CHECK(tested.until([&] { return tested.taken.size() == 1; }));
        CHECK((pixelOf(*tested.taken[0].picture, 50, 50) == 0xFF00FF00) == isWanted && isCutFrom(tested.taken[0]) != isWanted);
        // A snip beside it, and over both screens
        tested.key(Kind::Snip);
        tested.showBoth();
        tested.drag({Left.left + 201, Left.top + 50}, {Left.left + 300, Left.top + 150});
        CHECK(tested.until([&] { return tested.taken.size() == 2; }) && isCutFrom(tested.taken[1]));

        // C reads the color under the pointer, and not that of the pointer.
        tested.key(Kind::Snip);
        tested.showBoth();
        tested.mouse(WM_MOUSEMOVE, at);
        CHECK(test::waitFor(
            [&] {
                tested.key(Kind::Color);
                return !tested.isOpen;
            },
            test::sleepBriefly));
        CHECK(tested.wishes.back().number == static_cast<int>(colorAt(at.x, at.y) & 0xFFFFFF));
    }

    // Without the keys held before, the picture comes after our own window. The pointer of that moment
    // is ours, and not what the person had.
    Settings settings;
    settings.pointerInSnips = true;
    Tested late(device, settings);
    late.pointers[0] = pointer;
    late.key(Kind::Snip);
    late.showBoth();
    late.drag({Left.left + 150, Left.top + 50}, {Left.left + 300, Left.top + 150});
    CHECK(late.until([&] { return late.taken.size() == 1; }) && isCutFrom(late.taken[0]));
}

// Windows has drawn the pointer into the picture. It is in the snip only if it is wanted, and then once.
void leavesOutAPointerThatIsDrawn(const graphics::Device& device) {
    capture::PointerShape dot;
    dot.width = dot.height = 1;
    const Point at{Left.left + 200, Left.top + 100};
    for (const bool isWanted : {false, true}) {
        Settings settings;
        settings.pointerInSnips = isWanted;
        Tested tested(device, settings);
        tested.pointers[0] = {.shape = std::make_shared<const capture::PointerShape>(dot), .corner = {200, 100}, .visible = true};
        tested.drawnAt = at;
        tested.key(Kind::Prepare);
        tested.showBoth();
        tested.key(Kind::Snip);
        const auto isRed = [&] {
            const std::uint32_t color = pixelOf(tested.print(0), 200, 100);
            return (color & 0xFF0000) > 0x500000 && (color & 0xFFFF) == 0;
        };
        const auto isGreen = [&] { return (pixelOf(tested.print(0), 200, 100) & 0xFF00) > 0x50 && (pixelOf(tested.print(0), 200, 100) & 0xFF00FF) == 0; };
        CHECK(!isWanted || test::waitFor(isGreen, test::sleepBriefly));
        CHECK(!isRed());
        tested.drag({Left.left + 150, Left.top + 50}, {Left.left + 300, Left.top + 150});
        CHECK(tested.until([&] { return tested.taken.size() == 1; }));
        CHECK((pixelOf(*tested.taken[0].picture, 50, 50) == 0xFF00FF00) == isWanted && isCutFrom(tested.taken[0]) != isWanted);
        // C reads what is under it.
        tested.key(Kind::Snip);
        tested.showBoth();
        tested.mouse(WM_MOUSEMOVE, at);
        CHECK(test::waitFor(
            [&] {
                tested.key(Kind::Color);
                return !tested.isOpen;
            },
            test::sleepBriefly));
        CHECK(tested.wishes.back().number == static_cast<int>(colorAt(at.x, at.y) & 0xFFFFFF));
    }
}

void keepsTheSnipEvenWithAPointerInIt(const graphics::Device& device) {
    Tested tested(device);
    tested.drawnAt = Point{Left.left + 200, Left.top + 100};
    tested.isLocked = true;
    tested.key(Kind::Prepare);
    tested.showBoth();
    tested.key(Kind::Snip);
    tested.drag({Left.left + 150, Left.top + 50}, {Left.left + 300, Left.top + 150});
    CHECK(tested.until([&] { return tested.taken.size() == 1; }));
    CHECK(tested.taken.size() == 1 && pixelOf(*tested.taken[0].picture, 50, 50) == 0xFFFF0000 &&
          pixelOf(*tested.taken[0].picture, 51, 50) == colorAt(Left.left + 201, Left.top + 100));
}

void copiesAColor(const graphics::Device& device) {
    Tested tested(device);
    tested.key(Kind::Snip);
    tested.mouse(WM_MOUSEMOVE, {6300, 400});
    tested.key(Kind::Color);
    CHECK(tested.isOpen && tested.wishes.empty());  // there is no picture yet to read it from
    tested.showBoth();
    // The panel comes once the picture was read back from the graphics chip.
    CHECK(test::waitFor(
        [&] {
            tested.key(Kind::Color);
            return !tested.isOpen;
        },
        test::sleepBriefly));
    CHECK(tested.wishes.size() == 1 && tested.wishes[0].what == Do::CopyColor && tested.taken.empty());
}

void waitsForItsPictures(const graphics::Device& device) {
    // S comes before any picture, and the mouse is let go before too.
    Tested tested(device);
    tested.key(Kind::Snip);
    CHECK(tested.isOpen && tested.following() == 2);
    const Image live = tested.print(0);
    CHECK(pixelOf(live, 900, 700) == 0x99000000 || (pixelOf(live, 900, 700) & 0xFFFFFF) == 0);  // only dimmed, with nothing frozen
    tested.drag({7850, 200}, {8000, 300});
    CHECK(!tested.isHearing && tested.isOpen && tested.taken.empty());  // the card waits for the snip too
    tested.show(1);
    CHECK(!tested.until([&] { return !tested.taken.empty(); }, 200));  // one of two
    tested.show(0);
    CHECK(tested.until([&] { return tested.taken.size() == 1 && !tested.isOpen; }) && isCutFrom(tested.taken[0]));
    CHECK(tested.until([&] { return tested.following() == 0; }));

    // Pictures that never come are given up, and nothing is taken.
    tested.key(Kind::Snip);
    tested.drag({6100, 200}, {6200, 300});
    CHECK(tested.until([&] { return tested.following() == 0 && !tested.isOpen; }) && tested.taken.size() == 1);
}

void showsWhatIsChosen(const graphics::Device& device) {
    Settings settings;
    settings.guideLines = false;
    settings.showPanel = false;
    Tested tested(device, settings);
    tested.key(Kind::Prepare);
    tested.showBoth();
    tested.key(Kind::Snip);
    tested.mouse(WM_MOUSEMOVE, {6100, 400});
    tested.mouse(WM_LBUTTONDOWN, {6100, 400});
    tested.mouse(WM_MOUSEMOVE, {6300, 500});
    CHECK(tested.until([&] { return pixelOf(tested.print(0), 100, 300) << 8 == colorAt(6100, 400) << 8; }));
    const Image seen = tested.print(0);
    CHECK(pixelOf(seen, 299, 399) << 8 == colorAt(6299, 499) << 8);  // the last pixel of it
    const auto dimmed = [](std::uint32_t color) {
        const auto part = [&](int shift) { return ((color >> shift & 0xFF) * 102 + 127) / 255; };
        return std::array{part(16), part(8), part(0)};
    };
    const auto parts = [](std::uint32_t color) { return std::array{color >> 16 & 0xFF, color >> 8 & 0xFF, color & 0xFF}; };
    const auto isNear = [](const auto& a, const auto& b) {
        return std::ranges::equal(a, b, [](std::uint32_t x, std::uint32_t y) { return x <= y + 1 && y <= x + 1; });
    };
    CHECK(isNear(parts(pixelOf(seen, 600, 700)), dimmed(colorAt(6600, 800))));
    CHECK((pixelOf(seen, 99, 350) & 0xFFFFFF) == 0x0078D7);  // the line around it
    const Image right = tested.print(1);
    CHECK(isNear(parts(pixelOf(right, 10, 10)), dimmed(colorAt(7930, 110))));
    tested.view->close();
    CHECK(tested.until([&] { return !tested.isOpen; }) && tested.taken.empty());
    CHECK((pixelOf(tested.print(0), 100, 300) & 0xFFFFFF) == 0);  // nothing of it is left
}

// Motion holds nothing up, neither as it comes nor as it goes.
void fadesInAndOut(const graphics::Device& device) {
    Tested tested(device, {}, true);
    const auto isThrough = [&](std::size_t screen) {
        constexpr LONG_PTR Both = WS_EX_TRANSPARENT | WS_EX_LAYERED;
        return (GetWindowLongPtrW(tested.view->windows()[screen], GWL_EXSTYLE) & Both) == Both;
    };
    const auto isEmpty = [](const Image& seen) {
        const auto* const pixels = reinterpret_cast<const std::uint32_t*>(seen.pixels().data());
        return std::all_of(pixels, pixels + std::size_t{seen.width()} * seen.height(), [](std::uint32_t each) { return (each & 0xFFFFFF) == 0; });
    };
    // The place where the toolbar ends, in its middle
    const auto toolbarThere = [&] { return (pixelOf(tested.print(0), Left.width() / 2 + 30, 40) & 0xFFFFFF) != 0; };

    tested.key(Kind::Snip);
    CHECK(tested.isOpen && tested.isHearing && !isThrough(0));
    CHECK(tested.until(toolbarThere));

    // An area that is taken before the screen is all dimmed
    tested.key(Kind::Close);
    CHECK(!tested.isOpen && !tested.isHearing && isThrough(0) && isThrough(1));
    CHECK(tested.until([&] { return !isThrough(0) && !isThrough(1); }));
    CHECK(isEmpty(tested.print(0)) && isEmpty(tested.print(1)));
    tested.key(Kind::Prepare);
    tested.showBoth();
    tested.key(Kind::Snip);
    tested.drag({6100, 200}, {6400, 350});
    CHECK(!tested.isHearing && isThrough(0));
    CHECK(tested.until([&] { return tested.taken.size() == 1; }) && isCutFrom(tested.taken[0]));

    // The next one while that still fades
    tested.showBoth();
    tested.key(Kind::Snip);
    CHECK(tested.isOpen && !isThrough(0) && !isThrough(1));
    tested.drag({7800, 150}, {8100, 1000});
    CHECK(tested.until([&] { return tested.taken.size() == 2; }) && isCutFrom(tested.taken[1]));
    tested.showBoth();
    tested.key(Kind::Snip);
    Sleep(600);  // longer than anything fades
    CHECK(tested.isOpen && !isThrough(0) && toolbarThere());

    // All of the screen lights up for a moment, and nothing is left of that either.
    tested.key(Kind::Toolbar);
    for (int i = 0; i < 3; ++i) {
        tested.key(Kind::Right);
    }
    tested.key(Kind::Choose);
    CHECK(!tested.isHearing && isThrough(0));
    CHECK(tested.until([&] { return tested.taken.size() == 3; }) && isCutFrom(tested.taken[2]));
    CHECK(tested.until([&] { return !isThrough(0); }) && isEmpty(tested.print(0)));

    // With the animations of Windows off it is there and gone at once.
    tested.view->know({.settings = {}, .folder = {}, .look = lookThat(false)});
    tested.key(Kind::Release);
    tested.key(Kind::Snip);
    CHECK(tested.isOpen && toolbarThere());
    tested.key(Kind::Close);
    CHECK(!tested.isOpen && !isThrough(0) && isEmpty(tested.print(0)));
}

void drawsByHand(const graphics::Device& device) {
    Settings settings;
    settings.showPanel = false;
    Tested tested(device, settings);
    tested.key(Kind::Prepare);
    tested.showBoth();
    tested.key(Kind::Snip);
    tested.key(Kind::Toolbar);
    tested.key(Kind::Right);
    tested.key(Kind::Choose);  // freeform
    tested.mouse(WM_MOUSEMOVE, {6100, 400});
    tested.mouse(WM_LBUTTONDOWN, {6100, 400});
    for (const Point at : {Point{6300, 400}, Point{6300, 600}, Point{6100, 600}}) {
        tested.mouse(WM_MOUSEMOVE, at);
    }
    CHECK(tested.until([&] { return (pixelOf(tested.print(0), 200, 300) & 0xFFFFFF) == 0x0078D7; }));
    CHECK((pixelOf(tested.print(0), 300, 400) & 0xFFFFFF) == 0x0078D7);
    tested.mouse(WM_LBUTTONUP, {6100, 600});
    CHECK(tested.until([&] { return tested.taken.size() == 1; }));
    const Image& cut = *tested.taken[0].picture;
    CHECK(cut.width() == 201 && cut.height() == 201 && pixelOf(cut, 100, 100) == colorAt(6200, 500));
}

void asksWithAMenu(const graphics::Device& device) {
    Tested tested(device);
    tested.key(Kind::Snip);
    tested.key(Kind::Folder, 3);
    CHECK((tested.wishes == std::vector<SnipScene::Wish>{{.what = Do::ChooseNumber, .number = 3}}));
    // While its menu is open it hands the keys on, and a folder that is chosen there shows.
    std::vector<WPARAM> handed;
    tested.inMenu = [&] {
        tested.note([&] { CHECK(tested.isHearing && tested.isOpen); });
        tested.view->know({.settings = {}, .folder = L"Client work", .look = {}});
        for (const Kind kind : {Kind::Down, Kind::Unused, Kind::Color, Kind::Choose, Kind::Close}) {
            tested.view->hear({.kind = kind});
        }
        tested.view->hear({.kind = Kind::Folder, .folder = 2});  // as it says beside a line
        // The loop of a menu, which has the thread now
        CHECK(test::waitFor([&] { return handed.size() >= 3; }, [&] {
            MSG message;
            while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
                if (message.message == WM_KEYDOWN) {
                    handed.push_back(message.wParam);
                }
                DispatchMessageW(&message);
            }
            return true;
        }));
    };
    tested.key(Kind::Toolbar);
    tested.key(Kind::Left);
    tested.key(Kind::Left);
    tested.key(Kind::Left);
    tested.key(Kind::Left);
    tested.key(Kind::Left);  // Close, Settings, Delay, Panel, Folder
    tested.key(Kind::Choose);
    CHECK(tested.until([&] { return tested.wishes.size() == 3; }));
    CHECK(tested.wishes[1].what == Do::FolderMenu && tested.wishes[1].below.width() > 0);
    CHECK((tested.wishes[2] == SnipScene::Wish{.what = Do::ChooseNumber, .number = 2}));
    CHECK((handed == std::vector<WPARAM>{VK_DOWN, VK_RETURN, VK_ESCAPE}) && tested.isHearing && tested.isOpen);
    tested.key(Kind::Close);
    tested.key(Kind::Close);
    CHECK(!tested.isOpen && !tested.isHearing);

    // Snip in a moment: it goes, and comes back by itself.
    tested.view->openLater(std::chrono::milliseconds(150));
    CHECK(tested.until([&] { return tested.isOpen; }));
    tested.key(Kind::Right);
    CHECK(tested.moved.size() == 1);
    tested.mouse(WM_RBUTTONUP, {6500, 900});
    CHECK(!tested.isOpen && tested.taken.empty());

    // For a GIF it is for a GIF again, and the next one after that isn't.
    tested.view->open(SnipView::Purpose::Recording);
    CHECK(tested.until([&] { return tested.isOpen; }));
    tested.view->openLater(std::chrono::milliseconds(150));
    CHECK(tested.until([&] { return !tested.isOpen; }) && tested.until([&] { return tested.isOpen; }));
    tested.drag({6100, 200}, {6400, 350});
    CHECK(tested.until([&] { return tested.recorded.size() == 1; }) && tested.taken.empty());
    tested.view->openLater(std::chrono::milliseconds(50));
    CHECK(tested.until([&] { return tested.isOpen; }));
    tested.showBoth();
    tested.drag({6100, 200}, {6400, 350});
    CHECK(tested.until([&] { return tested.taken.size() == 1; }) && tested.recorded.size() == 1);

    // Whoever waits for that snip hears that there won't be one.
    CHECK(tested.until([&] { return !tested.isOpen; }));
    const int before = tested.closes;
    tested.view->openLater(std::chrono::seconds(60));
    tested.view->close();
    CHECK(tested.until([&] { return tested.closes == before + 1; }) && !tested.isOpen);
}

// Whatever lies behind it, as with Windows' own.
void hasTheColorOfWindowsOwnToolbar(const graphics::Device& device) {
    Settings settings;
    applyLook(settings, Look::LikeWindows);
    Tested tested(device);
    SnipView::Known known{.settings = settings, .folder = {}, .look = {}};
    tested.view->know(known);
    // The toolbar is in the middle of the first screen, one pixel from the top. This place in it is empty.
    const auto atToolbar = [&] { return pixelOf(tested.print(0), Left.width() / 2 + 30, 4) & 0xFFFFFF; };
    tested.key(Kind::Snip);
    CHECK(tested.until([&] { return atToolbar() == 0xBABABA; }));  // it doesn't wait for the picture
    tested.showBoth();
    tested.mouse(WM_MOUSEMOVE, {6200, 500});
    CHECK(tested.until([&] { return (pixelOf(tested.print(0), 100, 4) & 0xFFFFFF) != 0; }) && atToolbar() == 0xBABABA);
    // Without the transparency effects of Windows
    known.look.apps.windowsToolbar = known.look.apps.surface;
    tested.view->know(known);
    CHECK(tested.until([&] { return atToolbar() == 0xE6E6E6; }));
}

void tellsNarratorWhatThereIs(const graphics::Device& device) {
    Tested tested(device);
    tested.view->know({.settings = {}, .folder = L"Client work", .look = {}});
    tested.key(Kind::Snip);
    // The toolbar is on the screen with the pointer, and that is wherever it is right now.
    HWND window = nullptr;
    CHECK(tested.until([&] {
        for (HWND const each : tested.view->windows()) {
            window = test::namesIn(each).empty() ? window : each;
        }
        return window != nullptr;
    }));
    const std::vector<std::wstring> names{L"Rectangular snip", L"Freeform snip", L"Window snip", L"Full screen snip", L"Record a GIF",
                                          L"Where snips go: Client work", L"Panel", L"Delay", L"Settings", L"Close"};
    CHECK(test::namesIn(window) == names);
    CHECK(test::pressIn(window, L"Delay"));
    CHECK(tested.until([&] { return !tested.wishes.empty() && tested.wishes.back().what == Do::DelayMenu; }));
    CHECK(test::pressIn(window, L"Close"));
    CHECK(tested.until([&] { return !tested.isOpen; }));
}

// As a menu closes, Windows brings up the window in front. If that is always on top, it mustn't stay above.
void staysAboveAfterItsMenu(const graphics::Device& device) {
    Tested tested(device);
    std::atomic<HWND> other = nullptr;
    tested.inMenu = [&] {
        HWND const made = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP, 0, 0, 100, 100, nullptr, nullptr, nullptr, nullptr);
        const BOOL yes = TRUE;
        DwmSetWindowAttribute(made, DWMWA_CLOAK, &yes, sizeof yes);  // nobody sees it, like the view itself here
        SetWindowPos(made, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        other = made;
    };
    tested.key(Kind::Snip);
    HWND window = nullptr;
    CHECK(tested.until([&] {
        for (HWND const each : tested.view->windows()) {
            window = test::namesIn(each).empty() ? window : each;
        }
        return window != nullptr;
    }));
    CHECK(test::pressIn(window, L"Delay"));
    CHECK(tested.until([&] { return other != nullptr; }));
    const auto isAboveIt = [&](HWND pane) {
        HWND below = pane;
        while (below && below != other) {
            below = GetWindow(below, GW_HWNDNEXT);
        }
        return below != nullptr;
    };
    CHECK(tested.until([&] { return std::ranges::all_of(tested.view->windows(), isAboveIt); }));
}

void hasAnEdgeInHighContrast(const graphics::Device& device) {
    Tested tested(device);
    WindowsLook contrast;
    contrast.highContrast = true;
    contrast.apps = look::Dark;
    contrast.apps.surface = look::rgb(0x000000);
    contrast.apps.edge = look::rgb(0xFFFF00);
    tested.key(Kind::Snip);
    tested.showBoth();
    // The toolbar is in the middle and begins 1 pixel below the edge of the screen.
    const auto topLine = [&] { return pixelOf(tested.print(0), Left.width() / 2 + 20, 1) & 0xFFFFFF; };
    CHECK(tested.until([&] { return topLine() == 0xE6E6E6; }));
    tested.view->know({.settings = {}, .folder = {}, .look = contrast});
    CHECK(tested.until([&] { return topLine() == 0xFFFF00; }));
    CHECK((pixelOf(tested.print(0), Left.width() / 2 + 20, 3) & 0xFFFFFF) == 0);
    tested.view->tell(L"No folder is open in File Explorer.");
    CHECK(tested.until([&] { return (pixelOf(tested.print(0), Left.width() / 2, 57) & 0xFFFFFF) == 0xFFFF00; }));
}

void saysWhyAKeyDidNothing(const graphics::Device& device) {
    Tested tested(device);
    tested.key(Kind::Snip);
    tested.showBoth();
    // Between the edge of the line and its words
    const auto below = [&] { return pixelOf(tested.print(0), Left.width() / 2, 59) & 0xFFFFFF; };
    const auto isThere = [&] { return below() == 0xE6E6E6; };
    CHECK(tested.until([&] { return (pixelOf(tested.print(0), Left.width() / 2, 40) & 0xFFFFFF) != 0; }) && !isThere());
    tested.key(Kind::Again);  // nothing was taken so far
    CHECK(tested.until(isThere));
    tested.key(Kind::Left);
    CHECK(tested.until([&] { return !isThere(); }) && tested.isOpen);

    // It doesn't end a drag, and it isn't in the snip.
    tested.mouse(WM_MOUSEMOVE, {Left.left + 860, Left.top + 66});
    tested.mouse(WM_LBUTTONDOWN, {Left.left + 860, Left.top + 66});
    tested.mouse(WM_MOUSEMOVE, {Left.left + 1000, Left.top + 100});
    tested.view->tell(L"No folder has the number 7.");
    CHECK(tested.until(isThere));
    tested.mouse(WM_MOUSEMOVE, {Left.left + 1060, Left.top + 120});
    tested.mouse(WM_LBUTTONUP, {Left.left + 1060, Left.top + 120});
    CHECK(tested.until([&] { return tested.taken.size() == 1; }));
    CHECK((tested.taken[0].where == Rect{Left.left + 860, Left.top + 66, Left.left + 1060, Left.top + 120}));
    const Image& snip = *tested.taken[0].picture;
    CHECK(pixelOf(snip, 100, 8) == colorAt(Left.left + 960, Left.top + 74));

    // By itself after three seconds, and never without the view.
    tested.view->tell(L"No folder is open in File Explorer.");
    tested.key(Kind::Snip);
    CHECK(tested.until([&] { return !isThere(); }));  // on a busy PC the screen still shows the last view for a moment
    CHECK(!tested.until(isThere, 300));
    tested.view->tell(L"No folder is open in File Explorer.");
    CHECK(tested.until(isThere) && tested.until([&] { return !isThere(); }, 5000) && tested.isOpen);
}

void namesEverythingWithF1(const graphics::Device& device) {
    Tested tested(device);
    tested.key(Kind::Snip);
    tested.showBoth();
    tested.mouse(WM_MOUSEMOVE, {Left.left + 1700, Left.top + 900});  // with the lines and the panel out of the way
    // Nothing else is white below the toolbar then.
    const auto letters = [&] {
        const Image screen = tested.print(0);
        int white = 0;
        for (int y = 60; y < 300; ++y) {
            for (int x = 500; x < 1400; ++x) {
                white += (pixelOf(screen, x, y) & 0xFFFFFF) == 0xFFFFFF ? 1 : 0;
            }
        }
        return white;
    };
    CHECK(tested.until([&] { return (pixelOf(tested.print(0), 100, 500) & 0xFFFFFF) != 0; }) && letters() == 0);
    tested.key(Kind::Help);
    CHECK(tested.until([&] { return letters() > 300; }));
    tested.key(Kind::Help);
    CHECK(tested.until([&] { return letters() == 0; }) && tested.isOpen);
    // It lists the key for the color, and that works while it is there. The first one takes it away.
    CHECK(test::waitFor(
        [&] {
            tested.key(Kind::Help);
            tested.key(Kind::Color);
            return !tested.isOpen;
        },
        test::sleepBriefly));
    CHECK(tested.wishes.size() == 1 && tested.wishes[0].what == Do::CopyColor);
    // It is in the way of nobody.
    tested.key(Kind::Snip);
    tested.showBoth();
    tested.key(Kind::Help);
    tested.drag({6500, 160}, {6900, 300});
    CHECK(tested.until([&] { return tested.taken.size() == 1; }) && pixelOf(*tested.taken[0].picture, 100, 50) == colorAt(6600, 210));
}

void offersAFolderInASeries(const graphics::Device& device) {
    Tested tested(device);
    const auto snipSoon = [&] { tested.view->know({.settings = {}, .folder = {}, .look = {}, .seriesUntil = now() + std::chrono::minutes(1)}); };
    // In its upper right corner nothing is written.
    const auto isThere = [&] { return (pixelOf(tested.print(0), Left.width() / 2, 64) & 0xFFFFFF) == 0xF2F2F2; };
    const auto isInTime = [&](DWORD ms) { return tested.until(isThere, ms); };
    tested.key(Kind::Snip);
    CHECK(!isInTime(900) && tested.isOpen);  // not for a single snip
    tested.key(Kind::Close);

    snipSoon();
    tested.key(Kind::Snip);
    tested.showBoth();
    CHECK(tested.until(isThere));
    const auto names = test::namesIn(tested.view->windows()[0]);
    CHECK(names.size() == 12 && names[10] == L"Choose a folder" && names[11] == L"Close");
    CHECK(test::pressIn(tested.view->windows()[0], L"Choose a folder"));
    CHECK(tested.until([&] { return tested.wishes.size() == 1; }) && tested.wishes[0].what == Do::ChooseFolder);
    CHECK(tested.until([&] { return !isThere() && tested.tipsSeen == std::vector{true}; }) && tested.isOpen);
    tested.key(Kind::Close);

    // Whoever knows what to do never sees it.
    tested.key(Kind::Snip);
    tested.key(Kind::Unused);
    CHECK(!isInTime(900));
    tested.key(Kind::Close);
    CHECK(tested.tipsSeen.size() == 1);
    // One that has only just come goes with the view, and wasn't read.
    tested.key(Kind::Snip);
    CHECK(tested.until([&] { return test::namesIn(tested.view->windows()[0]).size() == 12; }));
    tested.key(Kind::Close);
    CHECK(tested.until([&] { return tested.tipsSeen.size() == 2; }));
    std::printf("the hint was there for %s\n", tested.tipsSeen.back() ? "long enough to be read" : "a moment");
}

void comesBackAfterAFault(const graphics::Device& device) {
    Tested tested(device);
    tested.view->know({.settings = {}, .folder = L"Client work", .look = {}});
    tested.inMenu = [] { throw std::runtime_error("no window for choosing a folder"); };
    tested.key(Kind::Snip);
    CHECK(tested.until([&] { return tested.isOpen; }));
    tested.key(Kind::Toolbar);
    for (int i = 0; i < 5; ++i) {
        tested.key(Kind::Right);
    }
    tested.key(Kind::Choose);
    // The screen is free again at once, and after a moment there is a new view.
    CHECK(tested.until([&] { return !tested.isOpen && !tested.isReady; }));
    CHECK(tested.until([&] { return tested.isReady; }));
    tested.inMenu = {};
    tested.key(Kind::Snip);
    CHECK(tested.until([&] { return tested.isOpen && tested.isHearing; }));
}

void choosesForARecording(const graphics::Device& device) {
    Tested tested(device);
    tested.view->open(Purpose::Recording);
    CHECK(tested.until([&] { return tested.isOpen; }));
    tested.drag({7700, 200}, {8000, 300});  // more of it on the left one
    CHECK((tested.recorded == std::vector<Rect>{{7700, 200, 7920, 300}}) && tested.taken.empty() && !tested.isOpen);
}

void saysHowQuickItIs(const graphics::Device& device) {
    using Clock = std::chrono::steady_clock;
    const auto ms = [](Clock::duration time) { return std::chrono::duration<double, std::milli>(time).count(); };
    const auto middle = [](std::vector<double>& times) {
        std::ranges::sort(times);
        return std::pair(times[times.size() / 2], times.back());
    };
    Tested tested(device, {}, true);  // as most have it
    std::vector<double> opening;
    std::vector<double> taking;
    std::vector<double> moving;
    tested.key(Kind::Prepare);
    for (std::size_t i = 0; i < 20; ++i) {
        tested.showBoth();
        auto start = Clock::now();
        tested.key(Kind::Snip);
        opening.push_back(ms(tested.openedAt - start));
        Sleep(60);
        tested.mouse(WM_MOUSEMOVE, {6100, 200});
        tested.mouse(WM_LBUTTONDOWN, {6100, 200});
        // Slow enough for the panel to be drawn again nearly every time.
        const double before = tested.workOfView();
        for (int step = 1; step <= 40; ++step) {
            Sleep(9);
            tested.mouse(WM_MOUSEMOVE, {6100 + 10 * step, 200 + 8 * step});
        }
        moving.push_back((tested.workOfView() - before) / 40);
        start = Clock::now();
        tested.mouse(WM_LBUTTONUP, {6900, 700});
        CHECK(tested.until([&] { return tested.taken.size() == i + 1; }));
        taking.push_back(ms(tested.takenAt - start));
    }
    // In the look of Windows, with the screen shining through the toolbar. Opened and closed only.
    std::vector<double> likeWindows;
    Settings settings;
    applyLook(settings, Look::LikeWindows);
    tested.view->know({.settings = settings, .folder = {}, .look = {}});
    for (int i = 0; i < 20; ++i) {
        tested.showBoth();
        const auto start = Clock::now();
        tested.key(Kind::Snip);
        likeWindows.push_back(ms(tested.openedAt - start));
        Sleep(60);
        tested.view->close();
        CHECK(tested.until([&] { return !tested.isOpen; }));
    }
    const auto [openLikeWindows, slowestLikeWindows] = middle(likeWindows);
    const auto [open, slowestOpen] = middle(opening);
    const auto [move, slowestMove] = middle(moving);
    const auto [take, slowestTake] = middle(taking);
    std::printf("two screens, S to dimmed: %.1f ms, slowest of 20 %.1f ms\n", open, slowestOpen);
    std::printf("the same in the look of Windows: %.1f ms, slowest of 20 %.1f ms\n", openLikeWindows, slowestLikeWindows);
    std::printf("one move of the mouse with the panel: %.2f ms of work, at most %.2f ms\n", move, slowestMove);
    std::printf("mouse released to the snip: %.1f ms, slowest %.1f ms\n", take, slowestTake);
}

}  // namespace

int main() {
    const auto screens = capture::findScreens();
    CHECK(!screens.empty());
    if (!screens.empty()) {
        const auto device = graphics::createDevice(screens.front().adapter.Get());
        takesWhatIsDragged(device);
        takesTheSameAreaAgain(device);
        leavesOutAPointerThatIsDrawn(device);
        keepsTheSnipEvenWithAPointerInIt(device);
        copiesAColor(device);
        takesThePointerIfAsked(device);
        waitsForItsPictures(device);
        showsWhatIsChosen(device);
        fadesInAndOut(device);
        drawsByHand(device);
        asksWithAMenu(device);
        hasTheColorOfWindowsOwnToolbar(device);
        tellsNarratorWhatThereIs(device);
        staysAboveAfterItsMenu(device);
        hasAnEdgeInHighContrast(device);
        saysWhyAKeyDidNothing(device);
        namesEverythingWithF1(device);
        offersAFolderInASeries(device);
        comesBackAfterAFault(device);
        choosesForARecording(device);
        saysHowQuickItIs(device);
    }
    return test::checkResult();
}

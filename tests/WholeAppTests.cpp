// A GIF from the shortcut to the file in the folder, through the real program: the app, the view in
// which the area is chosen, the recorder and the editor, which is a process of its own.
//
// Only the screen is made up. It lies far outside the real ones, and nothing reaches those. Keys and
// the mouse are calls and messages to the program alone, and all places are this test's own.

#include "Check.h"
#include "GifReader.h"
#include "GifSamples.h"
#include "Narrator.h"
#include "OnWindows.h"
#include "OwnLoad.h"
#include "app/Program.h"
#include "app/Shell.h"
#include "capture/Screen.h"
#include "capture/ScreenPicture.h"
#include "graphics/Device.h"
#include "recorder/editor/window/RunEditor.h"
#include "win/Clock.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <future>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

using namespace snip;
using namespace snip::test;
using namespace std::chrono_literals;
using app::Setup;
using app::Stage;
using Button = Card::Button;
using Kind = KeyAction::Kind;
namespace fs = std::filesystem;

namespace {

constexpr Rect Screen{6000, 100, 6640, 580};
constexpr Rgb Red = 0xFF0000;
constexpr Rgb Green = 0x00FF00;
constexpr Rgb Blue = 0x0000FF;
constexpr Rgb White = 0xFFFFFF;
using Colors = std::vector<Rgb>;

// A screen of one color at a time, whose pictures are on the graphics chip like real ones. Whoever
// wants to can follow it, also several at once.
class MadeUpDesk {
public:
    explicit MadeUpDesk(graphics::Device chip) : device_(std::move(chip)) {}

    [[nodiscard]] std::vector<view::Sight> sights() {
        return {{.area = Screen, .dpi = 96, .device = device_, .follow = [this](capture::Follower& follower) { return add(follower); }}};
    }
    [[nodiscard]] recorder::ScreenSource source() {
        readsAtStart_ = read_.load();
        return {.screen = {.name = L"made up", .area = Screen, .redraw = 13ms, .turn = {}, .adapter = {}, .output = {}},
                .follow = [this](capture::Follower& follower) { return add(follower); },
                .read = [this, reader = std::make_shared<capture::PictureReader>(device_)](const capture::ScreenPicture& picture,
                                                                                           const Rect& part, recorder::Patch& tiles) {
                    ++read_;
                    recorder::readTiles(*reader, picture, part, tiles);
                },
                .isLocked = [] { return false; },
                .isThere = [] { return true; }};
    }

    // Each stays long enough to be a frame of its own.
    void show(std::initializer_list<Rgb> colors) {
        for (const Rgb color : colors) {
            const Image image = plain(static_cast<std::uint32_t>(Screen.width()), static_cast<std::uint32_t>(Screen.height()), color);
            auto picture = std::make_shared<capture::ScreenPicture>();
            picture->texture = graphics::makeTexture(device_, image.width(), image.height(), false);
            picture->screen = Screen;
            device_.context->UpdateSubresource(picture->texture.Get(), 0, nullptr, image.pixels().data(), static_cast<UINT>(image.stride()), 0);
            picture->appeared = now();
            const int before = read_;
            {
                const std::scoped_lock lock(mutex_);
                latest_ = std::move(picture);
                for (capture::Follower* const each : followers_) {
                    hand(*each);
                }
            }
            Sleep(60);
            CHECK(waitFor([&] { return !isRecording || read_ > before; }, sleepBriefly, 120'000));
        }
    }

    // The recorder has the picture that was there when it began. Another one that comes before that
    // would take its place.
    [[nodiscard]] bool waitForReader() {
        isRecording = waitFor([&] { return read_ > readsAtStart_; }, sleepBriefly);
        return isRecording;
    }

    bool isRecording = false;  // so somebody reads each picture

private:
    std::shared_ptr<void> add(capture::Follower& follower) {
        const std::scoped_lock lock(mutex_);
        followers_.push_back(&follower);
        if (latest_) {
            hand(follower);
        }
        return {&follower, [this](capture::Follower* gone) {
                    const std::scoped_lock leaving(mutex_);
                    std::erase(followers_, gone);
                }};
    }
    void hand(capture::Follower& follower) {
        const std::vector<Rect> whole{latest_->whole()};
        const capture::Pointer none{};
        follower.take({.picture = latest_, .pictureChanged = true, .changed = whole, .pointer = none});
    }

    graphics::Device device_;
    std::atomic<int> read_ = 0;
    std::atomic<int> readsAtStart_ = 0;
    std::mutex mutex_;
    std::vector<capture::Follower*> followers_;
    std::shared_ptr<const capture::ScreenPicture> latest_;
};

Setup setupFor(const std::wstring& name) {
    const fs::path folder = fs::temp_directory_path() / name;
    return {.places = {.ownFolder = (folder / L"own").wstring(),
                       .registry = L"Software\\" + name,
                       .usualFolder = {.path = (folder / L"Client work").wstring(), .name = L"Client work"},
                       .apart = name,
                       .isTest = true},
            .signIn = L"Software\\" + name + L"\\SignIn",
            .classes = L"Software\\" + name + L"\\Classes",
            .startSelf = [name](const std::wstring& words) { return app::startSelf(name + L" " + words); },
            .firstWords = {name},
            .edit = recorder::editor::runEditor};
}

// The program on a thread of its own, and the person on this one.
struct Program {
    Program(const wchar_t* what, const graphics::Device& chip) : name(ownName(what)), folder(what), key(what), desk(chip) {
        fs::create_directories(own);
        fs::create_directories(work);
        auto stage = std::make_shared<Stage>();
        stage->findSights = [this] { return desk.sights(); };
        stage->source = [this] { return desk.source(); };
        stage->ready = [this](const Stage::Parts& given) {
            parts.emplace(given);
            isReady.set_value();
        };
        Setup setup = setupFor(name);
        setup.stage = std::move(stage);
        runs = std::async(std::launch::async, [setup = std::move(setup)] { return app::run({.as = StartOrder::As::App, .isQuiet = true}, setup); });
        CHECK(isReady.get_future().wait_for(60s) == std::future_status::ready);
    }
    ~Program() {
        if (runs.valid()) {
            CHECK(exits());
        }
    }

    // Does it on the app's thread, and waits for that.
    template <typename What>
    auto on(What what) {
        using Result = decltype(what(*parts));
        auto done = std::make_shared<std::promise<Result>>();
        parts->app.later([this, done, what = std::move(what)] {
            if constexpr (std::is_void_v<Result>) {
                what(*parts);
                done->set_value();
            } else {
                done->set_value(what(*parts));
            }
        });
        return done->get_future().get();
    }
    template <typename Holds>
    bool until(Holds holds, DWORD longestMs = Patience) {
        return test::waitFor(holds, sleepBriefly, longestMs);
    }

    // ---- what the person does
    void pressGifKeys() {
        on([](const auto& all) { all.pressGifKeys(); });
        letViewGoOn();
    }
    // The view does one thing after the other, so everything before this has been done after it.
    void letViewGoOn() { pressInView(Kind::Unused); }
    void pressInView(Kind kind) {
        auto done = std::make_shared<std::promise<void>>();
        parts->snips.view().hear({.kind = kind}, [done] { done->set_value(); });
        CHECK(done->get_future().wait_for(60s) == std::future_status::ready);
    }
    void mouse(UINT message, Point at) const {
        SendMessageW(parts->snips.view().windows().front(), message, 0, MAKELPARAM(at.x - Screen.left, at.y - Screen.top));
    }
    void drag(const Rect& area) const {
        mouse(WM_MOUSEMOVE, {area.left, area.top});
        mouse(WM_LBUTTONDOWN, {area.left, area.top});
        mouse(WM_MOUSEMOVE, {area.right, area.bottom});
        mouse(WM_LBUTTONUP, {area.right, area.bottom});
    }
    void click(Button button) {
        CHECK(until([&] { return offers(button); }));
        on([button](const auto& all) { all.app.pressed(button); });
    }
    // With Win+Shift+G, from there to the first picture.
    void record(const Rect& area) {
        desk.isRecording = false;
        pressGifKeys();
        drag(area);
        CHECK(until([&] { return isRecording(); }));
        CHECK(desk.waitForReader());
    }
    void stop() {
        desk.isRecording = false;
        on([](const auto& all) { all.pressGifKeys(); });
    }
    void chooseFromTray(TrayItem::Do what, int line = 0) {
        on([&](const auto& all) {
            const TrayState state = all.app.trayState();
            for (const TrayItem& item : what == TrayItem::Do::Recording ? std::vector{state.recorder.at(static_cast<std::size_t>(line))} : trayMenu(state)) {
                if (item.what == what) {
                    all.app.trayChosen(item);
                    return;
                }
            }
            CHECK(!"no such line in the tray menu");
        });
    }
    bool exits() {
        desk.isRecording = false;
        chooseFromTray(TrayItem::Do::Exit);
        return runs.wait_for(60s) == std::future_status::ready && runs.get() == 0;
    }

    // ---- what the person sees
    bool isRecording() {
        return on([](const auto& all) { return all.app.trayState().recorder.size() == 3; });
    }
    std::optional<Card> card() {
        return on([](const auto& all) { return all.app.card(); });
    }
    bool offers(Button button) {
        const auto shown = card();
        return shown && std::ranges::find(shown->offers, button, &Card::Offer::button) != shown->offers.end();
    }
    std::wstring words() {
        const auto shown = card();
        std::wstring all;
        for (const std::wstring& line : shown ? shown->lines : std::vector<std::wstring>{L"nothing"}) {
            all += (all.empty() ? L"" : L" / ") + line;
        }
        return all;
    }
    bool says(const std::wstring& expected) {
        const bool does = until([&] { return words() == expected; });
        if (!does) {
            std::fprintf(stderr, "the card says: %ls\n", words().c_str());
        }
        return does;
    }
    [[nodiscard]] std::vector<fs::path> saved(const wchar_t* ending = L".gif") const {
        std::vector<fs::path> files;
        for (const auto& each : fs::directory_iterator(work)) {
            if (each.path().extension() == ending) {
                files.push_back(each.path());
            }
        }
        std::ranges::sort(files);
        return files;
    }
    [[nodiscard]] std::ptrdiff_t leftInRecordings() const {
        std::error_code none;
        return std::distance(fs::directory_iterator(own / L"Recordings", none), {});
    }

    std::wstring name;
    OwnFolder folder;
    OwnKey key;
    fs::path own = folder / L"own";
    fs::path work = folder / L"Client work";
    MadeUpDesk desk;
    std::promise<void> isReady;
    std::optional<Stage::Parts> parts;  // only for the app's thread, but for the view's windows and keys
    std::future<int> runs;
};

// Nothing if it is no whole GIF, or is just being replaced.
std::optional<Gif> gifIn(const fs::path& file) {
    try {
        return readGif(contentsOf(file));
    } catch (const GifError&) {
        return std::nullopt;
    }
}
Colors colorsOf(const fs::path& file) {
    Colors colors;
    if (const auto gif = gifIn(file)) {
        std::ranges::transform(gif->frames, std::back_inserter(colors), [](const GifFrame& frame) { return colorAt(frame.picture, 0); });
    }
    return colors;
}

// Whether a GIF shows these colors, one after the other. If not, it says which it does.
bool shows(const fs::path& file, const Colors& expected) {
    const Colors colors = colorsOf(file);
    if (colors != expected) {
        std::fputs("the GIF shows", stderr);
        for (const GifFrame& frame : gifIn(file).value_or(Gif{}).frames) {
            std::fprintf(stderr, " %06X for %u", colorAt(frame.picture, 0), frame.delay);
        }
        std::fputs("\n", stderr);
    }
    return colors == expected;
}

void chooseFolder(Program& program) {
    program.on([&](const auto& all) { all.app.chooseFolder(Folder{.path = program.work.wstring(), .name = L"Client work"}); });
}

HWND editorWindow(DWORD notThis) {
    HWND found = nullptr;
    for (HWND window = nullptr; (window = FindWindowExW(nullptr, window, L"SnippingControls", nullptr)) != nullptr;) {
        DWORD process = 0;
        GetWindowThreadProcessId(window, &process);
        wchar_t program[MAX_PATH]{};
        const Handle owner(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process));
        DWORD length = MAX_PATH;
        if (process != notThis && IsWindowVisible(window) && owner && QueryFullProcessImageNameW(owner.get(), 0, program, &length) &&
            thisProgram() == program) {
            found = window;
        }
    }
    return found;
}

// ---- Tests ----

constexpr Rect Area{6100, 200, 6180, 260};

void recordsEditsAndSaves(const graphics::Device& chip) {
    Program program(L"whole", chip);
    chooseFolder(program);
    program.desk.show({White});
    program.record(Area);
    program.desk.show({Red, Green, Blue, Red});
    program.stop();
    // The picture is on the card at once, whether the GIF is ready or not.
    CHECK(program.card().has_value() && !program.isRecording());
    CHECK(program.says(L"Saved to Client work"));
    CHECK(program.until([&] { return program.saved().size() == 1; }));
    const fs::path file = program.saved().at(0);
    const auto gif = gifIn(file);
    CHECK(gif && gif->width == 80 && gif->height == 60);
    CHECK(shows(file, {White, Red, Green, Blue, Red}));
    // It is on the clipboard too, as a file.
    CHECK(program.on([](const auto& all) { return all.board.file(); }).ends_with(L".gif"));

    program.click(Button::Draw);
    HWND window = nullptr;
    CHECK(program.until([&] { return (window = editorWindow(GetCurrentProcessId())) != nullptr; }));
    // The card is about this GIF, and would lie over the window in which it is edited.
    const auto hasCard = [&] { return program.on([](const auto& all) { return all.app.preview().isVisible(); }); };
    CHECK(program.until([&] { return !hasCard(); }) && program.card().has_value());
    CHECK(asNarrator(window, [&](const auto& holds) { program.until(holds, 200000); }, [](const Reader& reader) {
        return reader.press(L"Delete frame") && reader.press(L"Save");
    }));
    CHECK(program.until([&] { return (colorsOf(file) == Colors{Red, Green, Blue, Red}); }) && program.saved().size() == 1);
    CHECK(!hasCard());  // saving it is no reason to come back
    PostMessageW(window, WM_CLOSE, 0, 0);
    CHECK(program.until([&] { return !IsWindow(window); }) && program.until(hasCard) && program.offers(Button::Draw));

    // The card goes with the choice of another area, so the next one isn't counted with this.
    program.record(Area);
    CHECK(program.until([&] { return !program.card().has_value(); }));
    program.desk.show({Green, Blue});
    program.stop();
    CHECK(program.until([&] { return program.saved().size() == 2; }) && program.says(L"Saved to Client work"));
}

// Long after the card has gone, with everything that was done to it.
void editsWhatComesBack(const graphics::Device& chip) {
    Program program(L"back", chip);
    chooseFolder(program);
    program.desk.show({White});
    program.record(Area);
    program.desk.show({Red, Green, Blue});
    program.stop();
    CHECK(program.until([&] { return program.saved().size() == 1; }) && program.says(L"Saved to Client work"));
    const fs::path file = program.saved().at(0);
    const auto editor = [&](auto act) {
        program.click(Button::Draw);
        HWND window = nullptr;
        CHECK(program.until([&] { return (window = editorWindow(GetCurrentProcessId())) != nullptr; }));
        CHECK(asNarrator(window, [&](const auto& holds) { program.until(holds, 200000); }, act));
        return window;
    };
    const auto close = [&](HWND window) {
        PostMessageW(window, WM_CLOSE, 0, 0);
        CHECK(program.until([&] { return !IsWindow(window); }));
    };
    const HWND first = editor([](const Reader& reader) { return reader.press(L"Delete frame") && reader.press(L"Save"); });
    CHECK(program.until([&] { return (colorsOf(file) == Colors{Red, Green, Blue}); }));
    close(first);

    program.on([](const auto& all) { all.app.cardClosed(); });
    CHECK(!program.card().has_value());
    program.on([](const auto& all) { all.app.bringBack(all.app.recentLines().at(0).snip); });
    CHECK(program.until([&] { return program.offers(Button::Draw); }));
    const HWND second = editor([](const Reader& reader) { return reader.press(L"Undo") && reader.press(L"Save"); });
    CHECK(program.until([&] { return (colorsOf(file) == Colors{White, Red, Green, Blue}); }));
    CHECK(program.saved().size() == 1);
    close(second);
}

void takesASnipMeanwhile(const graphics::Device& chip) {
    Program program(L"snip", chip);
    chooseFolder(program);
    program.desk.show({White});
    program.record(Area);
    program.desk.show({Red});
    program.pressInView(Kind::Prepare);
    program.pressInView(Kind::Snip);
    program.desk.show({Green, Blue});  // the recording goes on while the view is open
    program.drag({6300, 300, 6400, 350});
    program.pressInView(Kind::Release);
    CHECK(program.until([&] { return program.saved(L".png").size() == 1; }));
    CHECK(program.isRecording());
    program.desk.show({Red});
    program.stop();
    CHECK(program.until([&] { return program.saved().size() == 1; }));
    CHECK(shows(program.saved().at(0), {White, Red, Green, Blue, Red}));
}

void cancels(const graphics::Device& chip) {
    Program program(L"cancel", chip);
    chooseFolder(program);
    program.desk.show({White});
    constexpr int CancelLine = 2;
    const auto recordAndCancel = [&] {
        program.record(Area);
        program.desk.show({Red, Green});
        program.desk.isRecording = false;
        program.chooseFromTray(TrayItem::Do::Recording, CancelLine);
        CHECK(program.says(L"Recording canceled") && !program.isRecording());
    };
    recordAndCancel();
    program.click(Button::UndoCancel);
    CHECK(program.says(L"Saved to Client work") && program.saved().size() == 1);
    CHECK(shows(program.saved().at(0), {White, Red, Green}));

    recordAndCancel();
    program.on([](const auto& all) { all.app.cardClosed(); });
    // Nothing is left of it. The pictures of the first one stay, since that can come back.
    CHECK(program.until([&] { return program.leftInRecordings() == 1; }) && program.saved().size() == 1);
    program.on([](const auto& all) { all.app.cardClosed(); });
    CHECK(program.on([](const auto& all) { return all.app.recentLines().size(); }) == 1);
    CHECK(program.leftInRecordings() == 1);
    CHECK(program.exits() && program.leftInRecordings() == 0);
}

void copiesWithoutAFolder(const graphics::Device& chip) {
    Program program(L"clipboard", chip);
    program.desk.show({White});
    program.record(Area);
    program.desk.show({Red});
    program.stop();
    CHECK(program.until([&] { return program.on([](const auto& all) { return all.board.file(); }).ends_with(L".gif"); }));
    const fs::path file = program.on([](const auto& all) { return all.board.file(); });
    CHECK(shows(file, {White, Red}) && program.saved().empty());
    CHECK(program.says(L"Copied") && program.offers(Button::SaveTo));
}

void recordsWhereAWindowWas(const graphics::Device& chip) {
    Program program(L"window", chip);
    chooseFolder(program);
    program.desk.show({White});
    // On the made-up screen, so nobody sees it.
    const Owned<HWND, DestroyWindow> window(CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP, 6200, 250, 120, 90,
                                                            nullptr, nullptr, GetModuleHandleW(nullptr), nullptr));
    ShowWindow(window.get(), SW_SHOWNOACTIVATE);
    program.pressGifKeys();
    program.pressInView(Kind::Toolbar);
    program.pressInView(Kind::Right);
    program.pressInView(Kind::Right);
    program.pressInView(Kind::Choose);  // windows
    program.mouse(WM_MOUSEMOVE, {6250, 300});
    program.mouse(WM_LBUTTONDOWN, {6250, 300});
    program.mouse(WM_LBUTTONUP, {6250, 300});
    CHECK(program.until([&] { return program.isRecording(); }) && program.desk.waitForReader());
    program.desk.show({Red});
    SetWindowPos(window.get(), nullptr, 6400, 400, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    program.desk.show({Green});
    program.stop();
    CHECK(program.until([&] { return program.saved().size() == 1; }));
    const auto gif = gifIn(program.saved().at(0));
    CHECK(gif && gif->width == 120 && gif->height == 90 && shows(program.saved().at(0), {White, Red, Green}));
}

void finishesBeforeItExits(const graphics::Device& chip) {
    Program program(L"exit", chip);
    chooseFolder(program);
    program.desk.show({White});
    program.record(Area);
    program.desk.show({Red, Green});
    CHECK(program.exits());
    CHECK(program.saved().size() == 1 && shows(program.saved().at(0), {White, Red, Green}));
    CHECK(program.leftInRecordings() == 0);
}

// In a process of its own, because Narrator's side of it holds handles too, which this one counts.
constexpr const wchar_t* PressWord = L"press";
int pressIn(HWND window, const std::vector<std::wstring>& buttons) {
    const auto wait = [](const auto& holds) { test::waitFor(holds, sleepBriefly, 200000); };
    return asNarrator(window, wait, [&](const Reader& reader) {
        return std::ranges::all_of(buttons, [&](const std::wstring& each) { return reader.press(each); });
    }) ? 0 : 1;
}

// A GIF that can't come back any more leaves nothing, and one that can hardly anything.
void letsGoOfOldGifs(const graphics::Device& chip) {
    Program program(L"old", chip);
    chooseFolder(program);
    program.desk.show({White});
    std::size_t gifs = 0;
    const auto record = [&] {
        program.desk.show({White});
        program.record({6080, 250, 6560, 560});
        program.desk.show({Red, Green});
        program.stop();
        ++gifs;
        CHECK(program.until([&] { return program.saved().size() == gifs; }) && program.says(L"Saved to Client work"));
    };
    const auto wholeGifs = [&] {
        return std::ranges::count_if(program.saved(), [](const fs::path& each) { return colorsOf(each).size() == 3; });
    };
    const auto edit = [&] {
        const auto whole = wholeGifs();
        program.click(Button::Draw);
        HWND window = nullptr;
        CHECK(program.until([&] { return (window = editorWindow(GetCurrentProcessId())) != nullptr; }));
        const Handle narrator = app::startSelf(std::wstring(PressWord) + L" " + std::to_wstring(reinterpret_cast<std::uintptr_t>(window)) + L" \"Delete frame\" Save");
        CHECK(program.until([&] { return WaitForSingleObject(narrator.get(), 0) == WAIT_OBJECT_0; }) && exitCodeOf(narrator) == 0);
        CHECK(program.until([&] { return wholeGifs() == whole - 1; }));
        PostMessageW(window, WM_CLOSE, 0, 0);
        CHECK(program.until([&] { return !IsWindow(window); }));
    };
    const auto takeSnips = [&](std::size_t count) {
        const std::size_t wanted = program.saved(L".png").size() + count;
        for (int i = 0; i < static_cast<int>(count); ++i) {
            program.pressInView(Kind::Prepare);
            program.pressInView(Kind::Snip);
            program.drag({6300, 300, 6400 + i, 350});
            program.pressInView(Kind::Release);
        }
        CHECK(program.until([&] { return program.saved(L".png").size() == wanted; }));
    };
    struct Load {
        OpenOfOurs open;
        double megabytes = 0;
    };
    // Without a card, on which a GIF plays, and the least it comes to. For a moment there is always something more, such as a picture on its way to a file.
    const auto atRest = [&] {
        program.on([](const auto& all) { all.app.cardClosed(); });
        const std::wstring folder = program.folder.path().filename().wstring();
        const auto now = [&] {
            const auto found = openOfOurs(folder);
            CHECK(found.has_value());
            return Load{.open = found.value_or(OpenOfOurs{}), .megabytes = heapMb()};
        };
        Load least = now();
        for (int i = 0; i < 20; ++i) {
            Sleep(100);
            const Load next = now();
            least = {.open = {.files = std::min(least.open.files, next.open.files),
                              .lists = std::min(least.open.lists, next.open.lists),
                              .programs = std::min(least.open.programs, next.open.programs)},
                     .megabytes = std::min(least.megabytes, next.megabytes)};
        }
        return least;
    };

    // By then all that Windows loads for it is there.
    record();
    edit();
    takeSnips(RecentRemembered);
    CHECK(program.until([&] { return program.leftInRecordings() == 0; }));
    const Load before = atRest();
    constexpr int More = 12;
    constexpr int Edited = 4;
    for (int i = 0; i < More; ++i) {
        record();
        if (i < Edited) {
            edit();
        }
    }
    const Load kept = atRest();
    CHECK(program.leftInRecordings() == More + Edited);
    takeSnips(RecentRemembered);
    CHECK(program.until([&] { return program.leftInRecordings() == 0; }));
    const Load after = atRest();
    const auto say = [&](const char* when, const Load& load) {
        std::printf("%d GIFs, %s: %d files, %d lists and %d programs open, %+.2f MB\n", More, when, load.open.files, load.open.lists, load.open.programs,
                    load.megabytes - before.megabytes);
    };
    say("before", before);
    say("while they can come back", kept);
    say("then", after);
    // The pictures of each, and those of the editor with the list of them
    CHECK(kept.open.files - before.open.files == More + Edited && kept.open.lists - before.open.lists == Edited);
    CHECK(kept.open.programs == before.open.programs);
    CHECK(after.open == before.open);
    // One picture of each would be 7, and one or two may be on their way somewhere.
    CHECK(kept.megabytes - before.megabytes < 3);
    CHECK(after.megabytes - before.megabytes < 3);
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc > 2 && std::wstring_view(argv[1]) == PressWord) {
        return pressIn(reinterpret_cast<HWND>(static_cast<std::uintptr_t>(std::stoull(argv[2]))), {argv + 3, argv + argc});
    }
    if (argc > 1) {
        const std::vector<std::wstring> words(argv + 2, argv + argc);
        return app::run(readStartOrder(words), setupFor(argv[1]));
    }
    CHECK(endAllWithThis());
    const auto screens = capture::findScreens();
    if (screens.empty()) {
        std::puts("there is no screen, and so no graphics chip to make one up on");
        return 0;
    }
    const auto chip = graphics::createDevice(screens.front().adapter.Get());
    recordsEditsAndSaves(chip);
    editsWhatComesBack(chip);
    takesASnipMeanwhile(chip);
    cancels(chip);
    copiesWithoutAFolder(chip);
    recordsWhereAWindowWas(chip);
    finishesBeforeItExits(chip);
    letsGoOfOldGifs(chip);
    return checkResult();
}

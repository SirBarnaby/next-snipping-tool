// Many hours of use in a quarter of an hour: hundreds of snips, pins, drawings, settings, GIFs and edits of
// them. After each round it counts what the program holds on to, which may not grow. And when nothing
// happens, it may not do anything. Real keys and a real mouse, so only on a machine on which nobody works.
//
//   LongJourney <folder for the results> <Snipping.exe>

#include "Journey.h"
#include "win/Handle.h"

#include <psapi.h>
#include <tlhelp32.h>

using namespace probe;
using snip::Handle;

namespace {

DWORD processOfTheApp() {
    DWORD process = 0;
    GetWindowThreadProcessId(Link::find(Role::App), &process);
    return process;
}

// What it holds on to. All of it is Windows' own count.
struct Load {
    double megabytes = 0;  // that belong to it alone
    DWORD handles = 0;
    DWORD gdi = 0;
    DWORD user = 0;
    int threads = 0;
    double processorMs = 0;  // since it was started
};

Load loadOf(DWORD process) {
    const Handle opened(OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, process));
    if (!opened) {
        throw Missing("the program can't be looked at");
    }
    Load load;
    PROCESS_MEMORY_COUNTERS_EX memory{};
    GetProcessMemoryInfo(opened.get(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof memory);
    load.megabytes = static_cast<double>(memory.PrivateUsage) / 1024 / 1024;
    GetProcessHandleCount(opened.get(), &load.handles);
    load.gdi = GetGuiResources(opened.get(), GR_GDIOBJECTS);
    load.user = GetGuiResources(opened.get(), GR_USEROBJECTS);
    FILETIME none{};
    FILETIME kernel{};
    FILETIME user{};
    GetProcessTimes(opened.get(), &none, &none, &kernel, &user);
    const auto msOf = [](const FILETIME& time) { return static_cast<double>(std::uint64_t{time.dwHighDateTime} << 32 | time.dwLowDateTime) / 10'000; };
    load.processorMs = msOf(kernel) + msOf(user);
    const Handle all(CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0));
    THREADENTRY32 thread{};
    thread.dwSize = sizeof thread;
    for (BOOL more = Thread32First(all.get(), &thread); more; more = Thread32Next(all.get(), &thread)) {
        load.threads += thread.th32OwnerProcessID == process ? 1 : 0;
    }
    return load;
}

void sayLoad(const char* when, const Load& load) {
    say("        %-22s %7.1f MB  %5lu handles  %4lu GDI  %4lu USER  %3d threads\n", when, load.megabytes, load.handles, load.gdi, load.user, load.threads);
}

// The settings, drawing and the GIF editor run as processes of their own, which end with their window.
int processesLike(const fs::path& program) {
    const Handle all(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    PROCESSENTRY32W process{};
    process.dwSize = sizeof process;
    int count = 0;
    for (BOOL more = Process32FirstW(all.get(), &process); more; more = Process32NextW(all.get(), &process)) {
        count += program.filename() == process.szExeFile ? 1 : 0;
    }
    return count;
}

// Always another place and size, and never under the card.
Rect nextArea() {
    static int number = 0;
    ++number;
    const int left = 100 + number * 37 % 500;
    const int top = 120 + number * 53 % 300;
    return {left, top, left + 120 + number * 71 % 500, top + 90 + number * 43 % 300};
}

HWND card(const Journey& journey) { return journey.window(L"SnippingPreview", "the preview isn't there"); }

void rest() {
    waitUntil([] { return seenWindow(L"SnippingPreview") == nullptr; }, 40000);
    sleepFor(3000);
}

void close(HWND window) {
    PostMessageW(window, WM_CLOSE, 0, 0);
    if (!waitUntil([&] { return !IsWindow(window); }, 10000)) {
        throw Missing("a window doesn't close");
    }
    sleepFor(500);
}

// The snip or GIF of last time
HWND pinLast(const Journey& journey) {
    tapWith({VK_LWIN, VK_LSHIFT}, 'D');
    HWND const pin = journey.window(L"SnippingPin", "the pin doesn't come");
    sleepFor(500);
    return pin;
}
void unpin(HWND pin) {
    glideTo(middleOf(placeOf(pin)));
    press();
    letGo();
    press();
    letGo();
    if (!waitUntil([&] { return !IsWindow(pin) || !IsWindowVisible(pin); }, 5000)) {
        throw Missing("a pin doesn't close");
    }
}

void drawOnLast(const Journey& journey) {
    journey.click(card(journey), L"Draw");
    const WithoutPaper withoutPaper;
    HWND const window = journey.window(L"SnippingControls", "the window for drawing doesn't come", 20000);
    sleepFor(2000);
    const Point middle = middleOf(placeOf(window));
    drag({middle.x - 40, middle.y}, {middle.x + 40, middle.y + 20});
    sleepFor(300);
    tapWith({VK_LCONTROL}, 'S');
    sleepFor(1000);
    close(window);
}

void lookAtSettings(const Journey& journey) {
    const WithoutPaper withoutPaper;
    journey.start(L"");
    HWND const window = journey.window(L"SnippingControls", "the settings don't open", 20000);
    sleepFor(1500);
    close(window);
}

std::size_t gifsIn(const fs::path& folder) {
    std::error_code none;
    return static_cast<std::size_t>(std::ranges::count_if(fs::directory_iterator(folder, none), [](const auto& each) { return each.path().extension() == L".gif"; }));
}

// Only the pointer moves in it, and that is enough for frames.
void record(const Journey& journey, int seconds, const Rect& area = {300, 250, 780, 560}) {
    const std::size_t before = gifsIn(journey.saved);
    tapWith({VK_LWIN, VK_LSHIFT}, 'G');
    (void)journey.window(L"SnippingView", "the view for a GIF doesn't come");
    drag({area.left, area.top}, {area.right, area.bottom});
    sleepFor(500);
    for (int i = 0; i < seconds * 2; ++i) {
        glideTo({area.left + 40 + i * 97 % 400, area.top + 30 + i * 61 % 240}, 450);
    }
    tapWith({VK_LWIN, VK_LSHIFT}, 'G');
    if (!waitUntil([&] { return gifsIn(journey.saved) > before; }, 30000)) {
        throw Missing("the GIF isn't saved");
    }
    sleepFor(1000);
}
void editLast(const Journey& journey) {
    journey.click(card(journey), L"Edit");
    const WithoutPaper withoutPaper;
    HWND const window = journey.window(L"SnippingControls", "the GIF editor doesn't come", 20000);
    sleepFor(2500);
    journey.click(window, L"Delete frame");
    sleepFor(500);
    journey.click(window, L"Save");
    sleepFor(2500);
    close(window);
}

constexpr int Rounds = 7;
constexpr int SnipsInARow = 30;

void goRound(const Journey& journey) {
    journey.saveInto(journey.saved);
    const std::size_t before = journey.filesIn(journey.saved).size();
    std::vector<Rect> areas;
    for (int i = 0; i < SnipsInARow; ++i) {
        areas.push_back(nextArea());
        journey.take(areas.back(), 100);
    }
    journey.take({0, 0, GetSystemMetrics(SM_CXSCREEN) - 400, GetSystemMetrics(SM_CYSCREEN) - 60}, 200);
    const std::size_t wanted = before + SnipsInARow + 1;
    expect(journey.waitForFiles(wanted, journey.saved, 30000) == wanted, "each snip of the series has its file");
    if (const auto files = journey.filesIn(journey.saved); files.size() >= wanted) {
        const auto picture = journey.pictureIn(files[wanted - 2]);
        expect(picture && isCutFrom(*picture, areas.back()), "and the last of them is right in every pixel");
    }
    unpin(pinLast(journey));
    journey.take(nextArea());  // brings the card back
    drawOnLast(journey);
    lookAtSettings(journey);
    // Without a folder for a while
    journey.take(nextArea());
    journey.click(card(journey), L"Stop saving");
    sleepFor(500);
    journey.take(nextArea());
    journey.take(nextArea());
}

void holdsOnToNothing(const Journey& journey) {
    const DWORD process = processOfTheApp();
    std::vector<Load> loads;
    rest();
    sayLoad("before", loadOf(process));
    for (int round = 1; round <= Rounds; ++round) {
        try {
            goRound(journey);
        } catch (const std::exception& error) {
            expect(false, error.what());
            tap(VK_ESCAPE, 2);
        }
        rest();
        loads.push_back(loadOf(process));
        sayLoad(("after round " + std::to_string(round)).c_str(), loads.back());
    }
    expect(processOfTheApp() == process, "it is the same program as in the beginning, so it hasn't crashed or started again");
    // In the first two rounds Windows loads all that is needed. After them it should stay about as it is.
    const Load& early = loads[1];
    const Load& late = loads.back();
    const auto grownBy = [](DWORD from, DWORD to) { return static_cast<int>(to) - static_cast<int>(from); };
    say("        in %d rounds: %+.1f MB, %+d handles, %+d GDI, %+d USER, %+d threads\n", Rounds - 2, late.megabytes - early.megabytes,
        grownBy(early.handles, late.handles), grownBy(early.gdi, late.gdi), grownBy(early.user, late.user), late.threads - early.threads);
    expect(late.megabytes - early.megabytes < 5, "it takes no more memory");
    expect(grownBy(early.handles, late.handles) < 6, "and holds no more handles");
    expect(grownBy(early.gdi, late.gdi) < 5 && grownBy(early.user, late.user) < 5, "nor GDI or USER objects");
    expect(late.threads - early.threads < 4, "nor threads");
}

// The recorded pictures of a GIF stay on the disk, so that it can be edited again, and the program keeps their
// files open. That ends once it isn't among the 20 newest snips and GIFs any more, and then nothing is left.
void letsGoOfGifs(const Journey& journey) {
    const DWORD process = processOfTheApp();
    constexpr int Gifs = 5;
    constexpr int Remembered = 20;
    constexpr Rect Large{100, 100, 1400, 900};  // 4 MB for each picture of it
    const auto makeGif = [&] {
        journey.saveInto(journey.saved);
        record(journey, 4, Large);
        editLast(journey);
        HWND const pin = pinLast(journey);
        sleepFor(2000);
        unpin(pin);
        rest();
    };
    const auto forget = [&] {
        for (int i = 0; i < Remembered; ++i) {
            journey.take(nextArea(), 100);
        }
        rest();
    };
    makeGif();  // Windows loads what the first one needs
    forget();
    const Load before = loadOf(process);
    sayLoad("before the GIFs", before);
    for (int i = 0; i < Gifs; ++i) {
        makeGif();
        sayLoad(("after GIF " + std::to_string(i + 1)).c_str(), loadOf(process));
    }
    const Load kept = loadOf(process);
    expect(kept.handles <= before.handles + 4 * Gifs, "a GIF that can be edited again holds few handles");
    forget();
    const Load after = loadOf(process);
    sayLoad("after 20 snips", after);
    expect(after.handles <= before.handles + 2, "once it can't come back it holds none");
    expect(after.megabytes - before.megabytes < 8, "and no memory");
    expect(after.gdi <= before.gdi + 1 && after.user <= before.user + 1, "and no GDI or USER objects");
}

void playsForLong(const Journey& journey) {
    journey.saveInto(journey.saved);
    record(journey, 4);
    HWND const pin = pinLast(journey);
    // Without movement in Windows, as on GitHub's machine, it stands still until it is clicked.
    BOOL moves = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &moves, 0);
    if (!moves) {
        clickAt(middleOf(placeOf(pin)));
    }
    glideTo({1500, 900});
    rest();
    const DWORD process = processOfTheApp();
    const Load before = loadOf(process);
    sayLoad("a GIF begins to play", before);
    constexpr int Seconds = 120;
    sleepFor(Seconds * 1000);
    const Load after = loadOf(process);
    sayLoad("two minutes later", after);
    say("        it took %.2f%% of one processor\n", (after.processorMs - before.processorMs) / (Seconds * 10.0));
    expect(after.processorMs > before.processorMs, "it really plays");
    expect(after.megabytes - before.megabytes < 5 && after.handles < before.handles + 10 && after.gdi < before.gdi + 3, "a pinned GIF that plays takes no more over time");
    unpin(pin);
}

// How many different pictures the pin shows in this time, and how much the program does meanwhile.
std::size_t picturesIn(HWND pin, int seconds) {
    const Rect place = placeOf(pin);
    std::uint64_t last = 0;
    std::size_t changes = 0;
    for (const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(seconds); std::chrono::steady_clock::now() < end; sleepFor(30)) {
        const Image screen = pictureOfTheScreen();
        std::uint64_t now = 1469598103934665603U;
        for (int y = place.top + 10; y < place.bottom - 10; y += 3) {
            for (int x = place.left + 10; x < place.right - 10; x += 3) {
                now = (now ^ pixelOf(screen, x, y)) * 1099511628211U;
            }
        }
        changes += last != 0 && now != last ? 1 : 0;
        last = now;
    }
    return changes;
}
std::uint64_t cyclesOf(DWORD process) {
    const Handle opened(OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, process));
    ULONG64 cycles = 0;
    QueryProcessCycleTime(opened.get(), &cycles);
    return cycles;
}

void looksWhetherItPlays(const Journey& journey) {
    journey.saveInto(journey.saved);
    const DWORD process = processOfTheApp();
    for (int i = 0; i < 10; ++i) {
        record(journey, 4);
        HWND const pin = pinLast(journey);
        const Point middle = middleOf(placeOf(pin));
        const auto top = [&] {
            wchar_t kind[64]{};
            GetClassNameW(WindowFromPoint({middle.x, middle.y}), kind, 64);
            return std::wstring(kind);
        };
        BOOL moves = TRUE;
        SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &moves, 0);
        say("        %d: Windows' movement is %s, and on top is %ls\n", i + 1, moves ? "on" : "off", top().c_str());
        if (!moves) {
            clickAt(middle);
        }
        glideTo({1500, 900});
        say("           after the click %zu changes in 5 s, on top is %ls\n", picturesIn(pin, 5), top().c_str());
        rest();
        const double ms = loadOf(process).processorMs;
        const std::uint64_t cycles = cyclesOf(process);
        sleepFor(30000);
        say("           once the card has gone, in 30 s: %.0f ms, %.1f million cycles\n", loadOf(process).processorMs - ms, static_cast<double>(cyclesOf(process) - cycles) / 1e6);
        const std::size_t changes = picturesIn(pin, 5);
        say("           and then %zu changes in 5 s, on top is %ls\n", changes, top().c_str());
        expect(changes > 5, "it plays");
        unpin(pin);
        sleepFor(1000);
    }
}

void keep(const Journey& journey, const std::wstring& name, const Rect&) {
    (void)snip::files::writeNew((journey.results / (name + L".png")).wstring(), snip::files::toPng(pictureOfTheScreen()));
}
// A newer version is installed while the older one runs and its GIF editor has a change that isn't saved.
std::wstring framesIn(const Journey& journey, HWND editor) {
    for (int i = 0; i < 40; ++i) {
        for (const auto& part : journey.reader.all(editor, UIA_TextControlTypeId, L"Frame ")) {
            if (part.name.find(L" of ") != std::wstring::npos) {
                return part.name;
            }
        }
        sleepFor(250);
    }
    return L"no frames";
}
void whatIsThere(const Journey& journey, const char* when) {
    say("        %s: %d processes, the program has %llu bytes\n", when, processesLike(journey.program()), static_cast<unsigned long long>(fs::file_size(journey.program())));
    for (const auto& folder : {journey.saved, fs::path(environment(L"LOCALAPPDATA")) / L"Snipping"}) {
        std::error_code none;
        for (const auto& each : fs::recursive_directory_iterator(folder, none)) {
            if (each.is_regular_file()) {
                say("          %ls, %llu bytes\n", each.path().lexically_relative(folder).c_str(), static_cast<unsigned long long>(each.file_size()));
            }
        }
    }
}
void updatesWhileEditing(const Journey& journey) {
    const Rect all{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    journey.saveInto(journey.saved);
    record(journey, 4);
    journey.click(card(journey), L"Edit");
    const WithoutPaper withoutPaper;
    HWND const editor = journey.window(L"SnippingControls", "the GIF editor doesn't come", 20000);
    sleepFor(2500);
    say("        the editor says %ls\n", framesIn(journey, editor).c_str());
    journey.click(editor, L"Delete frame");
    sleepFor(1000);
    const std::wstring edited = framesIn(journey, editor);
    say("        after Delete frame it says %ls\n", edited.c_str());
    whatIsThere(journey, "before");
    std::wstring line = L"msiexec.exe /i \"" + environment(L"NEWER_SETUP") + L"\" /qn /l*v \"" + (journey.results / L"update.log").wstring() + L"\"";
    STARTUPINFOW start{.cb = sizeof start};
    PROCESS_INFORMATION made{};
    if (!CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &start, &made)) {
        throw Missing("setup doesn't start");
    }
    const Handle setup(made.hProcess);
    CloseHandle(made.hThread);
    const ULONGLONG began = GetTickCount64();
    const bool isAsked = waitUntil([&] { return !journey.reader.all(editor, UIA_ButtonControlTypeId, L"Don't save").empty(); }, 60000);
    say("        after %llu ms the editor asks: %d\n", GetTickCount64() - began, isAsked);
    keep(journey, L"update asks", all);
    expect(isAsked, "the editor asks before it goes");
    if (isAsked) {
        sleepFor(1000);
        // The bar has a Save too, below the question.
        const auto saves = journey.reader.all(editor, UIA_ButtonControlTypeId, L"Save");
        const auto no = journey.reader.find(editor, UIA_ButtonControlTypeId, L"Don't save");
        for (const auto& each : saves) {
            say("          \"%ls\" at %d, %d\n", each.name.c_str(), each.place.left, each.place.top);
            if (no && std::abs(each.place.top - no->place.top) < 5) {
                clickAt(middleOf(each.place));
                break;
            }
        }
    }
    expect(waitUntil([&] { return WaitForSingleObject(setup.get(), 0) == WAIT_OBJECT_0; }, 180000), "setup ends");
    DWORD code = 0;
    GetExitCodeProcess(setup.get(), &code);
    say("        setup ended with %lu after %llu ms\n", code, GetTickCount64() - began);
    expect(code == 0, "and it worked");
    expect(waitUntil([] { return Link::find(Role::App) != nullptr; }, 30000), "the new version runs");
    sleepFor(4000);
    keep(journey, L"update after", all);
    whatIsThere(journey, "after");
    // The new version goes on with what the old one has left.
    tapWith({VK_LWIN, VK_LSHIFT}, 'D');
    HWND const pin = journey.window(L"SnippingPin", "the GIF from before doesn't come as a pin");
    sleepFor(1500);
    glideTo(middleOf(placeOf(pin)));
    sendMouse(MOUSEEVENTF_RIGHTDOWN);
    sendMouse(MOUSEEVENTF_RIGHTUP);
    clickAt(middleOf(lineIn(journey, L"Edit").place));
    HWND const next = journey.window(L"SnippingControls", "the GIF editor of the new version doesn't come", 20000);
    sleepFor(2500);
    const std::wstring now = framesIn(journey, next);
    say("        the editor of the new version says %ls\n", now.c_str());
    expect(now == edited, "it has the frames that were saved while setup waited");
    journey.click(next, L"Delete frame");
    sleepFor(500);
    journey.click(next, L"Save");
    sleepFor(3000);
    keep(journey, L"update edited", all);
    close(next);
    expect(gifsIn(journey.saved) == 1, "and saves over the same file");
    whatIsThere(journey, "at the end");
}

void restsWhenNothingHappens(const Journey& journey) {
    rest();
    expect(waitUntil([&] { return processesLike(journey.program()) == 1; }, 10000), "only the program itself is left, and no window's process");
    const DWORD process = processOfTheApp();
    const Load before = loadOf(process);
    constexpr int Seconds = 60;
    sleepFor(Seconds * 1000);
    const double took = loadOf(process).processorMs - before.processorMs;
    say("        in %d s in which nothing happened it worked for %.0f ms\n", Seconds, took);
    expect(took < 60, "it rests when nothing happens");
    // And is there at once after that.
    const Rect area = nextArea();
    const std::size_t files = journey.filesIn(journey.saved).size();
    journey.take(area);
    expect(journey.waitForFiles(files + 1, journey.saved) == files + 1, "the first snip after a rest is saved");
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (environment(L"SNIP_STEPS") == L"update") {
        return play(argc, argv, {{"A newer version comes while a GIF is edited", updatesWhileEditing}}, 0);
    }
    if (environment(L"SNIP_STEPS") == L"gifs") {
        return play(argc, argv, {{"GIFs, and edits of them", letsGoOfGifs}}, 0);
    }
    if (environment(L"SNIP_STEPS") == L"plays") {
        return play(argc, argv, {{"Whether a pinned GIF plays", looksWhetherItPlays}}, 0);
    }
    return play(argc, argv,
                {{"Many rounds", holdsOnToNothing},
                 {"GIFs, and edits of them", letsGoOfGifs},
                 {"A GIF that plays for long", playsForLong},
                 {"Nothing at all", restsWhenNothingHappens}},
                static_cast<std::size_t>(Rounds) * SnipsInARow);
}

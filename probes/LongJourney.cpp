// Many hours of use in a quarter of an hour: hundreds of snips, pins, drawings, settings, GIFs and edits of
// them. After each round it counts what the program holds on to, which may not grow. And when nothing
// happens, it may not do anything. Real keys and a real mouse, so only on a machine on which nobody works.
//
//   LongJourney <folder for the results> <Snipping.exe>

#include "Journey.h"
#include "win/Handle.h"

#include <psapi.h>
#include <tlhelp32.h>
#include <winternl.h>

#include <map>
#include <set>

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

// ---- Which handles they are. Windows has no documented way to ask, and this is only for looking.

struct HandleOf {
    HANDLE handle;
    ULONG_PTR count;
    ULONG_PTR pointers;
    ULONG access;
    ULONG type;
    ULONG attributes;
    ULONG reserved;
};
struct HandlesOf {
    ULONG_PTR count;
    ULONG_PTR reserved;
    HandleOf handles[1];
};

std::wstring wordsOf(HANDLE handle, int what) {
    alignas(16) BYTE room[2048]{};
    ULONG size = 0;
    if (NtQueryObject(handle, static_cast<OBJECT_INFORMATION_CLASS>(what), room, sizeof room, &size) != 0) {
        return L"";
    }
    const auto* const name = reinterpret_cast<const UNICODE_STRING*>(room);
    return name->Buffer ? std::wstring(name->Buffer, name->Length / sizeof(wchar_t)) : L"";
}

using Kinds = std::map<std::wstring, int>;
Kinds kindsOf(DWORD process, bool withNames = false) {
    const Handle opened(OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_DUP_HANDLE, FALSE, process));
    std::vector<BYTE> room(1 << 20);
    ULONG size = 0;
    constexpr int ProcessHandleInformation = 51;
    Kinds kinds;
    if (!opened || NtQueryInformationProcess(opened.get(), static_cast<PROCESSINFOCLASS>(ProcessHandleInformation), room.data(), static_cast<ULONG>(room.size()), &size) != 0) {
        return kinds;
    }
    const auto* const all = reinterpret_cast<const HandlesOf*>(room.data());
    std::map<ULONG, std::wstring> types;
    for (ULONG_PTR i = 0; i < all->count; ++i) {
        const HandleOf& each = all->handles[i];
        HANDLE copy = nullptr;
        std::wstring& type = types[each.type];
        const bool isNeeded = type.empty() || withNames;
        if (isNeeded && DuplicateHandle(opened.get(), each.handle, GetCurrentProcess(), &copy, 0, FALSE, DUPLICATE_SAME_ACCESS)) {
            const Handle own(copy);
            if (type.empty()) {
                type = wordsOf(copy, 2);
            }
            std::wstring kind = type;
            // A pipe can keep whoever asks for its name waiting.
            if (withNames && type != L"File") {
                std::wstring name = wordsOf(copy, 1);
                if (type == L"Thread") {
                    name = std::to_wstring(GetProcessIdOfThread(copy) == process) + L" own, ended " + std::to_wstring(WaitForSingleObject(copy, 0) == WAIT_OBJECT_0);
                } else if (type == L"Process") {
                    name = L"ended " + std::to_wstring(WaitForSingleObject(copy, 0) == WAIT_OBJECT_0);
                }
                wchar_t access[16]{};
                std::swprintf(access, 16, L" %08lX ", each.access);
                kind += access + name;
            } else if (withNames) {
                wchar_t access[32]{};
                std::swprintf(access, 32, L" %08lX kind %lu", each.access, GetFileType(copy));
                kind += access;
            }
            ++kinds[kind];
        } else {
            ++kinds[type.empty() ? L"?" : type];
        }
    }
    return kinds;
}
void sayDifference(const Kinds& before, const Kinds& after) {
    std::set<std::wstring> names;
    for (const auto& [name, count] : before) {
        names.insert(name);
    }
    for (const auto& [name, count] : after) {
        names.insert(name);
    }
    for (const std::wstring& name : names) {
        const int from = before.contains(name) ? before.at(name) : 0;
        const int to = after.contains(name) ? after.at(name) : 0;
        if (from != to) {
            say("            %+4d  %ls (%d)\n", to - from, name.c_str(), to);
        }
    }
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
void record(const Journey& journey, int seconds) {
    const std::size_t before = gifsIn(journey.saved);
    const Rect area{300, 250, 780, 560};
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

const int Rounds = environment(L"SNIP_ROUNDS").empty() ? 7 : std::stoi(environment(L"SNIP_ROUNDS"));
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
    Kinds early2;
    Kinds names2;
    Kinds last;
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
        const Kinds now = kindsOf(process);
        if (round == 2) {
            early2 = now;
            names2 = kindsOf(process, true);
        } else if (round > 2) {
            sayDifference(last, now);
        }
        last = now;
    }
    expect(processOfTheApp() == process, "it is the same program as in the beginning, so it hasn't crashed or started again");
    // In the first two rounds Windows loads all that is needed. After them it should stay about as it is.
    const Load& early = loads[1];
    const Load& late = loads.back();
    say("        since round 2, by kind\n");
    sayDifference(early2, last);
    say("        and with their names\n");
    sayDifference(names2, kindsOf(process, true));
    const auto grownBy = [](DWORD from, DWORD to) { return static_cast<int>(to) - static_cast<int>(from); };
    say("        in %d rounds: %+.1f MB, %+d handles, %+d GDI, %+d USER, %+d threads\n", Rounds - 2, late.megabytes - early.megabytes,
        grownBy(early.handles, late.handles), grownBy(early.gdi, late.gdi), grownBy(early.user, late.user), late.threads - early.threads);
    expect(late.megabytes - early.megabytes < 5, "it takes no more memory");
    expect(grownBy(early.handles, late.handles) < 6, "and holds no more handles");
    expect(grownBy(early.gdi, late.gdi) < 5 && grownBy(early.user, late.user) < 5, "nor GDI or USER objects");
    expect(late.threads - early.threads < 4, "nor threads");
}

// The recorded pictures of a GIF stay on the disk, so that it can be edited again. For that the program keeps
// their files open, and that is all it may hold on to.
void keepsWhatAGifNeeds(const Journey& journey) {
    const DWORD process = processOfTheApp();
    constexpr int Gifs = 5;
    std::vector<Load> loads;
    for (int i = 0; i <= Gifs; ++i) {  // Windows loads what the first one needs
        journey.saveInto(journey.saved);
        record(journey, 4);
        editLast(journey);
        HWND const pin = pinLast(journey);
        sleepFor(3000);
        unpin(pin);
        rest();
        loads.push_back(loadOf(process));
        sayLoad(("after GIF " + std::to_string(i + 1)).c_str(), loads.back());
    }
    const auto each = [&](DWORD Load::* what) { return (static_cast<double>(loads.back().*what) - static_cast<double>(loads.front().*what)) / Gifs; };
    const double megabytes = (loads.back().megabytes - loads.front().megabytes) / Gifs;
    say("        for each GIF: %+.2f MB, %+.1f handles, %+.1f GDI, %+.1f USER\n", megabytes, each(&Load::handles), each(&Load::gdi), each(&Load::user));
    expect(megabytes < 3 && each(&Load::handles) <= 6, "a GIF that can be edited again takes little");
    expect(each(&Load::gdi) < 1 && each(&Load::user) < 1, "and no GDI or USER objects");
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

// ---- One thing many times, and what is left of it

void findsWhatStays(const Journey& journey) {
    const DWORD process = processOfTheApp();
    const auto many = [&](const char* what, int times, const std::function<void()>& act) {
        try {
            for (int i = 0; i < 4; ++i) {
                act();
            }
            rest();
            const Load before = loadOf(process);
            const Kinds kinds = kindsOf(process);
            const Kinds names = kindsOf(process, true);
            for (int i = 0; i < times; ++i) {
                act();
            }
            rest();
            const Load after = loadOf(process);
            say("    %s, %d times: %+.1f MB, %+d handles, %+d threads\n", what, times, after.megabytes - before.megabytes, static_cast<int>(after.handles) - static_cast<int>(before.handles),
                after.threads - before.threads);
            sayDifference(kinds, kindsOf(process));
            say("          with their names\n");
            sayDifference(names, kindsOf(process, true));
        } catch (const std::exception& error) {
            expect(false, error.what());
            tap(VK_ESCAPE, 2);
        }
    };
    saveInto(journey, journey.saved);
    many("nothing", 1, [] { sleepFor(3000); });
    many("a snip into the folder", 60, [&] { journey.take(nextArea(), 100); });
    many("a snip with its card until it goes", 8, [&] { journey.take(nextArea()); rest(); });
    many("a snip, pinned and closed", 12, [&] { journey.take(nextArea()); unpin(pinLast(journey)); });
    many("a snip, drawn on", 12, [&] { journey.take(nextArea()); drawOnLast(journey); });
    many("the settings", 12, [&] { lookAtSettings(journey); });
    many("a GIF", 12, [&] { record(journey, 1); });
    many("a GIF, edited", 12, [&] { record(journey, 1); editLast(journey); });
    many("a GIF, pinned and closed", 12, [&] { record(journey, 1); HWND const pin = pinLast(journey); sleepFor(1500); unpin(pin); });
    many("stop saving, a snip, and into the folder again", 12, [&] {
        journey.take(nextArea());
        journey.click(card(journey), L"Stop saving");
        sleepFor(500);
        journey.take(nextArea());
        saveInto(journey, journey.saved);
    });
}

// ---- Edit, again and again

BOOL CALLBACK sayWindow(HWND window, LPARAM data) {
    DWORD process = 0;
    GetWindowThreadProcessId(window, &process);
    if (process == static_cast<DWORD>(data)) {
        wchar_t kind[128]{};
        wchar_t title[128]{};
        GetClassNameW(window, kind, 128);
        InternalGetWindowText(window, title, 128);
        const Rect place = placeOf(window);
        say("            %ls \"%ls\" %s, %s, %d, %d to %d, %d\n", kind, title, IsWindowVisible(window) ? "shows" : "hidden", IsHungAppWindow(window) ? "hangs" : "answers", place.left, place.top,
            place.right, place.bottom);
    }
    return TRUE;
}
void sayAllOfOurs(const Journey& journey) {
    const Handle all(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    PROCESSENTRY32W process{};
    process.dwSize = sizeof process;
    for (BOOL more = Process32FirstW(all.get(), &process); more; more = Process32NextW(all.get(), &process)) {
        if (journey.program().filename() == process.szExeFile) {
            const Load load = loadOf(process.th32ProcessID);
            say("        %ls %lu, from %lu: %d threads, %.0f ms of work, %.1f MB\n", process.szExeFile, process.th32ProcessID, process.th32ParentProcessID, load.threads, load.processorMs, load.megabytes);
            EnumWindows(sayWindow, static_cast<LPARAM>(process.th32ProcessID));
            for (HWND window = nullptr; (window = FindWindowExW(HWND_MESSAGE, window, nullptr, nullptr)) != nullptr;) {
                sayWindow(window, static_cast<LPARAM>(process.th32ProcessID));
            }
        }
    }
}

void opensTheEditorEachTime(const Journey& journey) {
    saveInto(journey, journey.saved);
    record(journey, 12);
    const WithoutPaper withoutPaper;  // it would come back above the card and take the clicks
    const int times = 120;
    std::vector<ULONGLONG> soon;
    int missing = 0;
    unsigned chance = 12345;
    for (int i = 0; i < times; ++i) {
        chance = chance * 1103515245 + 12345;
        const int wait = static_cast<int>(chance >> 16) % 4 == 0 ? 0 : static_cast<int>(chance >> 16) % 1500;
        const bool isFromRecent = i % 3 == 2;
        try {
            if (isFromRecent) {
                glideTo({10, 10});
                waitUntil([] { return seenWindow(L"SnippingPreview") == nullptr; }, 30000);
                tapWith({VK_LWIN, VK_LSHIFT}, 'S');
                (void)journey.window(L"SnippingView", "the view doesn't come");
                const auto button = onTheToolbar(journey, L"Full screen snip");
                if (!button) {
                    throw Missing("the toolbar isn't there");
                }
                glideTo(middleOf(button->place));
                sendMouse(MOUSEEVENTF_RIGHTDOWN);
                sendMouse(MOUSEEVENTF_RIGHTUP);
                glideTo(middleOf(lineIn(journey, L"Recent snips").place));
                clickAt(middleOf(lineIn(journey, L"GIF, ").place));
            }
            const std::size_t before = gifsIn(journey.saved);
            waitUntil([] { return seenWindow(L"SnippingPreview") != nullptr; }, 5000);
            const ULONGLONG there = GetTickCount64();
            const auto edit = journey.reader.find(card(journey), UIA_ButtonControlTypeId, L"Edit");
            if (!edit) {
                throw Missing("the card has no Edit");
            }
            glideTo(middleOf(edit->place), 60);
            press();
            const ULONGLONG clicked = GetTickCount64();
            letGo();
            if (isFromRecent) {
                soon.push_back(clicked - there);
            }
            if (!waitUntil([] { return seenWindow(L"SnippingControls") != nullptr; }, 15000)) {
                ++missing;
                say("      %d%s, %d ms after closing: the editor doesn't open\n", i, isFromRecent ? " from the recent ones" : "", wait);
                const Point now = pointerNow();
                say("        the pointer is at %d, %d, and in front is \"%ls\"\n", now.x, now.y, [] { static wchar_t kind[128]; GetClassNameW(GetForegroundWindow(), kind, 128); return kind; }());
                sayAllOfOurs(journey);
                (void)snip::files::writeNew((journey.results / (L"missing " + std::to_wstring(i) + L".png")).wstring(), snip::files::toPng(pictureOfTheScreen()));
                // Does the next click do it?
                if (seenWindow(L"SnippingPreview")) {
                    journey.click(card(journey), L"Edit");
                    say("        a second click: %s\n", waitUntil([] { return seenWindow(L"SnippingControls") != nullptr; }, 15000) ? "it opens" : "it doesn't open either");
                }
                if (!seenWindow(L"SnippingControls")) {
                    record(journey, 12);
                    continue;
                }
            }
            HWND const window = seenWindow(L"SnippingControls");
            const ULONGLONG took = GetTickCount64() - clicked;
            if (!waitUntil([&] { return journey.reader.find(window, UIA_TextControlTypeId, L"Frame ", false, 200).has_value(); }, 10000)) {
                say("      %d: it opens and shows no frames\n", i);
                sayAllOfOurs(journey);
            }
            sleepFor(300);
            tap(VK_DELETE);
            tapWith({VK_LCONTROL}, 'S');
            sleepFor(i % 2 == 0 ? 1500 : 300);
            tapWith({VK_LMENU}, VK_F4);
            if (!waitUntil([&] { return !IsWindow(window) || !IsWindowVisible(window); }, 10000)) {
                say("      %d: it doesn't close\n", i);
                sayAllOfOurs(journey);
            }
            if (i % 20 == 0) {
                say("      %d: open after %llu ms, %zu GIFs\n", i, took, before);
            }
            sleepFor(wait);
        } catch (const std::exception& error) {
            say("      %d: %s\n", i, error.what());
            sayAllOfOurs(journey);
            tap(VK_ESCAPE, 2);
            if (HWND const window = seenWindow(L"SnippingControls")) {
                PostMessageW(window, WM_CLOSE, 0, 0);
                sleepFor(2000);
            }
            record(journey, 12);
        }
    }
    std::ranges::sort(soon);
    if (!soon.empty()) {
        say("        from the recent ones the click came %llu to %llu ms after the card, mostly %llu\n", soon.front(), soon.back(), soon[soon.size() / 2]);
    }
    say("        %d of %d times the editor didn't open\n", missing, times);
    expect(missing == 0, "Edit opens the editor each time");
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (environment(L"SNIP_STEPS") == L"stays") {
        return play(argc, argv, {{"What stays", findsWhatStays}}, 0);
    }
    if (environment(L"SNIP_STEPS") == L"edit") {
        return play(argc, argv, {{"Edit again and again", opensTheEditorEachTime}}, 0);
    }
    return play(argc, argv,
                {{"Many rounds", holdsOnToNothing},
                 {"GIFs, and edits of them", keepsWhatAGifNeeds},
                 {"A GIF that plays for long", playsForLong},
                 {"Nothing at all", restsWhenNothingHappens}},
                static_cast<std::size_t>(Rounds) * SnipsInARow);
}

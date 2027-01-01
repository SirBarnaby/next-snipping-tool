// The installed program on the PC of somebody who has agreed to it, used as a person would: with real shortcuts, a
// mouse, Paint and File Explorer.
//
//   LiveJourney <folder> --owner-agreed [--rehearse | <number of a part>...]
//
// It starts only if nobody has touched the PC for five minutes, and stops at once when somebody does. A second
// process does the work. This one watches for people meanwhile, and afterwards puts back what was there: the
// settings, the program's own files, the clipboard, the window in front and the pointer. For that it ends the
// program once and starts it again. Everything on the screen is hidden behind a sheet of paper, and only that sheet
// is snipped.
//
// With --rehearse nothing is pressed or shown. It only takes everything away and puts it back.
//
// It ends with 0, with the number of checks that failed, or with 100 if somebody came.

#include "Journey.h"
#include "SnipSpeed.h"

#include "core/Settings.h"
#include "win/Handle.h"
#include "win/Registry.h"

#include <endpointvolume.h>
#include <knownfolders.h>
#include <mmdeviceapi.h>
#include <shlobj.h>
#include <wincodec.h>
#include <wtsapi32.h>

#include <array>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

using namespace probe;

namespace {

constexpr int SomebodyCame = 100;
constexpr DWORD LongEnoughMs = 300'000;
constexpr wchar_t OurSettings[] = L"Software\\Snipping";
constexpr wchar_t KeptSettings[] = L"Software\\SnippingLiveKept";

std::wstring lastPart(const fs::path& path) { return path.filename().wstring(); }

HWND windowsOwnTool() {
    HWND const window = FindWindowW(L"Windows.UI.Core.CoreWindow", L"Screen Snipping");
    DWORD cloaked = 1;
    return window && SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof cloaked)) && cloaked == 0 ? window : nullptr;
}

// ---- What a person does

// Keys go to the window in front. No key may ever reach a window of whoever owns the PC.
void requireInFront(HWND window, const char* what) {
    if (!waitUntil([&] { return GetForegroundWindow() == window; }, 8000)) {
        std::array<wchar_t, 100> kind{};
        GetClassNameW(GetForegroundWindow(), kind.data(), static_cast<int>(kind.size()));
        say("        a window of the kind %ls is in front\n", kind.data());
        throw Missing(what);
    }
}
// A click gives a window the keyboard, whatever was in front before.
void goToThePaper() {
    clickAt({60, 300});
    requireInFront(FindWindowW(L"ProbePaper", L"Paper"), "the paper isn't in front, so no key is pressed");
}

std::wstring wordsOnTheCard(const Journey& journey, HWND card) {
    std::wstring words;
    for (const CONTROLTYPEID kind : {UIA_TextControlTypeId, UIA_ButtonControlTypeId}) {
        for (const auto& part : journey.reader.all(card, kind)) {
            words += (words.empty() ? L"" : L" | ") + part.name;
        }
    }
    return words;
}
HWND cardOf(const Journey& journey) { return journey.window(L"SnippingPreview", "the preview doesn't come"); }

// A part of the screen as a file, for the report. Only for places where nothing but the paper and our test lies.
void keepPicture(const Journey& journey, const wchar_t* name, const Rect& place) {
    const Image screen = pictureOfTheScreen();
    const Rect part = place.intersected(screen.whole());
    Image cut(static_cast<std::uint32_t>(part.width()), static_cast<std::uint32_t>(part.height()));
    for (int y = 0; y < part.height(); ++y) {
        std::memcpy(cut.row(static_cast<std::uint32_t>(y)).data(),
                    screen.row(static_cast<std::uint32_t>(part.top + y)).data() + static_cast<std::size_t>(part.left) * 4,
                    static_cast<std::size_t>(part.width()) * 4);
    }
    (void)snip::files::writeNew((journey.results / name).wstring(), snip::files::toPng(cut));
}

// A window of ours as it draws itself. Those that are kept out of every picture of the screen can only be had like this.
void keepWindow(const Journey& journey, const wchar_t* name, HWND window, bool isDrawnByWindows) {
    const Rect place = placeOf(window);
    Image image(static_cast<std::uint32_t>(place.width()), static_cast<std::uint32_t>(place.height()));
    BITMAPINFO info{};
    info.bmiHeader = {sizeof(BITMAPINFOHEADER), place.width(), -place.height(), 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    void* bits = nullptr;
    HDC const memory = CreateCompatibleDC(nullptr);
    HBITMAP const bitmap = CreateDIBSection(memory, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    HGDIOBJ const before = SelectObject(memory, bitmap);
    if (isDrawnByWindows) {
        PrintWindow(window, memory, PW_RENDERFULLCONTENT);
    } else {
        HDC const device = GetDC(window);
        BitBlt(memory, 0, 0, place.width(), place.height(), device, 0, 0, SRCCOPY);
        ReleaseDC(window, device);
    }
    GdiFlush();
    std::memcpy(image.pixels().data(), bits, image.pixels().size());
    for (std::size_t i = 3; i < image.pixels().size(); i += 4) {
        image.pixels()[i] = std::byte{255};
    }
    SelectObject(memory, before);
    DeleteObject(bitmap);
    DeleteDC(memory);
    (void)snip::files::writeNew((journey.results / name).wstring(), snip::files::toPng(image));
}

void opensOurs(const Journey& journey) {
    glideTo({960, 600});
    tapWith({VK_LWIN, VK_LSHIFT}, 'S');
    const bool isOurs = waitUntil([] { return seenWindow(L"SnippingView") != nullptr; }, 5000);
    expect(isOurs, "Win+Shift+S opens ours");
    sleepFor(2500);  // Windows' own can take that long
    expect(!windowsOwnTool(), "and Windows' own tool doesn't come");
    expect(onTheToolbar(journey, L"Rectangular snip").has_value(), "the toolbar is there");
    tap(VK_ESCAPE);
    expect(waitUntil([] { return !seenWindow(L"SnippingView"); }, 3000), "Esc closes it");
    sleepFor(700);
    std::vector<Speed> speeds;
    for (int i = 0; i < 12; ++i) {
        speeds.push_back(timeOne(isOurViewThere, false));
    }
    (void)tellSpeed(say, "from the key", speeds);
}

void takesOne(const Journey& journey) {
    const Rect area{300, 300, 700, 520};
    glideTo({100, 100});
    const Image screen = pictureOfTheScreen();
    journey.take(area);
    HWND const card = cardOf(journey);
    sleepFor(700);
    say("        the preview says: %ls\n", wordsOnTheCard(journey, card).c_str());
    const auto pasted = pictureOnTheClipboard();
    expect(pasted && isAsItWas(*pasted, area, screen), "the snip on the clipboard is what was on the screen, pixel by pixel");
}

// Whether a piece from the middle of the snip is somewhere in that place of the screen.
bool isShownIn(const Image& screen, const Rect& place, const Rect& area) {
    const Point from = middleOf(area);
    const auto wanted = [&](int x, int y) { return colorAt(from.x + x, from.y + y) & 0xFFFFFF; };
    for (int y = place.top; y < place.bottom - 24; ++y) {
        for (int x = place.left; x < place.right - 40; ++x) {
            if (pixelOf(screen, x, y) != wanted(0, 0)) {
                continue;
            }
            bool isSame = true;
            for (int i = 0; isSame && i < 24 * 40; ++i) {
                isSame = pixelOf(screen, x + i % 40, y + i / 40) == wanted(i % 40, i / 40);
            }
            if (isSame) {
                return true;
            }
        }
    }
    return false;
}

void pastesIntoPaint(const Journey& journey) {
    const Rect area{420, 380, 780, 600};
    journey.take(area);
    sleepFor(1000);
    std::array<wchar_t, MAX_PATH> system{};
    GetSystemDirectoryW(system.data(), MAX_PATH);
    std::wstring line = std::wstring(system.data()) + L"\\mspaint.exe";
    STARTUPINFOW how{};
    how.cb = sizeof how;
    PROCESS_INFORMATION made{};
    if (!CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &how, &made)) {
        throw Missing("Paint doesn't start");
    }
    const snip::Handle process(made.hProcess);
    const snip::Handle thread(made.hThread);
    // Without a question about saving, and without Paint remembering anything of it
    const auto endPaint = [&] {
        TerminateProcess(process.get(), 0);
        WaitForSingleObject(process.get(), 5000);
    };
    try {
        HWND const paint = journey.window(L"MSPaintApp", "Paint doesn't show", 20000);
        WaitForInputIdle(process.get(), 10000);
        ShowWindow(paint, SW_RESTORE);
        SetWindowPos(paint, HWND_TOPMOST, 250, 120, 1200, 820, SWP_SHOWWINDOW);
        sleepFor(1500);
        clickAt({250 + 600, 120 + 14});  // its title
        requireInFront(paint, "Paint doesn't get the keyboard");
        tapWith({VK_LCONTROL}, 'V');
        sleepFor(1500);
        const Rect place = placeOf(paint);
        expect(isShownIn(pictureOfTheScreen(), place, area), "Ctrl+V in Paint shows the snip");
        keepPicture(journey, L"pasted into Paint.png", place);
    } catch (...) {
        endPaint();
        throw;
    }
    endPaint();
    sleepFor(500);
}

void pastesAsAFile(const Journey& journey) {
    const Rect area{1200, 250, 1600, 500};
    journey.take(area);
    sleepFor(1000);
    ShellExecuteW(nullptr, L"open", journey.elsewhere.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    HWND const explorer = journey.window(L"CabinetWClass", "File Explorer doesn't open", 20000);
    // Where it opens by itself. It remembers its last place and size, and those are its owner's.
    SetWindowPos(explorer, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    sleepFor(1500);
    const Rect inside = placeOf(explorer);
    clickAt({inside.left + inside.width() * 2 / 3, inside.top + inside.height() * 3 / 4});
    requireInFront(explorer, "File Explorer doesn't get the keyboard");
    tapWith({VK_LCONTROL}, 'V');
    if (expect(journey.waitForFiles(1, journey.elsewhere, 8000) == 1, "Ctrl+V in File Explorer makes a file of the snip")) {
        const auto file = journey.filesIn(journey.elsewhere).front();
        const auto picture = journey.pictureIn(file);
        expect(picture && isCutFrom(*picture, area), "with the right picture in it");
        say("        it is called \"%ls\"\n", lastPart(file).c_str());
    }
    PostMessageW(explorer, WM_CLOSE, 0, 0);
    sleepFor(1000);
}

void savesASeries(const Journey& journey) {
    journey.saveInto(journey.saved);
    std::vector<Rect> areas;
    for (int i = 0; i < 12; ++i) {
        areas.push_back({200 + 60 * i, 200 + 20 * i, 440 + 60 * i, 350 + 22 * i});
    }
    const Time began = snip::now();
    for (const Rect& area : areas) {
        journey.take(area, 60);
    }
    say("        12 snips in %.1f s\n", std::chrono::duration<double>(snip::now() - began).count());
    const std::size_t count = journey.waitForFiles(areas.size(), journey.saved);
    if (expect(count == areas.size(), "each of 12 quick snips is in the folder")) {
        const auto files = journey.filesIn(journey.saved);
        bool isInOrder = true;
        for (std::size_t i = 0; i < files.size(); ++i) {
            const auto picture = journey.pictureIn(files[i]);
            isInOrder = isInOrder && picture && isCutFrom(*picture, areas[i]);
        }
        expect(isInOrder, "in the order in which they were taken, pixel by pixel");
    }
    HWND const card = cardOf(journey);
    say("        the preview says: %ls\n", wordsOnTheCard(journey, card).c_str());
    journey.click(card, L"Stop saving");
    sleepFor(700);
    say("        and then: %ls\n", wordsOnTheCard(journey, card).c_str());
    journey.take({500, 500, 800, 700});
    sleepFor(2000);
    expect(journey.filesIn(journey.saved).size() == count, "one click ends the series, and the next snip isn't saved");
}

void pinsOne(const Journey& journey) {
    const Rect area{400, 350, 800, 600};
    journey.take(area);
    sleepFor(1000);
    tapWith({VK_LWIN, VK_LSHIFT}, 'D');
    HWND const pin = journey.window(L"SnippingPin", "the pin doesn't come");
    const Rect place = placeOf(pin);
    const int edge = (place.width() - area.width()) / 2;
    expect(place.left + edge == area.left && place.top + edge == area.top, "Win+Shift+D pins it exactly where it was snipped");
    const Point middle = middleOf(area);
    drag(middle, {middle.x + 260, middle.y + 110});
    const Rect moved = placeOf(pin);
    expect(moved.left == place.left + 260 && moved.top == place.top + 110, "it can be dragged");
    keepPicture(journey, L"a pin on the screen.png", {300, 250, 1300, 850});
    glideTo({moved.left + 30, moved.top + 30});
    INPUT wheel{};
    wheel.type = INPUT_MOUSE;
    wheel.mi.dwFlags = MOUSEEVENTF_WHEEL;
    wheel.mi.mouseData = WHEEL_DELTA;
    for (int i = 0; i < 3; ++i) {
        SendInput(1, &wheel, sizeof wheel);
        sleepFor(150);
    }
    sleepFor(500);
    expect(placeOf(pin).width() > moved.width(), "the wheel makes it larger");
    for (int i = 0; i < 2; ++i) {
        sendMouse(MOUSEEVENTF_LEFTDOWN);
        sendMouse(MOUSEEVENTF_LEFTUP);
        sleepFor(60);
    }
    expect(waitUntil([] { return !seenWindow(L"SnippingPin"); }, 3000), "a double click closes it");
}

struct GifFacts {
    UINT frames = 0;
    UINT width = 0;
    UINT height = 0;
};
GifFacts readGif(const fs::path& file) {
    GifFacts facts;
    snip::ComPtr<IWICImagingFactory> factory;
    snip::ComPtr<IWICBitmapDecoder> decoder;
    snip::ComPtr<IWICBitmapFrameDecode> first;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) &&
        SUCCEEDED(factory->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder)) &&
        SUCCEEDED(decoder->GetFrameCount(&facts.frames)) && SUCCEEDED(decoder->GetFrame(0, &first))) {
        first->GetSize(&facts.width, &facts.height);
    }
    return facts;
}

void recordsAGif(const Journey& journey) {
    journey.saveInto(journey.saved);
    const Rect area{500, 300, 980, 620};
    tapWith({VK_LWIN, VK_LSHIFT}, 'G');
    (void)journey.window(L"SnippingView", "Win+Shift+G doesn't open the view");
    drag({area.left, area.top}, {area.right, area.bottom});
    (void)journey.window(L"SnipRecordingBar", "the recording doesn't start");
    say("        the recording runs\n");
    {
        // Of one color, since a second sheet of the paper couldn't be told from the one below it.
        HWND const card = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"This moves",
                                          WS_POPUP | WS_VISIBLE | WS_BORDER | SS_CENTER | SS_CENTERIMAGE, 520, 380, 160, 120, nullptr, nullptr,
                                          GetModuleHandleW(nullptr), nullptr);
        UpdateWindow(card);
        for (int i = 0; i < 120; ++i) {
            SetWindowPos(card, nullptr, 520 + 2 * i, 380 + (i % 40 < 20 ? i % 20 : 20 - i % 20), 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            sleepFor(25);
        }
        DestroyWindow(card);
    }
    HWND const bar = seenWindow(L"SnipRecordingBar");
    if (expect(bar != nullptr, "its bar is there")) {
        std::wstring names;
        for (const auto& button : journey.reader.all(bar, UIA_ButtonControlTypeId)) {
            names += (names.empty() ? L"" : L" | ") + button.name;
        }
        say("        on its bar, %d x %d: %ls\n", placeOf(bar).width(), placeOf(bar).height(), names.c_str());
        keepWindow(journey, L"the recording bar.png", bar, false);
    }
    tapWith({VK_LWIN, VK_LSHIFT}, 'G');
    expect(waitUntil([] { return !seenWindow(L"SnipRecordingBar"); }, 5000), "Win+Shift+G stops it");
    fs::path gif;
    waitUntil([&] {
        std::error_code none;
        for (const auto& each : fs::directory_iterator(journey.saved, none)) {
            gif = each.path().extension() == L".gif" ? each.path() : gif;
        }
        return !gif.empty();
    }, 20000);
    if (expect(!gif.empty(), "the GIF is in the folder")) {
        sleepFor(500);
        const GifFacts facts = readGif(gif);
        std::error_code none;
        say("        \"%ls\": %u frames, %u x %u, %.0f KB\n", lastPart(gif).c_str(), facts.frames, facts.width, facts.height,
            static_cast<double>(fs::file_size(gif, none)) / 1024);
        expect(facts.frames >= 20 && facts.width == 480 && facts.height == 320, "with all of the area and many frames");
    }
    HWND const card = cardOf(journey);
    sleepFor(700);
    say("        the preview says: %ls\n", wordsOnTheCard(journey, card).c_str());
    journey.click(card, L"Edit");
    HWND const editor = journey.window(L"SnippingControls", "the editor doesn't open", 20000);
    sleepFor(2000);
    expect(!journey.reader.all(editor, UIA_ButtonControlTypeId).empty(), "Edit opens it in the editor");
    keepWindow(journey, L"the editor.png", editor, true);
    PostMessageW(editor, WM_CLOSE, 0, 0);
    expect(waitUntil([] { return !seenWindow(L"SnippingControls"); }, 8000), "which closes again");
}

// Where a window is with each picture of the screen, from its left, until it rests.
struct Way {
    std::vector<int> places;
    double longest = 0;  // between two that differ, in ms
    double lasts = 0;
};
Way watch(HWND window, int ms) {
    Way way;
    const Time begin = snip::now();
    Time last = begin;
    while (snip::now() - begin < std::chrono::milliseconds(ms)) {
        DwmFlush();
        const int left = placeOf(window).left;
        if (way.places.empty() || left != way.places.back()) {
            const Time time = snip::now();
            if (!way.places.empty()) {
                way.longest = std::max(way.longest, std::chrono::duration<double, std::milli>(time - last).count());
                way.lasts = std::chrono::duration<double, std::milli>(time - begin).count();
            }
            last = time;
            way.places.push_back(left);
        }
    }
    return way;
}
int redrawsPerSecond() {
    DEVMODEW mode{};
    mode.dmSize = sizeof mode;
    return EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &mode) ? static_cast<int>(mode.dmDisplayFrequency) : 60;
}

// It is missing from every picture of the screen, so only where its windows are can be told.
void movesTheCard(const Journey& journey) {
    BOOL isMoving = FALSE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &isMoving, 0);
    const int rate = redrawsPerSecond();
    say("        the screen shows %d pictures a second, and Windows' animations are %s\n", rate, isMoving ? "on" : "off");
    if (!isMoving) {
        return;
    }
    journey.take({300, 300, 760, 560});
    HWND const card = cardOf(journey);
    const Way comes = watch(card, 900);
    const Rect home = placeOf(card);
    say("        it comes in %zu steps from %d to %d within %.0f ms, at most %.0f ms apart\n", comes.places.size(), comes.places.front(), home.left, comes.lasts,
        comes.longest);
    // At the start each step is many pixels wide, and at the end less than one.
    expect(comes.places.size() > static_cast<std::size_t>(rate) / 10 && std::ranges::is_sorted(comes.places, std::greater{}), "the card slides in, step by step");

    const Point middle = middleOf(home);
    glideTo(middle);
    sleepFor(500);
    sendMouse(MOUSEEVENTF_LEFTDOWN);
    expect(waitUntil([] { return seenWindow(L"SnippingPicture") != nullptr; }, 500), "it gives way where it is pressed");
    sleepFor(400);
    glideTo({middle.x + 40, middle.y}, 150);
    const int pushed = placeOf(card).left;
    sendMouse(MOUSEEVENTF_LEFTUP);
    const Way returns = watch(card, 700);
    say("        pushed from %d to %d, it goes back in %zu steps within %.0f ms\n", home.left, pushed, returns.places.size(), returns.lasts);
    expect(pushed > home.left && placeOf(card).left == home.left && returns.places.size() > 3, "pushed a little it glides back");
    expect(!seenWindow(L"SnippingPicture") && !seenWindow(L"SnippingControls"), "and nothing else came of that");

    drag(middle, {middle.x + home.width() * 2 / 3, middle.y}, 200);
    expect(waitUntil([] { return !seenWindow(L"SnippingPreview"); }, 3000), "pushed far it goes");
}

// How loud it gets on the PC's usual speakers within that time, from 0 to 1. Whether they are turned down doesn't matter.
std::optional<float> loudest(int ms) {
    snip::ComPtr<IMMDeviceEnumerator> all;
    snip::ComPtr<IMMDevice> speakers;
    snip::ComPtr<IAudioMeterInformation> meter;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&all))) ||
        FAILED(all->GetDefaultAudioEndpoint(eRender, eConsole, &speakers)) ||
        FAILED(speakers->Activate(__uuidof(IAudioMeterInformation), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(meter.GetAddressOf())))) {
        return std::nullopt;
    }
    float most = 0;
    for (const Time end = snip::now() + std::chrono::milliseconds(ms); snip::now() < end; sleepFor(5)) {
        float now = 0;
        if (SUCCEEDED(meter->GetPeakValue(&now))) {
            most = std::max(most, now);
        }
    }
    return most;
}

void letTheAppPlay(bool plays) {
    snip::writeNumber(HKEY_CURRENT_USER, OurSettings, L"Sound", plays ? 1 : 0);
    sleepFor(500);  // the app hears of that by itself
}

void playsASound(const Journey& journey) {
    const auto before = loudest(1000);
    journey.take({300, 300, 760, 560});
    const auto silent = loudest(1500);
    letTheAppPlay(true);
    journey.take({320, 320, 780, 580});
    const auto loud = loudest(1500);
    letTheAppPlay(false);
    if (!before || !silent || !loud) {
        say("        there are no speakers, so nothing can be told\n");
        return;
    }
    say("        before %.3f, with the sound off %.3f, with it on %.3f\n", *before, *silent, *loud);
    if (*before > 0.001f) {
        say("        something else plays, so nothing can be told\n");
        return;
    }
    expect(*silent < 0.001f && *loud > 0.001f, "a snip plays Windows' sound, and none if that is turned off");
}

int act(const fs::path& folder, const fs::path& program, const std::set<std::size_t>& wanted) {
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) {
        return 2;
    }
    try {
        const Paper paper;
        const Journey journey(folder, program, paper);
        say("the screen has %d x %d\n", GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
        const std::vector<Step> steps{{"The shortcut", opensOurs},
                                      {"One snip", takesOne},
                                      {"Pasted as a picture", pastesIntoPaint},
                                      {"Pasted as a file", pastesAsAFile},
                                      {"A quick series into a folder", savesASeries},
                                      {"A pin", pinsOne},
                                      {"A GIF", recordsAGif},
                                      {"How the card moves", movesTheCard},
                                      {"The sound", playsASound}};
        letTheAppPlay(false);  // somebody may sleep next door
        for (std::size_t i = 0; i < steps.size(); ++i) {
            const auto& [name, step] = steps[i];
            if (!wanted.empty() && !wanted.contains(i + 1)) {
                continue;
            }
            say("%s\n", name);
            goToThePaper();  // if that fails, nothing more is done
            try {
                step(journey);
            } catch (const std::exception& error) {
                expect(false, error.what());
                goToThePaper();
                tap(VK_ESCAPE, 2);
                sleepFor(1000);
            }
        }
        expect(Link::find(Role::App) != nullptr, "The program still runs at the end");
    } catch (const std::exception& error) {
        expect(false, error.what());
    }
    say("%d failed\n", failures);
    CoUninitialize();
    return failures;
}

// ---- What was there before

// Copies of everything on the clipboard that is plain memory. Windows makes the rest from it again.
class ClipboardKept {
public:
    ClipboardKept() {
        if (!open()) {
            throw Missing("the clipboard can't be read");
        }
        for (UINT format = 0; (format = EnumClipboardFormats(format)) != 0;) {
            if (isOnlyForItsOwner(format) || format == CF_BITMAP || format == CF_PALETTE || format == CF_METAFILEPICT || format == CF_ENHMETAFILE || format == CF_OWNERDISPLAY ||
                (format >= CF_DSPTEXT && format <= CF_GDIOBJLAST)) {
                continue;
            }
            if (HANDLE const data = GetClipboardData(format)) {
                if (const auto* const bytes = static_cast<const std::byte*>(GlobalLock(data))) {
                    all_.emplace_back(format, std::vector(bytes, bytes + GlobalSize(data)));
                    GlobalUnlock(data);
                }
            }
        }
        CloseClipboard();
    }
    [[nodiscard]] std::size_t formats() const { return all_.size(); }

    [[nodiscard]] bool putBack() const {
        if (!open()) {
            return false;
        }
        EmptyClipboard();
        bool isAll = true;
        for (const auto& [format, bytes] : all_) {
            HGLOBAL const memory = GlobalAlloc(GMEM_MOVEABLE, bytes.size());
            void* const place = memory ? GlobalLock(memory) : nullptr;
            if (place) {
                std::memcpy(place, bytes.data(), bytes.size());
                GlobalUnlock(memory);
            }
            if (!place || !SetClipboardData(format, memory)) {
                GlobalFree(memory);
                isAll = false;
            }
        }
        CloseClipboard();
        return isAll;
    }

private:
    // With these a program finds its own object behind the clipboard, which is gone with the first snip.
    static bool isOnlyForItsOwner(UINT format) {
        std::array<wchar_t, 100> name{};
        GetClipboardFormatNameW(format, name.data(), static_cast<int>(name.size()));
        const std::wstring_view is(name.data());
        return is == L"DataObject" || is == L"Ole Private Data";
    }
    static bool open() {
        return waitUntil([] { return OpenClipboard(GetConsoleWindow()) != FALSE || OpenClipboard(nullptr) != FALSE; }, 3000);
    }

    std::vector<std::pair<UINT, std::vector<std::byte>>> all_;
};

fs::path ownFolder() {
    wchar_t* path = nullptr;
    snip::require(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, &path), "the folder for programs' files");
    const fs::path folder = fs::path(path) / L"Snipping";
    CoTaskMemFree(path);
    return folder;
}

using Files = std::map<std::wstring, std::vector<std::byte>>;
Files filesOf(const fs::path& folder) {
    Files files;
    std::error_code none;
    for (const auto& each : fs::recursive_directory_iterator(folder, none)) {
        if (each.is_regular_file(none)) {
            files[each.path().wstring()] = snip::files::readWhole(each.path().wstring()).value_or(std::vector<std::byte>{});
        }
    }
    return files;
}

void copySettings(const wchar_t* from, const wchar_t* to) {
    RegDeleteTreeW(HKEY_CURRENT_USER, to);
    HKEY source = nullptr;
    HKEY target = nullptr;
    snip::requireSuccess(RegOpenKeyExW(HKEY_CURRENT_USER, from, 0, KEY_READ, &source), "the settings");
    const snip::RegistryKey keepsSource(source);
    snip::requireSuccess(RegCreateKeyExW(HKEY_CURRENT_USER, to, 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &target, nullptr), "a copy of the settings");
    const snip::RegistryKey keepsTarget(target);
    snip::requireSuccess(RegCopyTreeW(source, nullptr, target), "a copy of the settings");
}
// Every value of a key and of all below it, to compare.
std::map<std::wstring, std::vector<BYTE>> valuesOf(const std::wstring& place, const std::wstring& below = {}) {
    std::map<std::wstring, std::vector<BYTE>> values;
    HKEY opened = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, place.c_str(), 0, KEY_READ, &opened) != ERROR_SUCCESS) {
        return values;
    }
    const snip::RegistryKey key(opened);
    std::array<wchar_t, 16384> name{};
    for (DWORD i = 0;; ++i) {
        DWORD length = static_cast<DWORD>(name.size());
        DWORD size = 0;
        if (RegEnumValueW(opened, i, name.data(), &length, nullptr, nullptr, nullptr, &size) != ERROR_SUCCESS) {
            break;
        }
        std::vector<BYTE> data(size);
        length = static_cast<DWORD>(name.size());
        RegEnumValueW(opened, i, name.data(), &length, nullptr, nullptr, data.data(), &size);
        values[below + name.data()] = std::move(data);
    }
    for (DWORD i = 0;; ++i) {
        DWORD length = 256;
        if (RegEnumKeyExW(opened, i, name.data(), &length, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) {
            break;
        }
        const std::wstring inner = name.data();
        values.merge(valuesOf(place + L"\\" + inner, below + inner + L"\\"));
    }
    return values;
}

std::vector<HWND> foldersOpen() {
    std::vector<HWND> all;
    for (HWND window = nullptr; (window = FindWindowExW(nullptr, window, L"CabinetWClass", nullptr)) != nullptr;) {
        all.push_back(window);
    }
    return all;
}

void startApp(const fs::path& program, const wchar_t* words) { ShellExecuteW(nullptr, L"open", program.c_str(), words, nullptr, SW_SHOWNORMAL); }

class AsItWas {
public:
    explicit AsItWas(fs::path program) : program_(std::move(program)) {
        copySettings(OurSettings, KeptSettings);
        say("kept: %zu settings, %zu files of the program, %zu formats on the clipboard\n", settings_.size(), files_.size(), clipboard_.formats());
    }
    // Ends the program, puts everything back and starts it again. Whoever came has the pointer already.
    void putBack(bool isSomebodyThere) const {
        for (HWND const window : foldersOpen()) {
            if (std::ranges::find(folders_, window) == folders_.end()) {
                PostMessageW(window, WM_CLOSE, 0, 0);
            }
        }
        if (!isSomebodyThere) {
            SetCursorPos(pointer_.x, pointer_.y);
            SetForegroundWindow(front_);
        }
        startApp(program_, snip::EndWord);
        const bool hasEnded = waitUntil([] { return Link::find(Role::App) == nullptr; }, 30000);
        expect(hasEnded, "the program ends when it is asked to");
        if (hasEnded) {
            sleepFor(1000);
            for (const auto& [path, bytes] : filesOf(ownFolder())) {
                if (!files_.contains(path)) {
                    DeleteFileW(path.c_str());
                }
            }
            for (const auto& [path, bytes] : files_) {
                // Somebody else can have it open for a moment, such as a virus scanner.
                if (snip::files::readWhole(path) != bytes && !waitUntil([&] { return snip::files::writeNew(path, bytes) == ERROR_SUCCESS; }, 5000)) {
                    say("        %ls can't be put back\n", path.c_str());
                }
            }
            copySettings(KeptSettings, OurSettings);
        }
        expect(filesOf(ownFolder()) == files_, "the program's own files are as they were");
        expect(valuesOf(OurSettings) == settings_, "the settings are as they were");
        RegDeleteTreeW(HKEY_CURRENT_USER, KeptSettings);
        expect(clipboard_.putBack(), "the clipboard has again what was on it");
        startApp(program_, snip::QuietWord);
        expect(waitUntil([] { return Link::find(Role::App) != nullptr; }, 30000), "the program runs again");
    }

private:
    fs::path program_;
    std::map<std::wstring, std::vector<BYTE>> settings_ = valuesOf(OurSettings);
    Files files_ = filesOf(ownFolder());
    ClipboardKept clipboard_;
    std::vector<HWND> folders_ = foldersOpen();
    HWND front_ = GetForegroundWindow();
    Point pointer_ = pointerNow();
};

// ---- Watching for people

bool hasSomebodyCome = false;

// What is sent by a program is marked as that. Some programs send what a person does far away, and mark it with 100.
constexpr ULONG_PTR FromFarAway = 100;

LRESULT CALLBACK onKey(int code, WPARAM what, LPARAM data) {
    if (code == HC_ACTION) {
        const auto& key = *reinterpret_cast<const KBDLLHOOKSTRUCT*>(data);
        hasSomebodyCome = hasSomebodyCome || (key.flags & LLKHF_INJECTED) == 0 || key.dwExtraInfo == FromFarAway;
    }
    return CallNextHookEx(nullptr, code, what, data);
}
LRESULT CALLBACK onMouse(int code, WPARAM what, LPARAM data) {
    if (code == HC_ACTION) {
        const auto& mouse = *reinterpret_cast<const MSLLHOOKSTRUCT*>(data);
        hasSomebodyCome = hasSomebodyCome || (mouse.flags & LLMHF_INJECTED) == 0 || mouse.dwExtraInfo == FromFarAway;
    }
    return CallNextHookEx(nullptr, code, what, data);
}

bool isLocked() {
    WTSINFOEXW* session = nullptr;
    DWORD size = 0;
    if (!WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, WTS_CURRENT_SESSION, WTSSessionInfoEx, reinterpret_cast<LPWSTR*>(&session), &size)) {
        return true;
    }
    const bool locked = session->Data.WTSInfoExLevel1.SessionFlags != WTS_SESSIONSTATE_UNLOCK;
    WTSFreeMemory(session);
    return locked;
}
bool isQuiet() {
    LASTINPUTINFO last{sizeof last, 0};
    return GetLastInputInfo(&last) && GetTickCount() - last.dwTime >= LongEnoughMs;
}

// The other process may have ended with something held down.
void letEverythingGo() {
    if ((GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0) {
        sendMouse(MOUSEEVENTF_LEFTUP);
    }
    if ((GetAsyncKeyState(VK_LWIN) & 0x8000) != 0) {
        key(0xE8, true);  // means nothing to anyone, and keeps Start from opening
        key(0xE8, false);
    }
    for (const WORD held : std::initializer_list<WORD>{VK_LSHIFT, VK_LCONTROL, VK_LWIN}) {
        if ((GetAsyncKeyState(held) & 0x8000) != 0) {
            key(held, false);
        }
    }
    if (seenWindow(L"SnippingView") || windowsOwnTool()) {
        tap(VK_ESCAPE);
    }
}

// Does the work in a process of its own, which ends with this one. Returns what that came to.
int watchOver(const std::wstring& folder, const std::wstring& parts) {
    std::array<wchar_t, MAX_PATH> self{};
    GetModuleFileNameW(nullptr, self.data(), MAX_PATH);
    std::wstring line = L"\"" + std::wstring(self.data()) + L"\" \"" + folder + L"\" --act" + parts;
    const snip::Handle job(CreateJobObjectW(nullptr, nullptr));
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_SILENT_BREAKAWAY_OK;
    SetInformationJobObject(job.get(), JobObjectExtendedLimitInformation, &limits, sizeof limits);
    STARTUPINFOW how{};
    how.cb = sizeof how;
    PROCESS_INFORMATION made{};
    if (!CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, CREATE_SUSPENDED, nullptr, nullptr, &how, &made)) {
        throw Missing("the second process doesn't start");
    }
    const snip::Handle process(made.hProcess);
    const snip::Handle thread(made.hThread);
    AssignProcessToJobObject(job.get(), process.get());
    HHOOK const keys = SetWindowsHookExW(WH_KEYBOARD_LL, onKey, GetModuleHandleW(nullptr), 0);
    HHOOK const mouse = SetWindowsHookExW(WH_MOUSE_LL, onMouse, GetModuleHandleW(nullptr), 0);
    if (!keys || !mouse) {
        TerminateProcess(process.get(), 2);
        throw Missing("nobody would be noticed, so nothing is done");
    }
    ResumeThread(thread.get());
    HANDLE const wait = process.get();
    const Time until = snip::now() + std::chrono::minutes(8);
    DWORD result = STILL_ACTIVE;
    while (result == STILL_ACTIVE) {
        MsgWaitForMultipleObjects(1, &wait, FALSE, 100, QS_ALLINPUT);
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            DispatchMessageW(&message);
        }
        if (hasSomebodyCome || snip::now() > until || isLocked()) {
            TerminateProcess(process.get(), SomebodyCame);
            WaitForSingleObject(process.get(), 5000);
        }
        GetExitCodeProcess(process.get(), &result);
    }
    UnhookWindowsHookEx(keys);
    UnhookWindowsHookEx(mouse);
    letEverythingGo();
    for (HWND paint = nullptr; (paint = FindWindowExW(nullptr, paint, L"MSPaintApp", nullptr)) != nullptr;) {
        // Its process isn't in the job. Only one that began after us can be ours.
        DWORD id = 0;
        GetWindowThreadProcessId(paint, &id);
        const snip::Handle of(OpenProcess(PROCESS_TERMINATE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, id));
        FILETIME began{};
        FILETIME ours{};
        FILETIME none{};
        if (of && GetProcessTimes(of.get(), &began, &none, &none, &none) && GetProcessTimes(GetCurrentProcess(), &ours, &none, &none, &none) &&
            CompareFileTime(&began, &ours) > 0) {
            TerminateProcess(of.get(), 0);
        }
    }
    return static_cast<int>(result);
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const std::wstring second = argc > 2 ? argv[2] : L"";
    const bool isActing = second == L"--act";
    if (argc < 3 || (!isActing && second != L"--owner-agreed")) {
        std::fputs("LiveJourney <folder> --owner-agreed [--rehearse | <number of a part>...]\nIt presses keys and moves the mouse on this PC.\n", stderr);
        return 2;
    }
    const bool isRehearsal = argc > 3 && std::wstring_view(argv[3]) == L"--rehearse";
    const fs::path folder = fs::absolute(argv[1]);
    fs::create_directories(folder);
    const fs::path program = fs::path(snip::readWords(HKEY_CURRENT_USER, OurSettings, L"Place")) / L"Snipping.exe";
    _wfopen_s(&report, (folder / L"journey.txt").c_str(), isActing ? L"a" : L"w");
    std::wstring parts;
    std::set<std::size_t> wanted;
    for (int i = 3; i < argc && !isRehearsal; ++i) {
        parts += L" " + std::wstring(argv[i]);
        wanted.insert(std::wcstoul(argv[i], nullptr, 10));
    }
    if (isActing) {
        return act(folder, program, wanted);
    }
    if (!fs::exists(program) || !Link::find(Role::App)) {
        say("the installed program doesn't run, so there is nothing to try\n");
        return 2;
    }
    if (!isRehearsal && (isLocked() || !isQuiet())) {
        say("the PC is locked or somebody uses it\n");
        return SomebodyCame;
    }
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) {
        return 2;
    }
    int result = 0;
    try {
        const AsItWas before(program);
        std::fclose(std::exchange(report, nullptr));  // the other process goes on writing there
        if (!isRehearsal) {
            result = watchOver(folder.wstring(), parts);
        }
        _wfopen_s(&report, (folder / L"journey.txt").c_str(), L"a");
        if (result == SomebodyCame) {
            say("stopped, because somebody came or it took too long\n");
        }
        say("Afterwards\n");
        before.putBack(result == SomebodyCame);
    } catch (const std::exception& error) {
        say("%s\n", error.what());
        result = result == 0 ? 1 : result;
    }
    say("%d failed afterwards\ndone\n", failures);
    return result == 0 ? failures : result;
}

// A GIF from the first key press to the file in the folder, as a person makes it: with real keys, a
// real mouse and the real program on a real screen.
//
//   GifJourney <folder> <Snipping.exe>                 checks everything
//   GifJourney <folder> <SnippingInPictures.exe> pictures
//                                                      goes the same way and keeps a picture of the
//                                                      screen after each step, light and dark
//   GifJourney try                                     tries the checks of a GIF on made-up ones.
//                                                      Presses nothing, shows nothing, runs anywhere
//
// It presses keys and moves the mouse, so but for the last it runs only in Windows Sandbox or on a
// machine of GitHub's that is thrown away afterwards. Anywhere else it refuses to start.
//
// The folder gets journey.txt with a line for each check, and the pictures. It ends with the number of
// checks that failed. A step that fails doesn't stop the ones after it.

#include "Eyes.h"
#include "Hands.h"
#include "MovingClip.h"
#include "ShownClip.h"
#include "SnipSpeed.h"

#include "core/Blur.h"
#include "core/StartOrder.h"
#include "files/Png.h"
#include "link/Link.h"
#include "recorder/gif/EncodingThreads.h"
#include "recorder/gif/GifEncoder.h"
#include "recorder/gif/GifFrames.h"
#include "win/Handle.h"

#include <windows.h>

#include <objbase.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace std::chrono_literals;
using namespace probe;
using snip::Image;
using snip::Time;
using snip::recorder::Hundredths;
using snip::recorder::gif::GifFrames;
namespace fs = std::filesystem;

namespace {

std::FILE* report = nullptr;
int failures = 0;

void say(const char* format, ...) {
    for (std::FILE* file : {stdout, report}) {
        if (file) {
            va_list arguments;
            va_start(arguments, format);
            std::vfprintf(file, format, arguments);
            va_end(arguments);
            std::fflush(file);
        }
    }
}
bool expect(bool passed, const char* what) {
    failures += passed ? 0 : 1;
    say("  %s  %s\n", passed ? "pass" : "FAIL", what);
    return passed;
}
struct Missing : std::runtime_error {
    using std::runtime_error::runtime_error;
};
template <typename Thing>
Thing needed(std::optional<Thing> thing, const char* what) {
    if (!thing) {
        throw Missing(what);
    }
    return *std::move(thing);
}

// ---- The pointer goes round over the strip of the clip, where nothing else is ----

class Walk {
public:
    struct Seen {
        Time at;
        Point corner;  // of what can be seen of the pointer. Its shape depends on the window below
    };
    // Where it is at a time, inside of `strip`.
    static Point placeAt(const Rect& strip, Time time) {
        const double seconds = std::chrono::duration<double>(time).count();
        const auto there = [](double part) { return std::abs(std::fmod(part, 2.0) - 1.0); };  // 0 to 1 and back
        constexpr int Edge = 40;
        const double x = there(seconds * 240 / (strip.width() - 2 * Edge));
        const double y = there(seconds * 31 / (strip.height() - 2 * Edge));
        return {strip.left + Edge + static_cast<int>(x * (strip.width() - 2 * Edge)), strip.top + Edge + static_cast<int>(y * (strip.height() - 2 * Edge))};
    }

    explicit Walk(const Rect& strip) {
        thread_ = std::jthread([this, strip](const std::stop_token& stop) {
            while (!stop.stop_requested()) {
                moveTo(placeAt(strip, snip::now()));
                seen_.push_back({.at = snip::now(), .corner = cornerNow()});
                std::this_thread::sleep_for(8ms);
            }
        });
    }
    std::vector<Seen> stop() {
        thread_.request_stop();
        thread_.join();
        return std::move(seen_);
    }

private:
    Point cornerNow() {
        CURSORINFO cursor{.cbSize = sizeof cursor};
        if (!GetCursorInfo(&cursor) || !cursor.hCursor) {
            return pointerNow();
        }
        if (cursor.hCursor != shape_) {
            shape_ = cursor.hCursor;
            shapeAt_ = placeOfShape(shape_);
        }
        return {cursor.ptScreenPos.x + shapeAt_.left, cursor.ptScreenPos.y + shapeAt_.top};
    }

    std::vector<Seen> seen_;
    HCURSOR shape_ = nullptr;
    Rect shapeAt_;
    std::jthread thread_;
};

// ---- What is in a GIF of the clip ----

struct FrameFacts {
    Time start{0};
    std::optional<std::uint32_t> clock;  // hundredths on the clip's clock
    std::optional<Rect> pointer;         // on the desktop, as large as its shape
};
struct GifFacts {
    std::shared_ptr<const void> memory = {};  // that `gif` reads from, if it isn't a file
    std::shared_ptr<GifFrames> gif;           // for its pictures, if something is wrong
    fs::path file = {};                       // kept then too
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    Time length{0};
    std::vector<FrameFacts> frames;
};

GifFacts factsOf(GifFrames frames, const Rect& area, const Rect& clip) {
    GifFacts facts{.gif = std::make_shared<GifFrames>(std::move(frames))};
    GifFrames& gif = *facts.gif;
    const Rect strip = Rect{clip.left, clip.top + PhotoHeight, clip.right, clip.bottom}.intersected(area).moved(-area.left, -area.top);
    for (std::size_t i = 0; i < gif.delays().size(); ++i) {
        const Image& picture = gif.picture(i);
        facts.width = picture.width();
        facts.height = picture.height();
        FrameFacts frame{.start = facts.length};
        frame.clock = readClock(picture, clip.left - area.left, clip.top - area.top).hundredths;
        if (const auto place = strangerOn(picture, strip)) {
            frame.pointer = place->moved(area.left, area.top);
        }
        facts.frames.push_back(frame);
        facts.length += gif.delays()[i];
    }
    return facts;
}

GifFacts factsOf(const fs::path& file, const Rect& area, const Rect& clip) {
    GifFacts facts = factsOf(GifFrames(file), area, clip);
    facts.file = file;
    return facts;
}

// From one frame to the next, on the clip's clock.
double stepMs(const FrameFacts& from, const FrameFacts& to) {
    return static_cast<double>(static_cast<std::int16_t>(to.clock.value_or(0) - from.clock.value_or(0))) * 10;
}
double ms(Time time) { return std::chrono::duration<double, std::milli>(time).count(); }

// A moment on the clip's clock, which only has its lowest 16 digits.
std::uint32_t onTheClock(Time time) { return static_cast<std::uint32_t>(time / 10ms) & 0xFFFF; }

// What happened while a GIF was recorded, for a report that has to explain something.
struct Mark {
    const char* what;
    Time at;
};

fs::path pictureFolder;  // for frames that are wrong
int wrongOnes = 0;

// Frames for whoever has to find out what is wrong with them, and the GIF itself.
void keepFrames(const GifFacts& gif, const std::wstring& kind, std::size_t first, std::size_t end) {
    ++wrongOnes;
    const std::wstring name = kind + L" " + std::to_wstring(wrongOnes);
    for (std::size_t i = first; i < std::min(end, gif.frames.size()); ++i) {
        const auto bytes = snip::files::toPng(gif.gif->picture(i));
        std::ofstream(pictureFolder / (name + L" frame " + std::to_wstring(i) + L".png"), std::ios::binary)
            .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }
    std::error_code ignored;
    fs::copy_file(gif.file, pictureFolder / (name + L".gif"), ignored);
}

// The frames around the first one whose clock can't be read.
void explainNoClock(const GifFacts& gif) {
    const auto found = std::ranges::find_if(gif.frames, [](const FrameFacts& frame) { return !frame.clock; });
    const auto at = static_cast<std::size_t>(found - gif.frames.begin());
    say("        the clock can't be read in frame %zu at %.2f s\n", at, ms(found->start) / 1000);
    keepFrames(gif, L"no clock", at >= 1 ? at - 1 : 0, at + 2);
}

// The frames around one that goes back in time.
void explainStepBack(const GifFacts& gif, std::size_t at, const std::vector<Mark>& marks) {
    for (const Mark& mark : marks) {
        say("        %u on the clip's clock: %s\n", onTheClock(mark.at), mark.what);
    }
    for (std::size_t i = at >= 3 ? at - 3 : 0; i < std::min(at + 3, gif.frames.size()); ++i) {
        const FrameFacts& frame = gif.frames[i];
        say("        frame %zu at %.2f s shows %u%s\n", i, ms(frame.start) / 1000, frame.clock.value_or(0), i == at ? ", which is earlier than the one before" : "");
    }
    keepFrames(gif, L"goes back", at >= 3 ? at - 3 : 0, at + 3);
}

// Size, clock and speed. `pausedMs` is what the clip's clock jumps over, because nothing was recorded.
bool checkClip(const GifFacts& gif, const Rect& area, double wantedMs, double pausedMs = 0, const std::vector<Mark>& marks = {}) {
    bool isRight = expect(static_cast<int>(gif.width) == area.width() && static_cast<int>(gif.height) == area.height(), "the GIF has the size of the area");
    say("        %zu frames, %u x %u, %.2f s\n", gif.frames.size(), gif.width, gif.height, ms(gif.length) / 1000);
    const auto withClock = std::ranges::count_if(gif.frames, [](const FrameFacts& frame) { return frame.clock.has_value(); });
    isRight &= expect(!gif.frames.empty() && withClock == static_cast<std::ptrdiff_t>(gif.frames.size()), "the clip is in the right place in every frame");
    if (withClock < static_cast<std::ptrdiff_t>(gif.frames.size())) {
        explainNoClock(gif);
    }
    isRight &= expect(std::abs(ms(gif.length) - wantedMs) < 900, "it is as long as it was recorded");
    if (gif.frames.size() < 3) {
        return expect(false, "it has more than two frames") && isRight;
    }
    double longest = 0;
    double shortest = 0;
    double clock = 0;
    std::size_t before = 1;  // the latest whose clock can be read
    for (std::size_t i = 2; i < gif.frames.size(); ++i) {  // the first one shows for as long as it takes
        if (!gif.frames[i].clock) {
            continue;
        }
        const double step = stepMs(gif.frames[std::exchange(before, i)], gif.frames[i]);
        if (step < 0) {
            explainStepBack(gif, i, marks);
        }
        longest = std::max(longest, step);
        shortest = std::min(shortest, step);
        clock += step;
    }
    const double shown = ms(gif.frames.back().start - gif.frames[1].start);
    say("        the clip's clock went on by %.0f ms, the GIF by %.0f ms, and the largest step was %.0f ms\n", clock, shown, longest);
    isRight &= expect(shortest >= 0, "no frame goes back in time");
    isRight &= expect(std::abs(clock - pausedMs - shown) < 150 + shown * 0.01, "it plays at the speed of the clip");
    if (pausedMs > 0) {
        isRight &= expect(std::abs(longest - pausedMs) < 500, "the pause is left out, all of it at one place");
    } else {
        isRight &= expect(longest < 400, "there is no gap in it");
    }
    return isRight;
}

// Whether the pointer is where it was. A frame shows the clip a little earlier than the pointer.
bool checkPointer(const GifFacts& gif, const std::vector<Walk::Seen>& seen) {
    constexpr double LongestLag = 150;
    // From a frame to a moment, on the clip's clock.
    const auto msUntil = [](const FrameFacts& frame, Time moment) {
        return static_cast<double>(static_cast<std::int16_t>(onTheClock(moment) - *frame.clock)) * 10;
    };
    std::size_t meanwhile = 0;  // frames from while it walked. Before and after it isn't on the strip
    std::size_t with = 0;
    std::size_t inPlace = 0;
    std::vector<double> lags;
    for (const FrameFacts& frame : gif.frames) {
        if (seen.empty() || !frame.clock || msUntil(frame, seen.front().at) > 0 || msUntil(frame, seen.back().at) < LongestLag) {
            continue;
        }
        ++meanwhile;
        if (!frame.pointer) {
            say("        no pointer in the frame at %.2f s, %.0f ms after the walk began\n", ms(frame.start) / 1000, -msUntil(frame, seen.front().at));
            continue;
        }
        ++with;
        struct Nearest {
            double away = 1e9;
            double lag = 0;
            Point corner;
        };
        const auto nearestWithin = [&](double from, double to) {
            Nearest nearest;
            for (const Walk::Seen& each : seen) {
                const double after = msUntil(frame, each.at);
                const double away = std::hypot(each.corner.x - frame.pointer->left, each.corner.y - frame.pointer->top);
                if (after >= from && after <= to && away < nearest.away) {
                    nearest = {.away = away, .lag = after, .corner = each.corner};
                }
            }
            return nearest;
        };
        const Nearest nearest = nearestWithin(-30, LongestLag);
        if (nearest.away <= 4) {
            ++inPlace;
            lags.push_back(nearest.lag);
        } else if (with - inPlace <= 15) {
            const Nearest ever = nearestWithin(-10'000, 10'000);
            say("        at %.2f s it is at %d, %d and %d x %d large. Around then the real one was no nearer than %.0f pixels, at %d, %d. It came nearest, %.0f pixels, %.0f ms after the clip\n",
                ms(frame.start) / 1000, frame.pointer->left, frame.pointer->top, frame.pointer->width(), frame.pointer->height(), nearest.away,
                nearest.corner.x, nearest.corner.y, ever.away, ever.lag);
        }
    }
    std::ranges::sort(lags);
    say("        the pointer is in %zu of %zu frames from its walk, and in its place in %zu", with, meanwhile, inPlace);
    if (!lags.empty()) {
        say(", %.0f ms after the clip in the middle, %.0f to %.0f ms in all", lags[lags.size() / 2], lags.front(), lags.back());
    }
    say("\n");
    const auto most = [&](std::size_t count, std::size_t of) { return of > 0 && count * 100 >= of * 95; };
    const bool isThere = expect(meanwhile > 0 && with == meanwhile, "the pointer is in the frames");
    return expect(most(inPlace, with), "and it is where the mouse was") && isThere;
}

// ---- The program and its folder ----

struct Journey {
    fs::path out;
    fs::path program;
    bool keepsPictures = false;
    std::wstring look;  // before the name of each picture
    fs::path saved = fs::temp_directory_path() / L"Client work";
    Reader reader;
    snip::Handle app;
    snip::Handle clip;
    std::set<fs::path> known;
    int pictures = 0;
    Time began{};  // the recording that is on, or was last

    [[nodiscard]] Rect clipPlace() const {
        const HWND window = FindWindowW(ClipWindow, nullptr);
        return window ? placeOf(window) : Rect{};
    }
    [[nodiscard]] Rect strip() const {
        const Rect clipAt = clipPlace();
        return {clipAt.left, clipAt.top + PhotoHeight, clipAt.right, clipAt.bottom};
    }

    // Puts the mouse where it is in no recording. Not over the clip's clock, which has to be read.
    void leaveClip() const {
        const Rect place = clipPlace();
        constexpr int Room = 40;  // for the pointer
        Point at = pointerNow();
        if (at.y > place.top - Room) {
            at.y = std::max(at.y, place.top + Square + Room);
        }
        glideTo(at, 50);
        glideTo({std::max(place.left - Room, 0), at.y});
        glideTo({10, 10});
    }

    // The clip is above everything while it is recorded, and under everything for the editor.
    void putClip(HWND place) const {
        if (HWND const window = FindWindowW(ClipWindow, nullptr)) {
            SetWindowPos(window, place, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
    }
    // Whether the clip leaves the card and the editor free. Others that lie over them are only named.
    void lookWhatIsOver(const wchar_t* kind) const {
        HWND const window = seenWindow(kind);
        for (HWND above = window ? GetWindow(window, GW_HWNDPREV) : nullptr; above; above = GetWindow(above, GW_HWNDPREV)) {
            DWORD cloaked = 0;
            DwmGetWindowAttribute(above, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
            if (!IsWindowVisible(above) || cloaked != 0 || placeOf(above).intersected(placeOf(window)).empty()) {
                continue;
            }
            wchar_t name[64]{};
            GetClassNameW(above, name, 64);
            if (std::wstring(name) == ClipWindow) {
                expect(false, "the clip doesn't cover the card or the editor");
            } else {
                say("        over %ls lies %ls\n", kind, name);
            }
        }
    }

    void picture(const wchar_t* name) {
        if (!keepsPictures) {
            return;
        }
        sleepFor(250);  // Windows lets things come and go slowly
        lookWhatIsOver(L"SnippingPreview");
        lookWhatIsOver(L"SnippingControls");
        wchar_t number[8]{};
        swprintf_s(number, L"%02d", ++pictures);
        const auto bytes = snip::files::toPng(pictureOfTheScreen());
        std::ofstream(out / (look + L" " + number + L" " + name + L".png"), std::ios::binary)
            .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }

    // A file that wasn't there before, once it can be read as a whole.
    std::optional<fs::path> newFile(const wchar_t* ending, int longestMs = 15000) {
        std::optional<fs::path> found;
        waitUntil([&] {
            std::error_code none;
            for (const auto& each : fs::directory_iterator(saved, none)) {
                if (each.path().extension() == ending && !known.contains(each.path())) {
                    found = each.path();
                    return true;
                }
            }
            return false;
        }, longestMs);
        if (found) {
            known.insert(*found);
            sleepFor(300);
        }
        return found;
    }

    // With names and times, for when there is one that nobody expected.
    void sayWhatIsSaved() const {
        std::error_code none;
        SYSTEMTIME clock{};
        GetLocalTime(&clock);
        say("        now it is %02d:%02d:%02d.%03d, and there are:\n", clock.wHour, clock.wMinute, clock.wSecond, clock.wMilliseconds);
        for (const auto& each : fs::directory_iterator(saved, none)) {
            WIN32_FILE_ATTRIBUTE_DATA about{};
            GetFileAttributesExW(each.path().c_str(), GetFileExInfoStandard, &about);
            const auto timeOf = [](const FILETIME& time) {
                FILETIME local{};
                SYSTEMTIME parts{};
                FileTimeToLocalFileTime(&time, &local);
                FileTimeToSystemTime(&local, &parts);
                char words[16]{};
                sprintf_s(words, "%02d:%02d:%02d.%03d", parts.wHour, parts.wMinute, parts.wSecond, parts.wMilliseconds);
                return std::string(words);
            };
            say("          %ls, %lu bytes, made %s, changed %s\n", each.path().filename().c_str(), about.nFileSizeLow,
                timeOf(about.ftCreationTime).c_str(), timeOf(about.ftLastWriteTime).c_str());
        }
    }

    HWND window(const wchar_t* kind, const char* what, int longestMs = 8000) const {
        HWND found = nullptr;
        if (!waitUntil([&] { return (found = seenWindow(kind)) != nullptr; }, longestMs)) {
            throw Missing(what);
        }
        return found;
    }
    void click(HWND where, const wchar_t* button) const {
        const auto part = reader.find(where, UIA_ButtonControlTypeId, button);
        if (!part) {
            say("        there is no button \"%ls\", but these: ", button);
            for (const auto& each : reader.all(where, UIA_ButtonControlTypeId)) {
                say("[%ls] ", each.name.c_str());
            }
            say("\n");
            throw Missing("a button is missing");
        }
        clickAt(middleOf(part->place));
    }

    // Win+Shift+G and an area, until the bar is there.
    void beginRecording(const Rect& area) {
        tapWith({VK_LWIN, VK_LSHIFT}, 'G');
        (void)window(L"SnippingView", "the view for the area doesn't come");
        picture(L"choosing the area");
        glideTo({area.left, area.top});
        press();
        glideTo({(area.left + area.right) / 2, (area.top + area.bottom) / 2});
        picture(L"dragging the area");
        glideTo({area.right, area.bottom});
        letGo();
        began = snip::now();
        (void)window(L"SnipRecordingBar", "the bar doesn't come");
    }
    // Both return when it was done, because a slow machine takes its time for everything.
    Time clickOnBar(const wchar_t* button) const {
        click(window(L"SnipRecordingBar", "the bar is gone"), button);
        return snip::now();
    }
    Time stopWithKeys() const {
        tapWith({VK_LWIN, VK_LSHIFT}, 'G');
        return snip::now();
    }

    // A recording that is still short, for the steps that need one on the card.
    fs::path recordShortly(const Rect& area) {
        beginRecording(area);
        sleepFor(2000);
        stopWithKeys();
        return needed(newFile(L".gif"), "no GIF was saved");
    }

    template <typename What>
    void step(const char* name, What what) {
        say("%s\n", name);
        try {
            what();
        } catch (const std::exception& error) {
            expect(false, error.what());
            picture(L"what was there when it failed");
        }
        // Whatever is still open must not be in the way of the next one.
        letGo();
        for (const WORD held : {WORD{VK_LWIN}, WORD{VK_LSHIFT}, WORD{VK_LCONTROL}, WORD{VK_LMENU}}) {
            if (GetAsyncKeyState(held) < 0) {
                key(held, false);
            }
        }
        if (seenWindow(L"SnippingView")) {
            tap(VK_ESCAPE, 2);
        }
        // One that has just been stopped goes by itself.
        if (!waitUntil([] { return !seenWindow(L"SnipRecordingBar"); }, 1500)) {
            try {
                clickOnBar(L"Cancel recording");
            } catch (const std::exception&) {
                stopWithKeys();
            }
        }
        if (HWND const editor = seenWindow(L"SnippingControls")) {
            PostMessageW(editor, WM_CLOSE, 0, 0);
            if (const auto drop = reader.find(editor, UIA_ButtonControlTypeId, L"Don't save", true, 1500)) {
                clickAt(middleOf(drop->place));
            }
            waitUntil([] { return !seenWindow(L"SnippingControls"); }, 4000);
        }
        (void)newFile(L".gif", 1200);  // it belongs to none of the later ones
        putClip(HWND_TOPMOST);
        glideTo({10, 10});
    }
};

// ---- Recording ----

void recordsWithTheMouse(Journey& journey) {
    const Rect area = journey.clipPlace();
    journey.beginRecording(area);
    Walk walk(journey.strip());
    sleepFor(2000);
    journey.picture(L"recording");
    sleepFor(journey.keepsPictures ? 200 : 2500);
    const auto seen = walk.stop();
    const Time stopped = journey.clickOnBar(L"Stop recording");
    expect(waitUntil([] { return seenWindow(L"SnippingPreview") != nullptr; }, 1500), "the card is there soon after Stop");
    journey.picture(L"the card");
    const auto file = needed(journey.newFile(L".gif"), "no GIF was saved");
    (void)journey.reader.find(seenWindow(L"SnippingPreview"), UIA_ButtonControlTypeId, L"Edit");
    journey.picture(L"the card once the GIF is ready");
    if (!journey.keepsPictures) {
        const GifFacts gif = factsOf(file, area, journey.clipPlace());
        checkClip(gif, area, ms(stopped - journey.began));
        checkPointer(gif, seen);
    }
}

void pausesAndGoesOn(Journey& journey) {
    // Not all of the clip, so a wrong place would show.
    const Rect clip = journey.clipPlace();
    const Rect area{clip.left, clip.top, clip.left + ClockWidth + 100, clip.top + 300};
    journey.beginRecording(area);
    sleepFor(2000);
    const Time paused = journey.clickOnBar(L"Pause recording");
    sleepFor(300);
    journey.picture(L"paused");
    sleepFor(1700);
    const Time resumed = journey.clickOnBar(L"Resume recording");
    journey.leaveClip();
    sleepFor(1700);
    const Time stopped = journey.stopWithKeys();
    const auto file = needed(journey.newFile(L".gif"), "no GIF was saved with the keys as Stop");
    expect(true, "Win+Shift+G stops it");
    if (!journey.keepsPictures) {
        say("        it was paused for %.0f ms\n", ms(resumed - paused));
        checkClip(factsOf(GifFrames(file), area, clip), area, ms(stopped - resumed + paused - journey.began), ms(resumed - paused));
    }
}

void cancelsAndTakesItBack(Journey& journey) {
    const Rect clip = journey.clipPlace();
    const Rect area{clip.left, clip.top, clip.left + ClockWidth, clip.top + 200};
    journey.beginRecording(area);
    sleepFor(1500);
    const Time canceled = journey.clickOnBar(L"Cancel recording");
    const HWND card = journey.window(L"SnippingPreview", "no card says that it was canceled");
    journey.picture(L"canceled");
    const auto unwanted = journey.newFile(L".gif", 1500);
    if (!expect(!unwanted, "nothing is saved after Cancel")) {
        say("        it is %ls, found %.0f ms after Cancel\n", unwanted->filename().c_str(), ms(snip::now() - canceled));
        journey.sayWhatIsSaved();
    }
    journey.click(card, L"Undo");
    const auto file = journey.newFile(L".gif");
    if (unwanted) {
        say("        after Undo\n");
        journey.sayWhatIsSaved();
    }
    if (expect(file.has_value(), "Undo brings it back") && !journey.keepsPictures) {
        checkClip(factsOf(GifFrames(*file), area, clip), area, ms(canceled - journey.began));
    }
}

void takesASnipMeanwhile(Journey& journey) {
    const Rect area = journey.clipPlace();
    journey.beginRecording(area);
    sleepFor(1000);
    std::vector<Mark> marks{{"Win+Shift+S is pressed", snip::now()}};
    tapWith({VK_LWIN, VK_LSHIFT}, 'S');
    (void)journey.window(L"SnippingView", "the view for a snip doesn't come");
    marks.push_back({"the view has been seen", snip::now()});
    journey.picture(L"a snip while it records");
    const Rect part{area.left + 100, area.top + 100, area.left + 400, area.top + 300};
    drag({part.left, part.top}, {part.right, part.bottom});
    waitUntil([] { return !seenWindow(L"SnippingView"); });
    marks.push_back({"the view is gone", snip::now()});
    expect(journey.newFile(L".png").has_value(), "the snip is saved");
    expect(seenWindow(L"SnipRecordingBar") != nullptr, "the recording goes on");
    journey.leaveClip();
    sleepFor(800);
    journey.stopWithKeys();
    const auto file = needed(journey.newFile(L".gif"), "no GIF was saved");
    if (!journey.keepsPictures) {
        const GifFacts gif = factsOf(file, area, journey.clipPlace());
        checkClip(gif, area, ms(gif.length), 0, marks);  // however long the snip took
        // The view dims the strip and its panel can lie on it. The pointer is there while it drags.
        const auto strangers = std::ranges::count_if(gif.frames, [](const FrameFacts& frame) { return frame.pointer.has_value(); });
        say("        something lies on the strip in %td of %zu frames\n", strangers, gif.frames.size());
        expect(static_cast<std::size_t>(strangers) * 2 < gif.frames.size(), "the view isn't in the GIF");
    }
}

// By its left end, into the area. Neither the bar nor the pointer that moves it belongs into the GIF.
void dragsTheBar(Journey& journey) {
    const Rect area = journey.clipPlace();
    const Rect strip = journey.strip();
    journey.beginRecording(area);
    const HWND bar = journey.window(L"SnipRecordingBar", "the bar is gone");
    const Rect before = placeOf(bar);
    const Point from{before.left + 6, middleOf(before).y};
    glideTo(from);
    const Time began = snip::now();
    drag(from, {strip.left + 200, middleOf(strip).y}, 1200);
    const Rect after = placeOf(bar);
    journey.picture(L"the bar over the area");
    expect(after.width() == before.width() && after.intersected(strip) == after, "the bar can be dragged into the area");
    sleepFor(800);
    journey.stopWithKeys();
    const auto file = needed(journey.newFile(L".gif"), "no GIF was saved");
    if (!journey.keepsPictures) {
        const GifFacts gif = factsOf(GifFrames(file), area, area);
        std::size_t since = 0;
        std::size_t strangers = 0;
        for (const FrameFacts& frame : gif.frames) {
            if (frame.clock && static_cast<std::int16_t>(*frame.clock - onTheClock(began)) >= 0) {
                ++since;
                strangers += frame.pointer ? 1U : 0U;
            }
        }
        say("        something lies on the strip in %zu of %zu frames since then\n", strangers, since);
        expect(since > 10 && strangers == 0, "neither the bar nor the pointer that drags it is in the GIF");
    }
}

// In turns, so that both have the same machine.
void slowsNoSnip(Journey& journey) {
    std::vector<Speed> without;
    std::vector<Speed> meanwhile;
    for (int round = 0; round < 3; ++round) {
        for (int i = 0; i < 4; ++i) {
            without.push_back(timeOne(isOurViewThere, false));
        }
        journey.beginRecording(journey.clipPlace());
        sleepFor(1000);
        for (int i = 0; i < 4; ++i) {
            meanwhile.push_back(timeOne(isOurViewThere, false));
        }
        expect(seenWindow(L"SnipRecordingBar") != nullptr, "the recording goes on");
        journey.stopWithKeys();
        (void)needed(journey.newFile(L".gif", 30000), "no GIF was saved");
        sleepFor(1500);
    }
    const Speed alone = tellSpeed(say, "no recording", without);
    const Speed both = tellSpeed(say, "recording", meanwhile);
    constexpr double OneFrame = 1000.0 / 60;
    expect(alone.dimmed > 0 && both.dimmed <= alone.dimmed + OneFrame, "a recording that runs doesn't slow a snip by a frame of the screen");
}

// The card comes where the bar is. Both have to stay in reach.
void keepsTheCardOffTheBar(Journey& journey) {
    const Rect clip = journey.clipPlace();
    const int right = GetSystemMetrics(SM_CXSCREEN) - 40;
    const Rect area{right - 500, 500, right, 900};
    journey.beginRecording(area);
    sleepFor(1000);
    tapWith({VK_LWIN, VK_LSHIFT}, 'S');
    (void)journey.window(L"SnippingView", "the view for a snip doesn't come");
    drag({clip.left + 100, clip.top + 100}, {clip.left + 400, clip.top + 300});
    expect(journey.newFile(L".png").has_value(), "the snip is saved");
    const Rect card = placeOf(journey.window(L"SnippingPreview", "no card comes for the snip"));
    const Rect bar = placeOf(journey.window(L"SnipRecordingBar", "the bar is gone"));
    say("        the card is at %d, %d to %d, %d and the bar at %d, %d to %d, %d\n", card.left, card.top, card.right, card.bottom, bar.left, bar.top, bar.right, bar.bottom);
    expect(card.intersected(bar).empty(), "the card leaves the bar free");
    journey.picture(L"the card beside the bar");
    journey.clickOnBar(L"Pause recording");
    expect(journey.reader.find(seenWindow(L"SnipRecordingBar"), UIA_ButtonControlTypeId, L"Resume recording", true, 3000).has_value(), "a click on Pause gets to the bar");
    expect(!seenWindow(L"SnippingControls"), "and opens nothing");
    journey.stopWithKeys();
    expect(journey.newFile(L".gif").has_value(), "the GIF is saved");
}

// ---- The editor ----

int numberIn(const std::wstring& words, std::size_t which) {
    std::vector<int> numbers;
    for (std::size_t i = 0; i < words.size();) {
        if (words[i] >= L'0' && words[i] <= L'9') {
            std::size_t used = 0;
            numbers.push_back(std::stoi(words.substr(i), &used));
            i += used;
        } else {
            ++i;
        }
    }
    return which < numbers.size() ? numbers[which] : -1;
}

struct Editor {
    Journey& journey;
    HWND window;

    // From the card of the GIF that was just saved.
    explicit Editor(Journey& of) : journey(of), window(nullptr) {
        journey.click(journey.window(L"SnippingPreview", "the card is gone"), L"Edit");
        window = journey.window(L"SnippingControls", "the editor doesn't open", 15000);
        journey.putClip(HWND_BOTTOM);
        waitUntil([this] { return count() > 0; });
        sleepFor(500);
    }
    // "Frame 3 of 57"
    [[nodiscard]] std::wstring position() const {
        const auto part = journey.reader.find(window, UIA_TextControlTypeId, L"Frame ", false, 3000);
        return part ? part->name : L"";
    }
    [[nodiscard]] int current() const { return numberIn(position(), 0); }
    [[nodiscard]] int count() const { return numberIn(position(), 1); }
    [[nodiscard]] bool counts(int frames) const {
        return waitUntil([&] { return count() == frames; }, 3000);
    }
    [[nodiscard]] Rect frame(int number) const {
        return needed(journey.reader.find(window, UIA_ListItemControlTypeId, L"Frame " + std::to_wstring(number) + L" of ", false),
                      "a frame isn't in the strip").place;
    }
    [[nodiscard]] bool has(CONTROLTYPEID kind, const std::wstring& name, bool isWhole = true) const {
        return journey.reader.find(window, kind, name, isWhole, 4000).has_value();
    }
    void click(const wchar_t* button) const { journey.click(window, button); }
    [[nodiscard]] Rect picturePlace() const {
        return needed(journey.reader.find(window, UIA_ImageControlTypeId, L"Frame ", false), "the picture isn't there").place;
    }
};

// The photo slides along everywhere else, also in `beside`, so there the frames differ a lot.
bool staysStill(GifFrames& gif, const Rect& still, const Rect& beside, const char* what) {
    const Image first = gif.picture(0);
    const auto away = [&first](const Image& picture, const Rect& where) {
        double sum = 0;
        for (int y = where.top; y < where.bottom; ++y) {
            const auto now = picture.row(static_cast<std::uint32_t>(y));
            const auto then = first.row(static_cast<std::uint32_t>(y));
            for (auto i = static_cast<std::size_t>(where.left) * 4; i < static_cast<std::size_t>(where.right) * 4; ++i) {
                sum += std::abs(std::to_integer<int>(now[i]) - std::to_integer<int>(then[i]));
            }
        }
        return sum / (where.width() * where.height() * 3.0);  // the fourth channel is always the same
    };
    double inStill = 0;
    double elsewhere = 0;
    for (std::size_t i = 1; i < gif.delays().size(); ++i) {
        const Image picture = gif.picture(i);
        inStill = std::max(inStill, away(picture, still));
        elsewhere = std::max(elsewhere, away(picture, beside));
    }
    // A GIF has few colors, so the same color can come out a little different.
    say("        from the first frame this part differs by %.1f at most, and the part beside it by %.1f\n", inStill, elsewhere);
    return expect(inStill < 6 && elsewhere > inStill * 2, what);
}

// The frames in which somebody could still tell the time.
std::size_t readableClocks(GifFrames& gif) {
    std::size_t readable = 0;
    for (std::size_t i = 0; i < gif.delays().size(); ++i) {
        readable += readClock(gif.picture(i), 0, 0).hundredths ? 1U : 0U;
    }
    return readable;
}

// For a GIF of the clip from its corner on. The clock is hidden, and with it what the photo shows there.
constexpr Rect HiddenPart{0, 0, 470, 60};
bool checkHidden(GifFrames& gif) {
    const bool isStill = staysStill(gif, HiddenPart, {0, 120, 470, 180}, "what was hidden is the same in every frame");
    return expect(readableClocks(gif) == 0, "and the clock can't be read in any") && isStill;
}

// Lists of Windows' controls can have a window of their own.
std::optional<Reader::Part> inAnyList(const Editor& editor, const std::wstring& begins) {
    std::optional<Reader::Part> found;
    waitUntil([&] {
        std::vector<HWND> windows{editor.window};
        for (HWND list = nullptr; (list = FindWindowExW(nullptr, list, L"Xaml_WindowedPopupClass", nullptr)) != nullptr;) {
            windows.push_back(list);
        }
        for (const HWND window : windows) {
            for (const CONTROLTYPEID kind : {UIA_MenuItemControlTypeId, UIA_ButtonControlTypeId}) {
                if (const auto parts = editor.journey.reader.all(window, kind, begins); !found && !parts.empty()) {
                    found = parts.front();
                }
            }
        }
        return found.has_value();
    }, 4000);
    return found;
}

// In the bar, or in the "..." menu if there is no room for it, as with larger text.
void clickCommand(const Editor& editor, const wchar_t* name) {
    if (!editor.journey.reader.find(editor.window, UIA_ButtonControlTypeId, name, true, 500)) {
        clickAt(middleOf(needed(inAnyList(editor, L"More"), "there is no button for more commands").place));
    }
    clickAt(middleOf(needed(inAnyList(editor, name), "a command is missing").place));
}

// "Speed" in the "..." menu, which opens a list of its own.
void playsSlower(const Editor& editor) {
    // "Finished GIF, 540 by 350 pixels, 2.35 seconds, 4.1 MB", without the size, which comes later
    const auto finished = [&] {
        const auto part = editor.journey.reader.find(editor.window, UIA_GroupControlTypeId, L"Finished GIF, ", false);
        const std::wstring words = part ? part->name : L"";
        return words.substr(0, words.rfind(L','));
    };
    const std::wstring before = finished();
    const int frames = editor.count();
    const auto more = inAnyList(editor, L"More");
    if (!expect(more.has_value(), "there is a button for more commands")) {
        return;
    }
    clickAt(middleOf(more->place));
    const auto speed = inAnyList(editor, L"Speed");
    editor.journey.picture(L"more commands");
    if (!expect(speed.has_value(), "Speed is among them")) {
        tap(VK_ESCAPE);
        return;
    }
    clickAt(middleOf(speed->place));
    const auto half = inAnyList(editor, L"50 percent");
    editor.journey.picture(L"the list of speeds");
    if (!expect(half.has_value(), "it opens the list of speeds")) {
        tap(VK_ESCAPE, 2);
        return;
    }
    say("        %ls, then %ls\n", before.c_str(), half->name.c_str());
    clickAt(middleOf(half->place));
    expect(waitUntil([&] { return finished() != before; }, 3000) && editor.count() == frames, "at 50 percent it is longer, with as many frames");
    say("        %ls\n", finished().c_str());
    tapWith({VK_LCONTROL}, 'Z');
    expect(waitUntil([&] { return finished() == before; }, 3000), "Ctrl+Z makes it as quick as before");
}

void editsWithTheMouse(Journey& journey) {
    const Rect clip = journey.clipPlace();
    const Rect area{clip.left, clip.top + 200, clip.left + 640, clip.bottom};  // with some of the strip
    const fs::path file = journey.recordShortly(area);
    Editor editor(journey);
    journey.picture(L"editor");
    const int all = editor.count();
    say("        the editor has %d frames\n", all);
    if (!expect(all >= 12, "there are enough frames to edit")) {
        return;
    }

    clickAt(middleOf(editor.frame(2)));
    expect(waitUntil([&] { return editor.current() == 2; }, 3000), "a click shows that frame");
    key(VK_LSHIFT, true);
    clickAt(middleOf(editor.frame(4)));
    key(VK_LSHIFT, false);
    expect(editor.has(UIA_ButtonControlTypeId, L"Delete 3 frames"), "Shift chooses all up to there");
    key(VK_LCONTROL, true);
    clickAt(middleOf(editor.frame(6)));
    key(VK_LCONTROL, false);
    expect(editor.has(UIA_ButtonControlTypeId, L"Delete 4 frames"), "Ctrl adds one");
    journey.picture(L"frames chosen");
    tap(VK_DELETE);
    expect(editor.counts(all - 4), "Delete takes them out");
    tapWith({VK_LCONTROL}, 'Z');
    expect(editor.counts(all), "Ctrl+Z brings them back");
    tapWith({VK_LCONTROL}, 'Y');
    expect(editor.counts(all - 4), "Ctrl+Y takes them out again");

    tap(VK_HOME);
    const Rect start = needed(journey.reader.find(editor.window, UIA_ThumbControlTypeId, L"Start of GIF"), "the start can't be dragged").place;
    const Rect second = editor.frame(2);
    const Point from = middleOf(start);
    glideTo(from);
    press();
    glideTo({second.right + 4, from.y}, 600);
    journey.picture(L"trimming");
    letGo();
    expect(editor.counts(all - 6), "dragging the start cuts two frames off");

    editor.click(L"Crop");
    const Rect whole = needed(journey.reader.find(editor.window, UIA_ImageControlTypeId, L"Crop area, 640 by 430", false), "the whole picture isn't there").place;
    const Rect shown = editor.journey.reader.find(editor.window, UIA_ImageControlTypeId, L"Crop area", false)->place;
    say("        the place for the picture is %d x %d\n", whole.width(), whole.height());
    // The picture lies in the middle of its place, at its real size if there is room.
    const double scale = std::min({1.0 * GetDpiForWindow(editor.window) / 96, (shown.width() - 32.0) / 640, (shown.height() - 32.0) / 430});
    const Point corner{middleOf(shown).x + static_cast<int>(320 * std::min(scale, 1.0)), middleOf(shown).y + static_cast<int>(215 * std::min(scale, 1.0))};
    drag(corner, {corner.x - 100, corner.y - 80});
    journey.picture(L"cropping");
    const auto cropped = journey.reader.find(editor.window, UIA_ImageControlTypeId, L"Crop area", false);
    say("        %ls\n", cropped ? cropped->name.c_str() : L"no crop area");
    expect(cropped && !cropped->name.starts_with(L"Crop area, 640 by 430"), "a corner of the frame can be dragged");
    const int width = cropped ? numberIn(cropped->name, 0) : 0;
    const int height = cropped ? numberIn(cropped->name, 1) : 0;
    editor.click(L"Done");
    expect(editor.has(UIA_GroupControlTypeId, L"Finished GIF, " + std::to_wstring(width) + L" by " + std::to_wstring(height), false), "Done crops the GIF");

    editor.click(L"Freeze part of the picture");
    expect(editor.has(UIA_TextControlTypeId, L"Paint over what should stay still."), "Freeze is for the whole GIF");
    const Point middle = middleOf(editor.picturePlace());
    glideTo({middle.x - 80, middle.y});
    press();
    glideTo({middle.x + 80, middle.y}, 500);
    journey.picture(L"freezing");
    letGo();
    const auto turnsTo = [&](const wchar_t* button, bool isOn) {
        return waitUntil([&] {
            const auto part = journey.reader.find(editor.window, UIA_ButtonControlTypeId, button, true, 500);
            return part && part->isOn == isOn;
        }, 5000);
    };
    expect(turnsTo(L"Undo", true), "a stroke of the brush can be undone");
    journey.picture(L"after the stroke");
    tapWith({VK_LCONTROL}, 'Z');
    expect(turnsTo(L"Undo", false), "Ctrl+Z takes it back");
    tapWith({VK_LCONTROL}, 'Y');
    expect(turnsTo(L"Undo", true), "Ctrl+Y paints it again");
    editor.click(L"Done");

    // Wherever somebody clicks, the keys stay with the frames.
    tap(VK_HOME);
    const int some = editor.count();
    const auto deletesAndTakesBack = [&](const char* what) {
        tap(VK_DELETE);
        const bool isGone = editor.counts(some - 1);
        tapWith({VK_LCONTROL}, 'Z');
        expect(editor.counts(some) && isGone, what);
    };
    clickAt(middleOf(editor.picturePlace()));
    deletesAndTakesBack("Delete and Ctrl+Z work after a click on the picture");
    const Rect shorter = needed(journey.reader.find(editor.window, UIA_ButtonControlTypeId, L"Shorter"), "the button for a shorter time isn't there").place;
    const Rect finished = needed(journey.reader.find(editor.window, UIA_GroupControlTypeId, L"Finished GIF, ", false), "the size of the GIF isn't there").place;
    clickAt({(shorter.right + finished.left) / 2, middleOf(shorter).y});
    deletesAndTakesBack("and after a click where there is nothing");
    tap(VK_HOME);
    tap(VK_RIGHT, 2);
    tapWith({VK_LSHIFT}, VK_END);
    tap(VK_DELETE);
    expect(editor.counts(2), "Shift+End chooses the rest");
    tap(VK_HOME);
    const Rect strip = needed(journey.reader.find(editor.window, UIA_ListControlTypeId, L"Frames"), "the strip isn't there").place;
    clickAt({strip.right - 60, middleOf(editor.frame(2)).y});
    tap(VK_RIGHT);
    expect(waitUntil([&] { return editor.current() == 2; }, 3000) && editor.counts(2), "after a click beside the frames the arrow keys go to the next one, and trim nothing");
    tapWith({VK_LCONTROL}, 'Z');
    expect(editor.counts(some), "Ctrl+Z brings the rest back");

    tap(VK_HOME);
    clickCommand(editor, L"Show changes");
    expect(waitUntil([&] { return editor.current() == 2; }, 3000), "Show changes goes on to the second frame too");
    expect(editor.has(UIA_TextControlTypeId, L"Green marks what stays the same. The green isn't in the GIF."), "Show changes says what the green is");
    journey.picture(L"show changes");
    clickAt(middleOf(editor.frame(3)));
    journey.picture(L"show changes in a later frame");
    tap(VK_HOME);
    expect(editor.has(UIA_TextControlTypeId, L"Everything in the first frame is new, so nothing is green."), "and says why the first has no green");
    journey.picture(L"show changes in the first frame");
    clickCommand(editor, L"Show changes");

    tap(VK_HOME);
    playsSlower(editor);

    const std::wstring before = editor.position();
    editor.click(L"Play");
    sleepFor(700);
    journey.picture(L"playing");
    expect(editor.has(UIA_ButtonControlTypeId, L"Pause") && editor.position() != before, "Play plays");
    editor.click(L"Pause");

    clickAt(middleOf(editor.frame(std::max(editor.current(), 1))));
    const Rect box = needed(journey.reader.find(editor.window, UIA_EditControlTypeId, L"Shown for (seconds)"), "the box for the time isn't there").place;
    clickAt(middleOf(box));
    tapWith({VK_LCONTROL}, 'A');
    write(L"0.70");
    tap(VK_RETURN);
    expect(waitUntil([&] {
               return std::ranges::any_of(journey.reader.all(editor.window, UIA_ListItemControlTypeId, L"Frame "),
                                          [](const Reader::Part& part) { return part.name.ends_with(L"0.70 seconds"); });
           }, 3000),
           "a time that is typed counts");

    const int left = editor.count();
    tapWith({VK_LCONTROL}, 'S');
    const auto isSaved = [&](int frames) {
        return waitUntil([&] {
            try {
                const GifFrames gif(file);
                return static_cast<int>(gif.delays().size()) == frames;
            } catch (const std::exception&) {
                return false;  // it is just being replaced
            }
        }, 15000);
    };
    if (expect(isSaved(left), "Ctrl+S saves over the same file, with as many frames as the editor has")) {
        GifFrames gif(file);
        const Image& first = gif.picture(0);
        expect(static_cast<int>(first.width()) == width && static_cast<int>(first.height()) == height, "it is as large as it was cropped");
        expect(std::ranges::find(gif.delays(), Hundredths{70}) != gif.delays().end(), "and has the time that was typed");
        (void)staysStill(gif, {width / 2 - 60, height / 2 - 8, width / 2 + 60, height / 2 + 8}, {width / 2 - 60, 40, width / 2 + 60, 56},
                         "what was painted is the same in every frame");
    }
    journey.picture(L"saved");

    // Closing with changes
    tap(VK_DELETE);
    expect(editor.counts(left - 1), "one more frame is deleted");
    tapWith({VK_LMENU}, VK_F4);
    expect(editor.has(UIA_TextControlTypeId, L"Do you want to save changes to this GIF?"), "closing asks about the changes");
    journey.picture(L"question");
    // The one in the question, which lies in the middle, and not the one behind it.
    const auto answers = journey.reader.all(editor.window, UIA_ButtonControlTypeId, L"Save");
    const Point center = middleOf(placeOf(editor.window));
    const auto answer = std::ranges::min_element(answers, {}, [&](const Reader::Part& part) {
        const Point at = middleOf(part.place);
        return std::hypot(at.x - center.x, at.y - center.y);
    });
    if (answer != answers.end()) {
        clickAt(middleOf(answer->place));
    }
    expect(waitUntil([&] { return !IsWindow(editor.window) || !IsWindowVisible(editor.window); }), "the window goes at once");
    expect(isSaved(left - 1), "and the GIF is saved");
}

// Cut and saved, and then edited again.
void editsAgain(Journey& journey) {
    const Rect clip = journey.clipPlace();
    const fs::path file = journey.recordShortly({clip.left, clip.top, clip.left + 300, clip.top + 200});
    const auto isSaved = [&](int frames) {
        return waitUntil([&] {
            try {
                return static_cast<int>(GifFrames(file).delays().size()) == frames;
            } catch (const std::exception&) {
                return false;
            }
        }, 15000);
    };
    const auto closeIt = [](HWND window) {
        tapWith({VK_LMENU}, VK_F4);
        return waitUntil([&] { return !IsWindow(window) || !IsWindowVisible(window); });
    };
    int all = 0;
    {
        Editor first(journey);
        all = first.count();
        tap(VK_DELETE);
        expect(first.counts(all - 1), "a frame is deleted");
        tapWith({VK_LCONTROL}, 'S');
        expect(isSaved(all - 1) && closeIt(first.window), "it is saved, and the editor closed");
    }
    Editor second(journey);
    expect(second.count() == all - 1, "Edit goes on where it was left");
    journey.picture(L"edited again");
    tapWith({VK_LCONTROL}, 'Z');
    expect(second.counts(all), "one Ctrl+Z brings back all that was recorded");
    tapWith({VK_LCONTROL}, 'S');
    expect(isSaved(all) && closeIt(second.window), "and that can be saved too");

    // Long after its card has gone. One more cut, so that there is something to take back.
    {
        Editor third(journey);
        tap(VK_DELETE);
        tapWith({VK_LCONTROL}, 'S');
        expect(isSaved(all - 1) && closeIt(third.window), "a frame is cut out once more");
    }
    glideTo({10, 10});
    expect(waitUntil([] { return seenWindow(L"SnippingPreview") == nullptr; }, 20000), "the card goes by itself");
    tapWith({VK_LWIN, VK_LSHIFT}, 'S');
    const auto button = needed(journey.reader.find(journey.window(L"SnippingView", "the view doesn't come"), UIA_ButtonControlTypeId, L"Full screen snip"),
                               "the toolbar isn't there");
    glideTo(middleOf(button.place));
    sendMouse(MOUSEEVENTF_RIGHTDOWN);
    sendMouse(MOUSEEVENTF_RIGHTUP);
    glideTo(middleOf(needed(journey.reader.lineOfMenu(L"Recent snips"), "there are no recent snips").place));
    const Rect newest = needed(journey.reader.lineOfMenu(L"GIF, "), "the GIF isn't among them").place;
    glideTo({middleOf(newest).x, middleOf(newest).y});
    journey.picture(L"recent snips");
    clickAt(middleOf(newest));
    Editor fourth(journey);
    expect(fourth.count() == all - 1, "a GIF that comes back from the recent snips can be edited");
    tapWith({VK_LCONTROL}, 'Z');
    expect(fourth.counts(all), "and Ctrl+Z still brings back all that was recorded");
    tapWith({VK_LCONTROL}, 'S');
    expect(isSaved(all) && closeIt(fourth.window), "and it is saved in its place");
}

// The clip's clock, in the whole GIF. After that nothing leads back to it.
void hidesAPart(Journey& journey) {
    const Rect clip = journey.clipPlace();
    constexpr int Width = 480;  // small enough to be shown at its real size
    constexpr int Height = 300;
    const fs::path file = journey.recordShortly({clip.left, clip.top, clip.left + Width, clip.top + Height});
    std::size_t before = 0;
    {
        GifFrames gif(file);
        before = readableClocks(gif);
        expect(before > 0, "the clock is in the GIF at first");
    }
    const auto canUndo = [&](const Editor& editor, bool can) {
        return waitUntil([&] {
            const auto part = journey.reader.find(editor.window, UIA_ButtonControlTypeId, L"Undo", true, 500);
            return part && part->isOn == can;
        }, 5000);
    };
    int frames = 0;
    {
        Editor editor(journey);
        frames = editor.count();
        editor.click(L"Blur part of the picture");
        expect(editor.has(UIA_TextControlTypeId, L"Drag over what should be hidden."), "Blur is for the whole GIF");
        const Point middle = middleOf(editor.picturePlace());
        const Point corner{middle.x - Width / 2, middle.y - Height / 2};
        glideTo({corner.x - 8, corner.y - 8});  // from beside the picture, so that its edge is hidden too
        press();
        glideTo({corner.x + HiddenPart.right, corner.y + HiddenPart.bottom}, 500);
        journey.picture(L"choosing what to hide");
        letGo();
        expect(canUndo(editor, true), "it counts when the button is let go");
        journey.picture(L"hidden");
        tapWith({VK_LCONTROL}, 'Z');
        expect(canUndo(editor, false), "Ctrl+Z takes it back");
        tapWith({VK_LCONTROL}, 'Y');
        expect(canUndo(editor, true), "Ctrl+Y hides it again");
        editor.click(L"Done");
        expect(editor.count() == frames, "there are as many frames, since the rest moves");
        journey.picture(L"after Blur");
        tapWith({VK_LCONTROL}, 'S');
        expect(waitUntil([&] {
                   try {
                       GifFrames gif(file);
                       return static_cast<int>(gif.delays().size()) == frames && readableClocks(gif) < before;
                   } catch (const std::exception&) {
                       return false;  // it is just being replaced
                   }
               }, 15000),
               "it is saved over the same file");
        GifFrames gif(file);
        checkHidden(gif);
        tapWith({VK_LMENU}, VK_F4);
        expect(waitUntil([&] { return !IsWindow(editor.window) || !IsWindowVisible(editor.window); }), "the editor closes without a question");
    }
    Editor again(journey);
    expect(again.count() == frames && canUndo(again, false), "edited again, it is as it was saved, with nothing to undo");
    journey.picture(L"hidden and edited again");
}

// How Windows draws the pointer, until this goes. With trails, and when it is very large, Windows draws it into
// the picture of the screen by itself.
class PointerLook {
public:
    PointerLook(UINT trails, UINT size) {
        SystemParametersInfoW(SPI_GETMOUSETRAILS, 0, &trails_, 0);
        set(trails, size);
    }
    ~PointerLook() { set(trails_, Usual); }
    PointerLook(const PointerLook&) = delete;
    PointerLook& operator=(const PointerLook&) = delete;

    static constexpr UINT Usual = 32;
    static constexpr UINT Largest = 256;

private:
    static void set(UINT trails, UINT size) {
        constexpr UINT SetPointerSize = 0x2029;  // as the settings of Windows do it, without a name in its headers
        SystemParametersInfoW(SPI_SETMOUSETRAILS, trails, nullptr, 0);
        SystemParametersInfoW(SetPointerSize, 0, reinterpret_cast<void*>(static_cast<std::uintptr_t>(size)), 0);
        sleepFor(1000);
    }

    UINT trails_ = 0;
};

// "Show pointer" in the settings, until this goes. The app hears of it by itself.
class NoPointer {
public:
    NoPointer() { set(0); }
    ~NoPointer() { set(1); }  // as it is at first
    NoPointer(const NoPointer&) = delete;
    NoPointer& operator=(const NoPointer&) = delete;

private:
    static void set(DWORD shows) {
        RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\Snipping", L"GifPointer", REG_DWORD, &shows, sizeof shows);
        sleepFor(500);
    }
};

void recordsWithoutThePointer(Journey& journey) {
    const NoPointer off;
    struct Look {
        const char* name;
        UINT trails;
        UINT size;
    };
    for (const auto& [name, trails, size] : {Look{"as usual", 0, PointerLook::Usual}, Look{"with trails", 7, PointerLook::Usual}, Look{"as large as it can be", 0, PointerLook::Largest}}) {
        const PointerLook look(trails, size);
        const Rect area = journey.clipPlace();
        journey.beginRecording(area);
        Walk walk(journey.strip());
        sleepFor(2500);
        (void)walk.stop();
        journey.leaveClip();
        journey.stopWithKeys();
        const GifFacts gif = factsOf(needed(journey.newFile(L".gif"), "no GIF was saved"), area, journey.clipPlace());
        const auto with = std::ranges::count_if(gif.frames, [](const FrameFacts& frame) { return frame.pointer.has_value(); });
        say("        %s: something lies on the strip in %td of %zu frames\n", name, with, gif.frames.size());
        if (!expect(with == 0 && gif.frames.size() > 10, "the pointer is in no frame")) {
            const auto first = std::ranges::find_if(gif.frames, [](const FrameFacts& frame) { return frame.pointer.has_value(); });
            const auto at = static_cast<std::size_t>(first - gif.frames.begin());
            keepFrames(gif, L"pointer", at, at + 2);
        }
    }
}

// It goes round in a part of the clip, and that part is hidden afterwards.
void hidesThePointer(Journey& journey) {
    const Rect clip = journey.clipPlace();
    constexpr int Above = 100;  // of the photo, which moves
    constexpr int Height = Above + StripHeight;
    const Rect area{clip.left, clip.bottom - Height, clip.right, clip.bottom};
    journey.beginRecording(area);
    Walk walk(journey.strip());
    sleepFor(2500);
    (void)walk.stop();
    journey.leaveClip();
    journey.stopWithKeys();
    const fs::path file = needed(journey.newFile(L".gif"), "no GIF was saved");
    const Rect hidden{0, Above, ClipWidth, Height};
    const auto withPointer = [&](GifFrames& gif) {
        std::ptrdiff_t found = 0;
        for (std::size_t i = 0; i < gif.delays().size(); ++i) {
            found += strangerOn(gif.picture(i), hidden) ? 1 : 0;
        }
        return found;
    };
    {
        GifFrames gif(file);
        expect(withPointer(gif) > 0, "the pointer is in the GIF at first");
    }
    Editor editor(journey);
    editor.click(L"Blur part of the picture");
    const Point middle = middleOf(editor.picturePlace());
    const Point corner{middle.x - ClipWidth / 2, middle.y - Height / 2};
    drag({corner.x - 8, corner.y + hidden.top}, {corner.x + ClipWidth + 8, corner.y + Height + 8});
    editor.click(L"Done");
    journey.picture(L"the pointer hidden");
    const std::uintmax_t before = fs::file_size(file);
    tapWith({VK_LCONTROL}, 'S');
    expect(waitUntil([&] {
               std::error_code replaced;
               const auto now = fs::file_size(file, replaced);
               return !replaced && now != before;
           }, 15000),
           "it is saved over the same file");
    sleepFor(500);
    GifFrames gif(file);
    (void)staysStill(gif, hidden, {0, 10, ClipWidth, Above - 10}, "where the pointer was nothing moves any more");
}

// From the choice of the area on, but for the way from the card to the editor.
void worksWithTheKeyboard(Journey& journey) {
    const Rect clip = journey.clipPlace();
    glideTo({clip.left + 20, clip.top + 20});
    tapWith({VK_LWIN, VK_LSHIFT}, 'G');
    (void)journey.window(L"SnippingView", "the view for the area doesn't come");
    tap(VK_SPACE);
    tap(VK_RIGHT, 60);
    tap(VK_DOWN, 40);
    journey.picture(L"an area with the arrow keys");
    tap(VK_SPACE);
    (void)journey.window(L"SnipRecordingBar", "the bar doesn't come after the arrow keys");
    sleepFor(2000);
    journey.stopWithKeys();
    const auto file = needed(journey.newFile(L".gif"), "no GIF was saved");
    {
        GifFrames gif(file);
        const Image& first = gif.picture(0);
        say("        an area of %u x %u\n", first.width(), first.height());
        expect(first.width() >= 60 && first.width() <= 62 && first.height() >= 40 && first.height() <= 42, "the area is as large as the arrow keys went");
    }
    Editor editor(journey);
    const int all = editor.count();
    std::set<std::wstring> places;
    for (int i = 0; i < 30; ++i) {
        tap(VK_TAB);
        places.insert(journey.reader.focused());
    }
    say("        Tab goes to %zu places:", places.size());
    for (const std::wstring& each : places) {
        say(" [%ls]", each.c_str());
    }
    say("\n");
    // Save is off as long as nothing has changed.
    expect(places.contains(L"Crop") && places.contains(L"Copy") && places.contains(L"Shown for (seconds)") && places.contains(L"Play"),
           "Tab gets to the commands, to Copy and to the time");
    journey.picture(L"where the keyboard is");
    // Back to where the arrow keys go through the frames.
    for (int i = 0; i < 40 && !journey.reader.focused().starts_with(L"Frame "); ++i) {
        tap(VK_TAB);
    }
    tap(VK_HOME);
    tap(VK_RIGHT);
    expect(waitUntil([&] { return editor.current() == 2; }, 3000), "the arrow keys go through the frames");
    tapWith({VK_LSHIFT}, VK_RIGHT, 2);
    expect(editor.has(UIA_ButtonControlTypeId, L"Delete 3 frames"), "with Shift they choose more");
    tap(VK_DELETE);
    expect(editor.counts(all - 3), "Delete takes them out");
    tapWith({VK_LCONTROL}, 'S');
    expect(waitUntil([&] {
               try {
                   return static_cast<int>(GifFrames(file).delays().size()) == all - 3;
               } catch (const std::exception&) {
                   return false;
               }
           }, 15000),
           "Ctrl+S saves it");
    tapWith({VK_LMENU}, VK_F4);
    expect(waitUntil([&] { return !IsWindow(editor.window) || !IsWindowVisible(editor.window); }), "Alt+F4 closes it without a question");
}

// ---- The machine ----

void setScreen(DWORD width, DWORD height) {
    DEVMODEW mode{};
    mode.dmSize = sizeof mode;
    mode.dmPelsWidth = width;
    mode.dmPelsHeight = height;
    mode.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT;
    const LONG result = ChangeDisplaySettingsW(&mode, 0);
    sleepFor(1500);
    say("the screen has %d x %d%s\n", GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN),
        result == DISP_CHANGE_SUCCESSFUL ? "" : ", and this machine doesn't let it be changed");
}

// Windows has no documented way for that. This is the one that its own settings use.
bool setScaling(int percent) {
    static constexpr int Steps[] = {100, 125, 150, 175, 200, 225, 250, 300, 350, 400, 450, 500};
    UINT32 pathCount = 0;
    UINT32 modeCount = 0;
    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) != ERROR_SUCCESS || pathCount == 0) {
        return false;
    }
    std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
    std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths.data(), &modeCount, modes.data(), nullptr) != ERROR_SUCCESS) {
        return false;
    }
    struct GetScale {
        DISPLAYCONFIG_DEVICE_INFO_HEADER header;
        INT32 least;  // all three count from what Windows recommends
        INT32 now;
        INT32 most;
    } get{};
    get.header = {static_cast<DISPLAYCONFIG_DEVICE_INFO_TYPE>(-3), sizeof get, paths[0].sourceInfo.adapterId, paths[0].sourceInfo.id};
    if (DisplayConfigGetDeviceInfo(&get.header) != ERROR_SUCCESS) {
        return false;
    }
    const auto wanted = std::ranges::find(Steps, percent) - std::begin(Steps);
    const auto steps = static_cast<INT32>(wanted) + get.least;
    if (steps > get.most) {
        return false;
    }
    struct SetScale {
        DISPLAYCONFIG_DEVICE_INFO_HEADER header;
        INT32 steps;
    } set{};
    set.header = {static_cast<DISPLAYCONFIG_DEVICE_INFO_TYPE>(-4), sizeof set, paths[0].sourceInfo.adapterId, paths[0].sourceInfo.id};
    set.steps = steps;
    const bool isSet = DisplayConfigSetDeviceInfo(&set.header) == ERROR_SUCCESS;
    sleepFor(1500);
    return isSet;
}

void setDark(bool isDark) {
    const DWORD isLight = isDark ? 0 : 1;
    for (const wchar_t* const name : {L"AppsUseLightTheme", L"SystemUsesLightTheme"}) {
        RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", name, REG_DWORD, &isLight, sizeof isLight);
    }
    DWORD_PTR ignored = 0;
    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, reinterpret_cast<LPARAM>(L"ImmersiveColorSet"), SMTO_ABORTIFHUNG, 1000, &ignored);
    sleepFor(1000);
}

// Windows' own text size, until this goes. A program reads it when it starts.
class TextSize {
public:
    explicit TextSize(DWORD percent) : before_(now()) {
        RegSetKeyValueW(HKEY_CURRENT_USER, Key, Name, REG_DWORD, &percent, sizeof percent);
    }
    ~TextSize() {
        before_ ? RegSetKeyValueW(HKEY_CURRENT_USER, Key, Name, REG_DWORD, &*before_, sizeof *before_) : RegDeleteKeyValueW(HKEY_CURRENT_USER, Key, Name);
        expect(now() == before_, "the usual text size is back");
    }
    TextSize(const TextSize&) = delete;
    TextSize& operator=(const TextSize&) = delete;

    [[nodiscard]] static std::optional<DWORD> now() {
        DWORD percent = 0;
        DWORD size = sizeof percent;
        const bool isSet = RegGetValueW(HKEY_CURRENT_USER, Key, Name, RRF_RT_REG_DWORD, nullptr, &percent, &size) == ERROR_SUCCESS;
        return isSet ? std::optional(percent) : std::nullopt;
    }

private:
    static constexpr wchar_t Key[] = L"Software\\Microsoft\\Accessibility";
    static constexpr wchar_t Name[] = L"TextScaleFactor";
    std::optional<DWORD> before_;
};

// Windows' own theme "High Contrast Black", until this goes.
class HighContrast {
public:
    HighContrast() {
        before_.cbSize = sizeof before_;
        SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof before_, &before_, 0);
        scheme_ = before_.lpszDefaultScheme ? before_.lpszDefaultScheme : L"";
        std::wstring black = L"High Contrast Black";
        set(before_.dwFlags | HCF_HIGHCONTRASTON, black);
    }
    ~HighContrast() {
        set(before_.dwFlags & ~static_cast<DWORD>(HCF_HIGHCONTRASTON), scheme_);
        expect(!isOn(), "the usual theme is back");
    }
    HighContrast(const HighContrast&) = delete;
    HighContrast& operator=(const HighContrast&) = delete;

    [[nodiscard]] static bool isOn() {
        HIGHCONTRASTW now{.cbSize = sizeof now};
        return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof now, &now, 0) && (now.dwFlags & HCF_HIGHCONTRASTON) != 0;
    }

private:
    static void set(DWORD flags, std::wstring& scheme) {
        HIGHCONTRASTW wanted{.cbSize = sizeof wanted, .dwFlags = flags, .lpszDefaultScheme = scheme.data()};
        SystemParametersInfoW(SPI_SETHIGHCONTRAST, sizeof wanted, &wanted, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
        sleepFor(5000);  // Windows changes every window
    }

    HIGHCONTRASTW before_{};
    std::wstring scheme_;
};

snip::Handle startProgram(const fs::path& program, const std::wstring& words) {
    std::wstring line = L"\"" + program.wstring() + L"\" " + words;
    STARTUPINFOW how{.cb = sizeof how};
    PROCESS_INFORMATION started{};
    if (!CreateProcessW(program.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &how, &started)) {
        throw Missing("a program can't be started");
    }
    CloseHandle(started.hThread);
    return snip::Handle(started.hProcess);
}

void end(snip::Handle& process) {
    if (process) {
        TerminateProcess(process.get(), 0);
        WaitForSingleObject(process.get(), 5000);
        process.reset();
    }
}

// In a short round only the bar, the line, the card and the editor are looked at, as in high contrast and with
// larger text.
void goAllTheWay(Journey& journey, bool isShort = false) {
    wchar_t self[MAX_PATH]{};
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    std::error_code ignored;
    fs::create_directories(journey.saved, ignored);
    for (const auto& each : fs::directory_iterator(journey.saved, ignored)) {
        journey.known.insert(each.path());  // from a run before
    }
    journey.app = startProgram(journey.program, std::wstring(snip::FolderWord) + L" \"" + journey.saved.wstring() + L"\"");
    if (!expect(waitUntil([] { return snip::link::Link::find(snip::link::Role::App) != nullptr; }, 15000), "the program starts")) {
        return;
    }
    journey.clip = startProgram(self, L"clip");
    if (!expect(waitUntil([] { return seenWindow(ClipWindow) != nullptr; }, 15000), "the moving clip is there")) {
        return;
    }
    sleepFor(1500);
    journey.step("Record, and Stop on the bar", [&] { recordsWithTheMouse(journey); });
    if (isShort) {
        journey.step("Edit with the mouse", [&] { editsWithTheMouse(journey); });
        journey.step("Hide a part", [&] { hidesAPart(journey); });
        end(journey.app);
        end(journey.clip);
        return;
    }
    journey.step("Pause, Resume, and Stop with the keys", [&] { pausesAndGoesOn(journey); });
    journey.step("Cancel, and Undo", [&] { cancelsAndTakesItBack(journey); });
    journey.step("A snip while it records", [&] { takesASnipMeanwhile(journey); });
    journey.step("Drag the bar", [&] { dragsTheBar(journey); });
    if (!journey.keepsPictures) {
        journey.step("Snips, with and without a recording", [&] { slowsNoSnip(journey); });
    }
    journey.step("A card where the bar is", [&] { keepsTheCardOffTheBar(journey); });
    journey.step("Edit with the mouse", [&] { editsWithTheMouse(journey); });
    journey.step("Edit again", [&] { editsAgain(journey); });
    journey.step("Hide a part", [&] { hidesAPart(journey); });
    if (!journey.keepsPictures) {
        journey.step("Without the pointer", [&] { recordsWithoutThePointer(journey); });
    }
    journey.step("Hide the pointer", [&] { hidesThePointer(journey); });
    journey.step("Everything with the keyboard", [&] { worksWithTheKeyboard(journey); });
    DWORD code = 0;
    GetExitCodeProcess(journey.app.get(), &code);
    expect(code == STILL_ACTIVE, "the program is still there at the end");
    end(journey.app);
    end(journey.clip);
}

// ---- Trying the checks ----

class Memory final : public snip::recorder::gif::GifSink {
public:
    void append(std::span<const std::byte> bytes) override { file.insert(file.end(), bytes.begin(), bytes.end()); }
    void replaceStart(std::span<const std::byte> bytes) override { std::ranges::copy(bytes, file.begin()); }
    std::vector<std::byte> file;
};

struct MadeUp {
    double speed = 1;
    int pointerOff = 0;
    bool hasPointer = true;
    int pausedMs = 0;
    int swapped = -1;  // this frame and the one after it
    int torn = -1;     // half of this one shows the next picture already
};
// Beside the pictures of frames that are wrong, which are counted.
fs::path madeUpGif() { return pictureFolder / L"made up" / L"made up.gif"; }

// A recording as the program should make it, or with a fault that the checks have to find.
std::pair<GifFacts, std::vector<Walk::Seen>> makeUp(const MadeUp& how) {
    const Rect clip{100, 50, 100 + ClipWidth, 50 + ClipHeight};
    const Rect strip{clip.left, clip.top + PhotoHeight, clip.right, clip.bottom};
    const Image photo = photoForClip();
    const auto memory = std::make_shared<Memory>();
    snip::recorder::gif::EncodingThreads threads(4);
    snip::recorder::gif::GifEncoder encoder(ClipWidth, ClipHeight, *memory, threads);
    std::vector<Walk::Seen> seen;
    for (Time time{0}; time < 8s; time += 8ms) {
        seen.push_back({.at = 1000s + time, .corner = Walk::placeAt(strip, 1000s + time)});
    }
    Image picture(ClipWidth, ClipHeight);
    constexpr int Frames = 80;
    for (int i = 0; i < Frames; ++i) {
        const Time paused = i >= Frames / 2 ? std::chrono::milliseconds(how.pausedMs) : 0ms;
        const int shows = i == how.swapped ? i + 1 : i == how.swapped + 1 && how.swapped >= 0 ? i - 1 : i;
        const Time time = 1000s + shows * 50ms + paused;
        paintClip(picture, 0, 0, photo, i, time - 20ms);
        if (i == how.torn) {
            Image next(ClipWidth, ClipHeight);
            paintClip(next, 0, 0, photo, i + 1, time + 30ms);
            constexpr std::size_t Half = std::size_t{ClipWidth} / 4 * 4;  // in the middle of the clock
            for (std::uint32_t y = 0; y < static_cast<std::uint32_t>(ClipHeight); ++y) {
                std::ranges::copy(next.row(y).first(Half), picture.row(y).begin());
            }
        }
        if (how.hasPointer) {
            const Point at = Walk::placeAt(strip, time);
            const int left = at.x - clip.left + how.pointerOff;
            const int top = at.y - clip.top;
            fill(picture, {left, top, left + 10, top + 16}, 0xFFFFFF);
        }
        encoder.add(picture, Hundredths(static_cast<int>(i * 5 * how.speed)));
    }
    encoder.finish(Hundredths(static_cast<int>(Frames * 5 * how.speed)));
    GifFacts facts = factsOf(GifFrames(memory->file), clip, clip);
    facts.memory = memory;
    facts.file = madeUpGif();
    std::ofstream(facts.file, std::ios::binary)
        .write(reinterpret_cast<const char*>(memory->file.data()), static_cast<std::streamsize>(memory->file.size()));
    return {std::move(facts), std::move(seen)};
}

// The clip with its clock hidden, but for one frame if there is any.
std::vector<std::byte> hideTheClock(int isForgotten) {
    const Image photo = photoForClip();
    Memory memory;
    snip::recorder::gif::EncodingThreads threads(4);
    snip::recorder::gif::GifEncoder encoder(ClipWidth, ClipHeight, memory, threads);
    std::optional<Image> hidden;
    constexpr int Frames = 30;
    for (int i = 0; i < Frames; ++i) {
        Image picture(ClipWidth, ClipHeight);
        paintClip(picture, 0, 0, photo, i, 1000s + i * 50ms);
        if (!hidden) {
            hidden = snip::blurred(picture, {.area = HiddenPart, .chance = 5}, std::span(&HiddenPart, 1));
        }
        for (int y = 0; y < HiddenPart.height() && i != isForgotten; ++y) {
            std::ranges::copy(hidden->row(static_cast<std::uint32_t>(y)), picture.row(static_cast<std::uint32_t>(HiddenPart.top + y)).begin());
        }
        encoder.add(picture, Hundredths(i * 5));
    }
    encoder.finish(Hundredths(Frames * 5));
    return std::move(memory.file);
}

int tryTheChecks() {
    pictureFolder = fs::temp_directory_path() / L"GifJourney try";
    fs::create_directories(madeUpGif().parent_path());
    const Rect area{100, 50, 100 + ClipWidth, 50 + ClipHeight};
    int wrong = 0;
    const auto both = [&](const char* name, const MadeUp& how, bool clipIsRight, bool pointerIsRight) {
        say("%s\n", name);
        const auto [gif, seen] = makeUp(how);
        const bool clip = checkClip(gif, area, 4000, how.speed == 1 ? how.pausedMs : 0);
        const bool pointer = checkPointer(gif, seen);
        const bool isAsItShould = clip == clipIsRight && pointer == pointerIsRight;
        say("  %s\n", isAsItShould ? "as it should be" : "NOT as it should be");
        wrong += isAsItShould ? 0 : 1;
    };
    both("A good one", {}, true, true);
    both("One with a pause", {.pausedMs = 2000}, true, true);
    both("One that plays too slowly", {.speed = 1.1}, false, true);
    both("One whose pointer is 30 pixels off", {.pointerOff = 30}, true, false);
    both("One without a pointer", {.hasPointer = false}, true, false);
    both("One with two frames in the wrong order", {.swapped = 40}, false, true);
    const auto kept = [](const wchar_t* ending) {
        return std::ranges::count_if(fs::directory_iterator(pictureFolder), [&](const auto& each) { return each.path().extension() == ending; });
    };
    say("  %td pictures of the frames around it, and %td GIF\n", kept(L".png"), kept(L".gif"));
    wrong += kept(L".png") == 6 && kept(L".gif") == 1 ? 0 : 1;
    both("One with a frame that is torn", {.torn = 40}, false, true);
    say("  %td pictures more, and %td GIF\n", kept(L".png") - 6, kept(L".gif") - 1);
    wrong += kept(L".png") == 9 && kept(L".gif") == 2 ? 0 : 1;
    std::error_code ignored;
    fs::remove_all(pictureFolder, ignored);
    for (const int isForgotten : {-1, 17}) {
        say(isForgotten < 0 ? "One whose clock is hidden\n" : "One with a frame in which it isn't\n");
        const std::vector<std::byte> file = hideTheClock(isForgotten);
        GifFrames gif(file);
        const bool isAsItShould = checkHidden(gif) == (isForgotten < 0);
        say("  %s\n", isAsItShould ? "as it should be" : "NOT as it should be");
        wrong += isAsItShould ? 0 : 1;
    }
    say("%d of 9 not as they should be\n", wrong);
    return wrong;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {
        return 1;
    }
    const std::wstring first = argc > 1 ? argv[1] : L"";
    if (first == L"try") {
        return tryTheChecks();
    }
    if (first == L"clip") {
        // Neither where the card comes nor under the buttons for choosing an area.
        return showMovingClip(false, std::chrono::minutes(30), Point{16, 120});
    }
    if (argc < 3 || !mayPlayAPerson()) {
        std::fputs(argc < 3 ? "GifJourney <folder> <Snipping.exe> [pictures] | try\n"
                            : "This presses keys and moves the mouse, so it runs only in Windows Sandbox or on a machine of GitHub's.\n",
                   stderr);
        return 2;
    }
    Journey journey{.out = first, .program = argv[2], .keepsPictures = argc > 3 && std::wstring(argv[3]) == L"pictures"};
    std::error_code ignored;
    fs::create_directories(journey.out, ignored);
    pictureFolder = journey.out;
    _wfopen_s(&report, (journey.out / (journey.keepsPictures ? L"journey-pictures.txt" : L"journey.txt")).c_str(), L"w");
    sleepFor(3000);  // the desktop is still starting
    try {
        setScreen(1920, 1080);
        if (!journey.keepsPictures) {
            goAllTheWay(journey);
        } else {
            {
                const HighContrast theme;
                if (expect(HighContrast::isOn(), "the high contrast theme is on")) {
                    journey.look = L"high contrast 100";
                    say("---- %ls\n", journey.look.c_str());
                    goAllTheWay(journey, true);
                }
            }
            {
                constexpr DWORD Larger = 150;
                const TextSize text(Larger);
                if (expect(TextSize::now() == Larger, "the text is larger")) {
                    journey.look = L"text 150";
                    journey.pictures = 0;
                    say("---- %ls\n", journey.look.c_str());
                    goAllTheWay(journey, true);
                }
            }
            for (const int percent : {100, 150}) {
                if (!setScaling(percent) && percent != 100) {
                    say("this machine doesn't let the scaling be changed to %d %%\n", percent);
                    continue;
                }
                for (const bool isDark : {false, true}) {
                    setDark(isDark);
                    journey.look = std::wstring(isDark ? L"dark " : L"light ") + std::to_wstring(percent);
                    journey.pictures = 0;
                    say("---- %ls\n", journey.look.c_str());
                    goAllTheWay(journey);
                }
            }
        }
    } catch (const std::exception& error) {
        expect(false, error.what());
    }
    end(journey.app);
    end(journey.clip);
    say("%d failed\ndone\n", failures);
    if (report) {
        std::fclose(report);
    }
    return failures;
}

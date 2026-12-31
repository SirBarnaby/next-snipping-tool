#pragma once

#include "Hands.h"
#include "MovingClip.h"
#include "Report.h"

#include "files/Png.h"
#include "recorder/gif/GifFrames.h"
#include "win/Clock.h"

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>
#include <string>
#include <cstdio>

// Whether a GIF of the moving clip shows what was there: the clip in its place, at its speed and without
// a gap, and the pointer where the mouse was.
namespace probe {

using snip::Time;
using snip::recorder::gif::GifFrames;
namespace fs = std::filesystem;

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
                sleepFor(8);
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

inline GifFacts factsOf(GifFrames frames, const Rect& area, const Rect& clip) {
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

inline GifFacts factsOf(const fs::path& file, const Rect& area, const Rect& clip) {
    GifFacts facts = factsOf(GifFrames(file), area, clip);
    facts.file = file;
    return facts;
}

// From one frame to the next, on the clip's clock.
inline double stepMs(const FrameFacts& from, const FrameFacts& to) {
    return static_cast<double>(static_cast<std::int16_t>(to.clock.value_or(0) - from.clock.value_or(0))) * 10;
}
inline double msOf(Time time) { return std::chrono::duration<double, std::milli>(time).count(); }

// A moment on the clip's clock, which only has its lowest 16 digits.
inline std::uint32_t onTheClock(Time time) { return static_cast<std::uint32_t>(time / std::chrono::milliseconds(10)) & 0xFFFF; }

// What happened while a GIF was recorded, for a report that has to explain something.
struct Mark {
    const char* what;
    Time at;
};

inline fs::path pictureFolder;  // for frames that are wrong
inline int wrongOnes = 0;

// Frames for whoever has to find out what is wrong with them, and the GIF itself.
inline void keepFrames(const GifFacts& gif, const std::wstring& kind, std::size_t first, std::size_t end) {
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
inline void explainNoClock(const GifFacts& gif) {
    const auto found = std::ranges::find_if(gif.frames, [](const FrameFacts& frame) { return !frame.clock; });
    const auto at = static_cast<std::size_t>(found - gif.frames.begin());
    say("        the clock can't be read in frame %zu at %.2f s\n", at, msOf(found->start) / 1000);
    keepFrames(gif, L"no clock", at >= 1 ? at - 1 : 0, at + 2);
}

// The frames around one that goes back in time.
inline void explainStepBack(const GifFacts& gif, std::size_t at, const std::vector<Mark>& marks) {
    for (const Mark& mark : marks) {
        say("        %u on the clip's clock: %s\n", onTheClock(mark.at), mark.what);
    }
    for (std::size_t i = at >= 3 ? at - 3 : 0; i < std::min(at + 3, gif.frames.size()); ++i) {
        const FrameFacts& frame = gif.frames[i];
        say("        frame %zu at %.2f s shows %u%s\n", i, msOf(frame.start) / 1000, frame.clock.value_or(0), i == at ? ", which is earlier than the one before" : "");
    }
    keepFrames(gif, L"goes back", at >= 3 ? at - 3 : 0, at + 3);
}

// Size, clock and speed. `pausedMs` is what the clip's clock jumps over, because nothing was recorded.
inline bool checkClip(const GifFacts& gif, const Rect& area, double wantedMs, double pausedMs = 0, const std::vector<Mark>& marks = {}) {
    bool isRight = expect(static_cast<int>(gif.width) == area.width() && static_cast<int>(gif.height) == area.height(), "the GIF has the size of the area");
    say("        %zu frames, %u x %u, %.2f s\n", gif.frames.size(), gif.width, gif.height, msOf(gif.length) / 1000);
    const auto withClock = std::ranges::count_if(gif.frames, [](const FrameFacts& frame) { return frame.clock.has_value(); });
    isRight &= expect(!gif.frames.empty() && withClock == static_cast<std::ptrdiff_t>(gif.frames.size()), "the clip is in the right place in every frame");
    if (withClock < static_cast<std::ptrdiff_t>(gif.frames.size())) {
        explainNoClock(gif);
    }
    isRight &= expect(std::abs(msOf(gif.length) - wantedMs) < 900, "it is as long as it was recorded");
    if (gif.frames.size() < 3) {
        return expect(false, "it has more than two frames") && isRight;
    }
    double longest = 0;
    double shortest = 0;
    double clock = 0;
    std::vector<std::string> long_;
    std::size_t before = 1;  // the latest whose clock can be read
    for (std::size_t i = 2; i < gif.frames.size(); ++i) {  // the first one shows for as long as it takes
        if (!gif.frames[i].clock) {
            continue;
        }
        const double step = stepMs(gif.frames[std::exchange(before, i)], gif.frames[i]);
        if (step < 0) {
            explainStepBack(gif, i, marks);
        }
        if (step > 150) {
            char line[200];
            (void)std::snprintf(line, sizeof line, "frame %zu of %zu, %.0f ms after the start of the GIF, comes %.0f ms after the one before it", i + 1,
                                gif.frames.size(), msOf(gif.frames[i].start), step);
            long_.emplace_back(line);
        }
        longest = std::max(longest, step);
        shortest = std::min(shortest, step);
        clock += step;
    }
    const double shown = msOf(gif.frames.back().start - gif.frames[1].start);
    say("        the clip's clock went on by %.0f ms, the GIF by %.0f ms, and the largest step was %.0f ms\n", clock, shown, longest);
    for (const std::string& each : long_) {
        say("        LONG STEP: %s\n", each.c_str());
    }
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
inline bool checkPointer(const GifFacts& gif, const std::vector<Walk::Seen>& seen) {
    constexpr double LongestLag = 150;
    constexpr double Early = -30;  // the pointer of a frame can be that much older than its clip
    // From a frame to a moment, on the clip's clock.
    const auto msUntil = [](const FrameFacts& frame, Time moment) {
        return static_cast<double>(static_cast<std::int16_t>(onTheClock(moment) - *frame.clock)) * 10;
    };
    std::size_t meanwhile = 0;  // frames from while it walked. Before and after it isn't on the strip
    std::size_t with = 0;
    std::size_t inPlace = 0;
    std::vector<double> lags;
    for (const FrameFacts& frame : gif.frames) {
        if (seen.empty() || !frame.clock || msUntil(frame, seen.front().at) > Early || msUntil(frame, seen.back().at) < LongestLag) {
            continue;
        }
        ++meanwhile;
        if (!frame.pointer) {
            say("        no pointer in the frame at %.2f s, %.0f ms after the walk began\n", msOf(frame.start) / 1000, -msUntil(frame, seen.front().at));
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
        const Nearest nearest = nearestWithin(Early, LongestLag);
        if (nearest.away <= 4) {
            ++inPlace;
            lags.push_back(nearest.lag);
        } else if (with - inPlace <= 15) {
            const Nearest ever = nearestWithin(-10'000, 10'000);
            say("        at %.2f s it is at %d, %d and %d x %d large. Around then the real one was no nearer than %.0f pixels, at %d, %d. It came nearest, %.0f pixels, %.0f ms after the clip\n",
                msOf(frame.start) / 1000, frame.pointer->left, frame.pointer->top, frame.pointer->width(), frame.pointer->height(), nearest.away,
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

}  // namespace probe

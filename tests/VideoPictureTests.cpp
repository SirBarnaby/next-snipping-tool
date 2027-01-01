// What a clip is like as a video: size, times and colors. Writing the file is tested in VideoFileTests.

#include "Check.h"
#include "GifSamples.h"
#include "VideoPixels.h"
#include "recorder/Clip.h"
#include "recorder/video/VideoPicture.h"

#include <cstdint>
#include <utility>
#include <vector>

using namespace snip;
using namespace snip::recorder;
using namespace snip::recorder::video;
using namespace std::chrono_literals;
using test::farthest;
using test::plain;
using test::playedAt;

namespace {

void keepsTheSize() {
    const VideoSize usual = videoSize({.width = 640, .height = 360});
    CHECK((usual.picture == Extent{640, 360}) && usual.whole == usual.picture);
    const VideoSize odd = videoSize({.width = 641, .height = 359});
    CHECK((odd.picture == Extent{641, 359}) && (odd.whole == Extent{642, 360}));
    CHECK((videoSize({.width = 4096, .height = 2304}).picture == Extent{4096, 2304}));
}

void fitsIntoWhatWindowsCanPack() {
    // Three screens beside each other
    const VideoSize wide = videoSize({.width = 7680, .height = 1440});
    CHECK(wide.picture.width == 4096 && wide.picture.height == 768 && wide.whole == wide.picture);
    const VideoSize high = videoSize({.width = 1440, .height = 5120});
    CHECK(high.picture.height == 2304 && high.picture.width == 648);
    const VideoSize tiny = videoSize({.width = 20, .height = 15});
    CHECK((tiny.picture == Extent{80, 60}) && tiny.whole == tiny.picture);
    const VideoSize line = videoSize({.width = 3000, .height = 1});
    CHECK((line.picture == Extent{3000, 1}) && (line.whole == Extent{3000, 48}));
    const VideoSize longest = videoSize({.width = 20000, .height = 1});
    CHECK((longest.picture == Extent{4096, 1}) && (longest.whole == Extent{4096, 48}));
}

Clip clipOf(const std::vector<int>& delays) {
    Clip clip;
    for (const int delay : delays) {
        clip.frames.push_back({.picture = {}, .pointer = {}, .delay = Hundredths(delay), .marks = {}});
    }
    return clip;
}

void keepsTheTimes() {
    const Clip clip = clipOf({5, 3, 250, 100, 199, 2});
    const std::vector<VideoFrame> frames = videoFrames(clip);
    std::vector<std::size_t> shown;
    Time at{0};
    for (const VideoFrame& frame : frames) {
        CHECK(frame.start == at && frame.length > 0ms && frame.length < 2s);
        at += frame.length;
        shown.push_back(frame.frame);
    }
    CHECK(at == clip.length());
    CHECK((shown == std::vector<std::size_t>{0, 1, 2, 2, 3, 4, 5}));
    CHECK(frames[2].length == 1s && frames[3].length == 1500ms && frames[0].length == 50ms);
}

void playsBackAndForth() {
    Clip clip = clipOf({5, 6, 7});
    clip.playsBackAndForth = true;
    const std::vector<VideoFrame> frames = videoFrames(clip);
    CHECK(frames.size() == clip.playOrder().size() && frames.size() > 3);
    CHECK(frames.back().start + frames.back().length == clip.length());
}

void keepsTheColors() {
    for (const Extent size : {Extent{48, 48}, Extent{48, 720}}) {
        for (const std::uint32_t color : {0x000000U, 0xFFFFFFU, 0xFF0000U, 0x00FF00U, 0x0000FFU, 0x808080U, 0x0078D7U, 0xFFB900U}) {
            std::vector<std::byte> bytes(bytesOf(size));
            toNv12(plain(size.width, size.height, color), size, bytes);
            CHECK(farthest(playedAt(bytes, size, 11, 20), color) <= 2);
        }
    }
    // By the book black is 16 and white 235, and neither has a color.
    std::vector<std::byte> bytes(bytesOf({48, 48}));
    toNv12(plain(48, 48, 0xFFFFFF), {48, 48}, bytes);
    CHECK(bytes.front() == std::byte{235} && bytes.back() == std::byte{128});
    toNv12(plain(48, 48, 0x000000), {48, 48}, bytes);
    CHECK(bytes.front() == std::byte{16} && bytes.back() == std::byte{128});
}

void goesOnAtAnOddEdge() {
    Image picture = plain(49, 51, 0x202020);
    test::setColor(picture, 48, 50, 0xF0F0F0);  // the corner
    const Extent whole{50, 52};
    std::vector<std::byte> bytes(bytesOf(whole));
    toNv12(picture, whole, bytes);
    for (const auto& [x, y] : {std::pair{48U, 50U}, std::pair{49U, 50U}, std::pair{48U, 51U}, std::pair{49U, 51U}}) {
        CHECK(farthest(playedAt(bytes, whole, x, y), 0xF0F0F0) <= 2);
    }
    CHECK(farthest(playedAt(bytes, whole, 47, 51), 0x202020) <= 2);
    CHECK(farthest(playedAt(bytes, whole, 49, 49), 0x202020) <= 2);
}

}  // namespace

int main() {
    keepsTheSize();
    fitsIntoWhatWindowsCanPack();
    keepsTheTimes();
    playsBackAndForth();
    keepsTheColors();
    goesOnAtAnOddEdge();
    return test::checkResult();
}

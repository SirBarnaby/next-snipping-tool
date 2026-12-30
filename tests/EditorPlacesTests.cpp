#include "Check.h"
#include "recorder/editor/EditorWords.h"
#include "recorder/editor/Places.h"

#include <cmath>
#include <cstdint>
#include <optional>
#include <string>

using namespace snip::test;
using namespace snip::recorder;
using namespace snip::recorder::editor;
using snip::SaveFailure;
using Task = SaveDesk::Task;

namespace {

bool isClose(double a, double b) { return std::abs(a - b) < 1e-6; }
bool isBox(const Box& box, double left, double top, double width, double height) {
    return isClose(box.left, left) && isClose(box.top, top) && isClose(box.width, width) && isClose(box.height, height);
}

View viewOf(std::uint32_t width, std::uint32_t height, std::uint32_t percent = 100) {
    View view{.crop = {.left = 100, .top = 50, .right = 100 + width, .bottom = 50 + height}};
    view.scaleTo(percent);
    return view;
}

void showsThePictureAtItsRealSize() {
    const PicturePlace small(viewOf(200, 100), 501, 300, 1);
    CHECK(isBox(small.box(), 150, 100, 200, 100) && small.pixels().width == 200);
    // At 200% scaling the window measures in units of two pixels.
    const PicturePlace doubled(viewOf(200, 100), 501, 300, 0.5);
    CHECK(isBox(doubled.box(), 200.5, 125, 100, 50) && doubled.pixels().width == 200);
    const PicturePlace resized(viewOf(200, 100, 50), 500, 300, 1);
    CHECK(isBox(resized.box(), 200, 125, 100, 50) && isClose(resized.scale(), 0.5));
}

void fitsAPictureThatIsTooLarge() {
    const PicturePlace wide(viewOf(2000, 1000), 500, 400, 1);
    CHECK(isBox(wide.box(), 0, 75, 500, 250) && wide.pixels().height == 250);
    const PicturePlace tall(viewOf(1000, 2000), 500, 400, 1);
    CHECK(isBox(tall.box(), 150, 0, 200, 400));
    const PicturePlace none(viewOf(3000, 2), 10, 0, 1);  // while the window is being made
    CHECK(none.pixels().width >= 1 && none.pixels().height >= 1);
}

void findsRecordedPlaces() {
    const PicturePlace place(viewOf(200, 100, 50), 500, 300, 1);  // from 200, 125
    const auto point = place.toRecorded(210, 130);
    CHECK(isClose(point.x, 120) && isClose(point.y, 60));
    CHECK(isBox(place.ofRecorded({.left = 120, .top = 60, .right = 160, .bottom = 100}), 210, 130, 20, 20));
    CHECK(isBox(place.ofRecorded({.left = 80, .top = 50, .right = 300, .bottom = 150}), 190, 125, 110, 50));
}

void findsFramesInTheStrip() {
    StripPlace strip{.frames = 10, .frameWidth = 100, .before = 20, .scrolled = 0, .width = 400};
    CHECK(isClose(strip.leftOf(0), 20) && isClose(strip.leftOf(9), 920));
    CHECK(strip.firstFrom(-50) == 0 && strip.firstFrom(60) == 0 && strip.firstFrom(75) == 1 && strip.firstFrom(5000) == 9);
    CHECK(strip.lastUntil(1020) == 9 && strip.lastUntil(960) == 8 && strip.lastUntil(120) == 0 && strip.lastUntil(-9) == 0);
    strip.scrolled = 250;
    CHECK(strip.firstFrom(75) == 3 && isClose(strip.leftOf(3), 70));
    CHECK(strip.scrollSpeed(200) == 0 && strip.scrollSpeed(390) > 0 && strip.scrollSpeed(10) < 0);
    CHECK(strip.scrollSpeed(420) > strip.scrollSpeed(390) && isClose(strip.scrollSpeed(-500), strip.scrollSpeed(-48)));
}

void readsAndWritesTimes() {
    CHECK(secondsWords(Hundredths{4}, L'.') == L"0.04" && secondsWords(Hundredths{1250}, L',') == L"12,50");
    CHECK(readSeconds(L"0.04") == Hundredths{4} && readSeconds(L" 1,5 ") == Hundredths{150});
    CHECK(readSeconds(L"2") == Hundredths{200} && readSeconds(L".5") == Hundredths{50} && readSeconds(L"3.") == Hundredths{300});
    CHECK(readSeconds(L"0.045") == Hundredths{5} && readSeconds(L"0.0449") == Hundredths{4});
    CHECK(readSeconds(L"99999999999999999999") > Hundredths{65535});
    for (const wchar_t* const wrong : {L"", L" ", L".", L"abc", L"1.2.3", L"-1", L"1e3", L"0.05 s"}) {
        CHECK(!readSeconds(wrong));
    }
    for (int time = 2; time < 3000; ++time) {
        CHECK(readSeconds(secondsWords(Hundredths{time}, L',')) == Hundredths{time});
    }
}

void findsTheRightWords() {
    CHECK(framePosition(5, 8) == L"Frame 6 of 8" && frameName(5, 8, Hundredths{90}, L'.') == L"Frame 6 of 8, 0.90 seconds");
    const GifWords gif = gifWords({640, 360}, Hundredths{420}, 1'468'006, L'.');
    CHECK(gif.pixels == L"640 x 360" && gif.length == L"4.20 s" && gif.size == L"1.4 MB");
    CHECK(gif.name == L"Finished GIF, 640 by 360 pixels, 4.20 seconds, 1.4 MB");
    CHECK(titleWords(L"") == L"Edit GIF" && titleWords(L"D:\\Work\\Recording 1.gif") == L"Recording 1.gif");

    const auto save = [](std::optional<SaveFailure> why, const std::wstring& place) {
        return problemWords({.task = Task::Save, .why = why}, place);
    };
    CHECK(save(std::nullopt, L"").what == L"Couldn't save the changes." && save(std::nullopt, L"").why == L"Try again.");
    CHECK(save(SaveFailure::DiskFull, L"").why == L"The disk is full.");
    CHECK(save(SaveFailure::DriveGone, L"E:\\a.gif").why == L"Drive E: isn't connected.");
    CHECK(save(SaveFailure::DriveGone, L"").why == L"Try again.");  // nobody knows which drive
    CHECK(save(SaveFailure::FileInUse, L"E:\\a.gif").why == L"Another app is using this file.");
    CHECK(problemWords({.task = Task::Copy, .why = {}}, L"").what == L"Couldn't copy the GIF.");
}

// Around a place that is to be hidden. Only the accent color gets thicker with the scaling.
void drawsLinesThatShowOnAnything() {
    struct Scaling {
        int percent;
        int accent;  // in pixels of the screen
    };
    for (const auto& [percent, accent] : {Scaling{100, 1}, Scaling{125, 1}, Scaling{150, 2}, Scaling{200, 2}, Scaling{225, 2}, Scaling{300, 3}}) {
        const double pixel = 100.0 / percent;
        // At its real size, and fitted, where the place begins somewhere inside a pixel.
        for (const double room : {1000.0, 333.0 * pixel}) {
            const PicturePlace place({.crop = {10, 20, 650, 380}}, room, room, pixel);
            const auto lines = place.linesAround({101, 53, 307, 260});
            const Box hidden = place.ofRecorded({101, 53, 307, 260});
            const auto pixels = [&](double length) { return std::lround(length / pixel); };
            const auto isWhole = [&](double length) { return std::abs(length / pixel - std::round(length / pixel)) < 1e-6; };
            CHECK(pixels(lines[0].thickness) == 1 && pixels(lines[1].thickness) == accent && pixels(lines[2].thickness) == 1);
            Box inside = {lines[0].box.left + pixel, lines[0].box.top + pixel, lines[0].box.width - 2 * pixel, lines[0].box.height - 2 * pixel};
            CHECK(inside.left <= hidden.left + 1e-6 && inside.left > hidden.left - pixel - 1e-6);
            CHECK(inside.left + inside.width >= hidden.left + hidden.width - 1e-6 && inside.top + inside.height >= hidden.top + hidden.height - 1e-6);
            for (const BoxLine& line : lines) {
                CHECK(isWhole(line.box.left) && isWhole(line.box.top) && isWhole(line.box.width) && isWhole(line.box.height));
                CHECK(pixels(inside.left - line.box.left) == pixels(line.thickness) && pixels(line.box.width - inside.width) == 2 * pixels(line.thickness));
                CHECK(pixels(inside.top - line.box.top) == pixels(line.thickness) && pixels(line.box.height - inside.height) == 2 * pixels(line.thickness));
                inside = line.box;
            }
        }
    }
}

}  // namespace

int main() {
    showsThePictureAtItsRealSize();
    fitsAPictureThatIsTooLarge();
    findsRecordedPlaces();
    findsFramesInTheStrip();
    readsAndWritesTimes();
    findsTheRightWords();
    drawsLinesThatShowOnAnything();
    return checkResult();
}

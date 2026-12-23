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
    return {.crop = {.left = 100, .top = 50, .right = 100 + width, .bottom = 50 + height}, .percent = percent};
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

void findsTheGrip() {
    const Box frame{.left = 100, .top = 100, .width = 200, .height = 100};
    CHECK(gripAt(frame, 200, 150, 12) == CropGrip::Whole);
    CHECK(gripAt(frame, 92, 95, 12) == CropGrip::TopLeft && gripAt(frame, 305, 110, 12) == CropGrip::TopRight);
    CHECK(gripAt(frame, 200, 208, 12) == CropGrip::Bottom && gripAt(frame, 105, 150, 12) == CropGrip::Left);
    CHECK(!gripAt(frame, 80, 150, 12) && !gripAt(frame, 200, 220, 12));
    const Box tiny{.left = 100, .top = 100, .width = 8, .height = 8};
    CHECK(gripAt(tiny, 104, 104, 12) == CropGrip::Whole);  // can still be moved
    CHECK(gripAt(tiny, 109, 109, 12) == CropGrip::BottomRight && gripAt(tiny, 99, 104, 12) == CropGrip::Left);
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
    CHECK(gif.name == L"Finished GIF, 640 by 360 pixels, 4.20 s, 1.4 MB");
    CHECK(titleWords(L"") == L"Edit GIF" && titleWords(L"D:\\Work\\Recording 1.gif") == L"Recording 1.gif");

    const auto save = [](std::optional<SaveFailure> why, const std::wstring& place) {
        return problemWords({.task = Task::Save, .why = why}, place);
    };
    CHECK(save(std::nullopt, L"").what == L"Couldn't save the changes." && save(std::nullopt, L"").why.empty());
    CHECK(save(SaveFailure::DiskFull, L"").why == L"The disk is full.");
    CHECK(save(SaveFailure::DriveGone, L"E:\\a.gif").why == L"Drive E: isn't connected.");
    CHECK(save(SaveFailure::DriveGone, L"").why.empty());
    CHECK(save(SaveFailure::FileInUse, L"E:\\a.gif").why.empty());
    CHECK(problemWords({.task = Task::Copy, .why = {}}, L"").what == L"Couldn't copy the GIF. Try again.");
}

}  // namespace

int main() {
    showsThePictureAtItsRealSize();
    fitsAPictureThatIsTooLarge();
    findsRecordedPlaces();
    findsTheGrip();
    findsFramesInTheStrip();
    readsAndWritesTimes();
    findsTheRightWords();
    return checkResult();
}

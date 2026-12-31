#include "Check.h"
#include "GifSamples.h"
#include "recorder/editor/EditorModel.h"
#include "recorder/editor/EditorKeys.h"
#include "recorder/editor/EditorWords.h"
#include "recorder/editor/FrameSizes.h"
#include "editing/Magnified.h"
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

snip::editing::Framing viewOf(std::uint32_t width, std::uint32_t height, std::uint32_t percent = 100) {
    snip::editing::Framing view{.crop = {.left = 100, .top = 50, .right = 100 + width, .bottom = 50 + height}};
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

void zoomsAndMoves() {
    const auto view = viewOf(200, 100, 200);  // recorded 200 x 100 from 100, 50, and the GIF is twice as large
    const PicturePlace fit(view, 300, 300, 1);
    CHECK(fit.percent() == 75 && fit.hasRoom() && fit.times() == 1 && fit.nextPercent(true) == 100 && fit.nextPercent(false) == 50);

    // The place under the pointer stays under it.
    const Mask::Point under = fit.toRecorded(60, 100);
    const Zoom zoom = fit.zoomedAt(60, 100, 400);
    const PicturePlace large(view, 300, 300, 1, zoom);
    CHECK(large.percent() == 400 && large.times() == 4 && large.made() == Extent(400, 200) && large.pixels() == Extent(1600, 800) && !large.hasRoom());
    const Mask::Point now = large.toRecorded(60, 100);
    CHECK(std::abs(now.x - under.x) < 0.2 && std::abs(now.y - under.y) < 0.2);
    CHECK(large.nextPercent(true) == 600 && large.nextPercent(false) == 300);

    // Only what is in view gets enlarged, and it lies where all of it would.
    const auto part = large.inView(16);
    CHECK(part.area.width() >= 332 / 4 && part.area.width() <= 332 / 4 + 2 && part.area.height() <= 332 / 4 + 2);
    CHECK(isClose(part.box.left, large.box().left + part.area.left * 4) && isClose(part.box.width, part.area.width() * 4));
    CHECK(part.box.left <= -16 + 1e-6 || part.area.left == 0);

    // It goes with the hand, but no further than its edges.
    const PicturePlace moved(view, 300, 300, 1, large.moved(-40, -8));
    CHECK(isClose(moved.box().left, large.box().left - 40) && isClose(moved.box().top, large.box().top - 8));
    const PicturePlace corner(view, 300, 300, 1, large.moved(-1e6, 1e6));
    CHECK(isClose(corner.box().left, 300 - 1600) && isClose(corner.box().top, 0));
    CHECK(corner.inView(0).area == Area(325, 0, 400, 75));

    // In one direction there can be room enough.
    const PicturePlace low(viewOf(2000, 10), 500, 400, 0.5, {.percent = 100, .middle = {.x = 600, .y = 0}});
    CHECK(isBox(low.box(), 0, 197.5, 1000, 5) && low.inView(0).area == Area(0, 0, 1000, 10));
    const PicturePlace largest(view, 300, 300, 1, {.percent = 800});
    CHECK(largest.nextPercent(true) == 800 && PicturePlace(view, 300, 300, 1, {.percent = 10}).nextPercent(false) == 10);
}

void magnifiesAPart() {
    snip::test::Random random(5);
    const snip::Image picture = paint(20, 10, [&](auto, auto) { return random.color(); });
    const snip::Image large = snip::editing::magnified(picture, {.left = 3, .top = 2, .right = 9, .bottom = 7}, 4);
    CHECK(large.width() == 24 && large.height() == 20);
    for (std::uint32_t y = 0; y < 20; ++y) {
        for (std::uint32_t x = 0; x < 24; ++x) {
            CHECK(colorAt(large, x, y) == colorAt(picture, 3 + x / 4, 2 + y / 4));
        }
    }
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
    Clip clip;
    clip.view.crop = {.left = 0, .top = 0, .right = 640, .bottom = 360};
    clip.frames.resize(84, {.picture = {}, .pointer = {}, .delay = Hundredths{5}});
    const GifWords gif = gifWords(clip, 1'468'006, L'.');
    CHECK(gif.pixels == L"640 x 360" && gif.length == L"4.20 s" && gif.size == L"1.4 MB" && gif.rate == L"20 fps");
    CHECK(gif.frames == L"84 frames" && gif.colors == L"256 colors");
    CHECK(gif.name == L"Finished GIF, 640 by 360 pixels, 84 frames, 4.20 seconds, 1.4 MB");
    clip.view.colors = {.mode = ColorMode::Monochrome, .most = 64};
    CHECK(gifWords(clip, 1, L'.').colors == L"2 colors");
    CHECK(recordedSizeWords(1'468'006, 2'516'582, L'.') == L"(2.4 MB as recorded)" && recordedSizeWords(1'468'006, 1'468'010, L'.').empty());
    CHECK(chosenWords(1, std::nullopt, L'.') == L"1 chosen" && chosenWords(3, 264'192, L'.') == L"3 chosen, 258 KB");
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

void readsAndWritesSettings() {
    CHECK(valueWords(Setting::Rate, 20, L'.') == L"20 fps" && valueWords(Setting::Speed, 150, L'.') == L"150%");
    CHECK(valueWords(Setting::Delay, 5, L',') == L"0,05 s" && valueWords(Setting::Width, 540, L'.') == L"540");
    CHECK(valueWords(Setting::Repeats, 0, L'.') == L"Forever" && valueWords(Setting::Repeats, 1, L'.') == L"Once" && valueWords(Setting::Repeats, 3, L'.') == L"3 times");
    CHECK(valueWords(Setting::Colors, static_cast<int>(ColorMode::Grayscale), L'.') == L"Grayscale");
    CHECK(valueWords(Setting::Dithering, static_cast<int>(Dithering::Pattern), L'.') == L"Pattern");
    CHECK(readValue(Setting::Rate, L"25") == 25 && readValue(Setting::Rate, L" 25 fps") == 25 && readValue(Setting::Speed, L"99.6%") == 100);
    CHECK(readValue(Setting::Brightness, L"-12") == -12 && readValue(Setting::Width, L"99999999999") == 100'000'000);
    CHECK(readValue(Setting::Delay, L"0,1") == 10 && readValue(Setting::Delay, L"0.25 s") == 25 && !readValue(Setting::Delay, L"long"));
    for (const wchar_t* const wrong : {L"", L"  ", L"-", L"fps", L"Forever"}) {
        CHECK(!readValue(Setting::Rate, wrong));
    }
    // What stands in a box can be read again, and every list holds only what is possible.
    Clip clip;
    clip.store = std::make_shared<PictureStore>(640, 360);
    clip.view.crop = clip.store->area();
    clip.frames.resize(2);
    const EditorModel model(clip);
    for (int i = 0; i <= static_cast<int>(Setting::KeptPicture); ++i) {
        const auto setting = static_cast<Setting>(i);
        const auto [least, most] = model.limits(setting);
        CHECK(!text(wordsOf(setting).label).empty() && !text(wordsOf(setting).name).empty());
        for (const std::int32_t value : usualValues(setting)) {
            CHECK(value >= least && value <= most && !valueWords(setting, value, L'.').empty());
            const auto read = readValue(setting, valueWords(setting, value, L'.'));
            CHECK(!read || read == value || setting == Setting::Colors);  // "256 fixed colors" isn't typed
        }
    }
    CHECK(colorWords(0x0078D7) == L"#0078D7" && readColor(L"#0078d7") == 0x0078D7U && readColor(L" 07D") == 0x0077DDU);
    for (const wchar_t* const wrong : {L"", L"#", L"#12345", L"#1234567", L"red"}) {
        CHECK(!readColor(wrong));
    }
}

// Around a place that is to be hidden. Only the accent color gets thicker with the scaling.
void stepsThroughValues() {
    CHECK(stepFrom(Setting::Rate, 20, true) == 5 && stepFrom(Setting::Rate, 20, false) == -5);
    CHECK(stepFrom(Setting::Rate, 23, true) == 2 && stepFrom(Setting::Rate, 23, false) == -3);
    CHECK(stepFrom(Setting::Rate, 50, true) == 0 && stepFrom(Setting::Rate, 5, false) == 0 && stepFrom(Setting::Rate, 3, true) == 2);
    CHECK(stepFrom(Setting::Scale, 100, true) == 5 && stepFrom(Setting::Delay, 4, false) == -1);
}

// The sizes are those of the GIF that was written last, until there is another one.
void knowsTheSizeOfEachFrame() {
    Clip clip;
    for (int i = 0; i < 4; ++i) {
        clip.frames.push_back({.picture = std::make_shared<const StoredPicture>()});
    }
    FrameSizes sizes;
    CHECK(sizes.follow(clip, nullptr) && !sizes.of(0) && sizes.share(0) == 0 && !sizes.of({{.first = 0, .count = 2}}));
    const auto known = std::make_shared<const FinishedGif::Known>(FinishedGif::Known{.clip = clip, .written = {.frameBytes = {9000, 100, 0, 400}, .palette = nullptr}});
    CHECK(sizes.follow(clip, known) && !sizes.follow(clip, known) && !sizes.areOld());
    CHECK(sizes.of(2) == 0 && sizes.share(2) == 0 && sizes.share(0) == 1 && sizes.share(1) == 0.25 && sizes.share(3) == 1);
    CHECK(sizes.of({{.first = 0, .count = 2}, {.first = 3}}) == 9500 && !sizes.of(4));

    Clip next = clip;
    next.frames.erase(next.frames.begin());
    next.frames.push_back({.picture = std::make_shared<const StoredPicture>()});
    CHECK(sizes.follow(next, known) && sizes.areOld() && sizes.of(0) == 100 && sizes.of(2) == 400 && !sizes.of(3));
    CHECK(sizes.of({{.first = 0, .count = 3}}) == 500 && !sizes.of({{.first = 2, .count = 2}}));
}

void saysTheKeysThatWork() {
    CHECK(keyWords(Command::Undo) == L"Ctrl+Z" && keyWords(Command::CopyGif) == L"Ctrl+Shift+C" && keyWords(Command::Delete) == L"Delete");
    CHECK(keyWords(Command::DeleteBefore) == L"Ctrl+Backspace" && keyWords(Command::Reverse).empty() && keyWords(Tool::Crop) == L"C");
    CHECK(commandOf({.key = 'Z', .ctrl = true, .shift = true}) == Command::Redo && commandOf({.key = 'Y', .ctrl = true}) == Command::Redo);
    CHECK(!commandOf({.key = 'Z'}) && toolOf({.key = 'Z'}) == Tool::Zoom && !toolOf({.key = 'Z', .shift = true}) && !toolOf({.key = 'Q'}));
    CHECK(tipWords(L"Undo", L"Ctrl+Z") == L"Undo (Ctrl+Z)" && tipWords(L"Reverse", {}) == L"Reverse");
}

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
            for (const snip::editing::BoxLine& line : lines) {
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
    zoomsAndMoves();
    magnifiesAPart();
    findsRecordedPlaces();
    findsFramesInTheStrip();
    readsAndWritesTimes();
    findsTheRightWords();
    readsAndWritesSettings();
    stepsThroughValues();
    knowsTheSizeOfEachFrame();
    saysTheKeysThatWork();
    drawsLinesThatShowOnAnything();
    return checkResult();
}

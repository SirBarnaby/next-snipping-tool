// How a snip looks with what is drawn on it: in the file, and on the way there in the window.

#include "Check.h"
#include "DrawSamples.h"
#include "files/Png.h"
#include "ui/Sample.h"

#include <array>
#include <chrono>
#include <cstdio>

using namespace snip;
using namespace snip::draw;
using namespace snip::test;

namespace {

Sheet sheetWith(marks::Marks marks, const Rect& crop) { return {.marks = std::move(marks), .framing = {.crop = recorder::asArea(crop)}}; }

Image withLine(const Image& picture, const Strokes& strokes, const Rect& crop) {
    return SheetPainter(picture).drawn(sheetWith({marks::markOf(*begin(strokes))}, crop));
}

void drawsIntoThePicture() {
    const Image white = plain(200, 100);
    const Rect whole{0, 0, 200, 100};
    const Image drawn = withLine(white, line(50), whole);
    CHECK(pixel(drawn, 100, 50) == 0xFFFF0000 && pixel(drawn, 100, 20) == White && pixel(drawn, 5, 50) == White);
    // Only the part that stays, and everything on it still in its place
    const Image part = withLine(white, line(50), {90, 40, 150, 95});
    CHECK(part.width() == 60 && part.height() == 55);
    CHECK(pixel(part, 10, 10) == 0xFFFF0000 && pixel(part, 10, 40) == White);

    // What is written under the highlighter can still be read.
    const Image black = withLine(plain(200, 100, 0xFF000000), line(50, Yellow, true), whole);
    CHECK((pixel(black, 100, 50) >> 16 & 0xFF) < 0x80);

    // Outside a freeform snip it stays see-through, and half see-through at the edge.
    Image shape = plain(200, 100, 0x00000000);
    const std::uint32_t edge = 0x80204060;
    std::memcpy(shape.pixels().data() + 3 * Image::BytesPerPixel, &edge, sizeof edge);
    const Image freeform = withLine(shape, line(50), whole);
    CHECK(pixel(freeform, 100, 50) == 0xFFFF0000 && pixel(freeform, 100, 10) == 0);
    CHECK(pixel(freeform, 3, 0) >> 24 == 0x80 && (pixel(freeform, 3, 0) >> 8 & 0xFF) - 0x3F <= 2);
}

// Turned, half as large, and with a border around that.
void finishesThePicture() {
    const Image white = plain(200, 100);
    marks::Mark box{.id = 1, .style = {.color = 0xFF0000, .width = 6}, .what = marks::Shape{.kind = marks::Shape::Kind::Box, .from = {20, 60}, .to = {80, 140}}};
    Sheet sheet = sheetWith({box}, {0, 0, 100, 200});
    sheet.turns = 1;
    sheet.framing.size = Extent{.width = 50, .height = 100};
    sheet.border = {.width = 4, .color = 0x0000FF};
    const Image drawn = SheetPainter(white).drawn(sheet);
    CHECK((Extent{drawn.width(), drawn.height()} == finishedSize(sheet)) && drawn.width() == 58 && drawn.height() == 108);
    CHECK(pixel(drawn, 1, 50) == 0xFF0000FF && pixel(drawn, 57, 107) == 0xFF0000FF && pixel(drawn, 6, 6) == White);
    CHECK(redIn(drawn, {12, 36, 17, 72}) > 60 && redIn(drawn, {20, 40, 38, 68}) == 0);
}

// Whatever a pen of Windows has drawn looks the same when it is made again from its mark.
void keepsItsStrokesAsTheyAre() {
    inking::InkDrawingAttributes pencil = inking::InkDrawingAttributes::CreateForPencil();
    pencil.Color(Red);
    pencil.Size({12, 12});
    inking::InkDrawingAttributes highlighter;
    highlighter.Color(Yellow);
    highlighter.Size({6, 18});
    highlighter.PenTip(inking::PenTipShape::Rectangle);
    highlighter.DrawAsHighlighter(true);
    inking::InkDrawingAttributes pen;
    pen.Color(Red);
    pen.Size({5, 5});
    pen.FitToCurve(true);
    for (const inking::InkDrawingAttributes& how : {pen, pencil, highlighter}) {
        inking::InkStrokeBuilder builder;
        builder.SetDefaultDrawingAttributes(how);
        const auto points = winrt::single_threaded_vector<inking::InkPoint>();
        for (int i = 0; i <= 12; ++i) {
            points.Append(inking::InkPoint({20 + 12.0f * static_cast<float>(i), i % 2 == 0 ? 30.0f : 70.5f}, 0.2f + 0.05f * static_cast<float>(i)));
        }
        const marks::Mark mark = marks::markOf(builder.CreateStrokeFromInkPoints(points, winrt::Windows::Foundation::Numerics::float3x2::identity()));
        marks::Mark again = marks::markOf(marks::strokeOf(std::get<marks::Ink>(mark.what)));
        // Whoever paints it knows these two from the mark.
        again.style = mark.style;
        std::get<marks::Ink>(again.what).pen.kind = std::get<marks::Ink>(mark.what).pen.kind;
        const Rect whole{0, 0, 200, 100};
        const Image white = plain(200, 100);
        const Image once = SheetPainter(white).drawn(sheetWith({mark}, whole));
        const Image twice = SheetPainter(white).drawn(sheetWith({again}, whole));
        CHECK(std::ranges::equal(once.pixels(), twice.pixels()) && !std::ranges::equal(once.pixels(), white.pixels()));
    }
}

// The picture in the window goes on from what it had, and has to come out as the file does.
void showsWhatItSaves() {
    const Rect whole{0, 0, 300, 160};
    const Image page = ui::samplePage(300, 160);
    SheetPainter painter(page);
    const marks::Mark words = painter.measured({.id = 1, .style = {.color = 0xE61B1B, .width = 48}, .what = marks::Words{.at = {40, 10}, .text = L"just\njoin", .room = 260}});
    const marks::Mark box{.id = 2, .style = {.color = 0x0063B1, .width = 5}, .what = marks::Shape{.kind = marks::Shape::Kind::Box, .from = {60, 20}, .to = {200, 90}}};
    marks::Mark marker = marks::markOf(*begin(line(80, Yellow, true)));
    marker.id = 3;
    const marks::Mark blur{.id = 4, .what = marks::Shape{.kind = marks::Shape::Kind::Blur, .from = {30, 0}, .to = {120, 70}, .chance = 5}};
    const marks::Mark dim{.id = 5, .style = {.opacity = 60}, .what = marks::Shape{.kind = marks::Shape::Kind::Dim, .from = {20, 5}, .to = {220, 120}}};
    const auto isSame = [&](const marks::Marks& marks) {
        return std::ranges::equal(painter.shown(0, marks).pixels(), SheetPainter(page).drawn(sheetWith(marks, whole)).pixels());
    };
    CHECK(isSame({words}) && isSame({words, blur}) && isSame({words, blur, marker}) && isSame({words, blur, marker, box}));
    CHECK(isSame({words, marker, box}) && isSame({}) && isSame({box, words}));
    CHECK(isSame({dim, box, words}) && isSame({dim, box, blur}) && isSame({box, blur}));
    CHECK(redIn(painter.drawn(sheetWith({words}, whole)), {30, 0, 40, 160}) > 0);  // a j reaches to the left of its own place
}

// Nothing of what lies under it can be seen, and what is drawn later lies on it.
void blursForGood() {
    const Rect whole{0, 0, 400, 200};
    const Rect hidden{100, 20, 300, 100};
    const Image page = plain(400, 200);
    SheetPainter painter(page);
    marks::Mark under = marks::markOf(*begin(line(50, Red, false, 20, 380)));
    under.id = 1;
    const marks::Mark blur{.id = 2, .what = marks::Shape{.kind = marks::Shape::Kind::Blur, .from = {100, 20}, .to = {300, 100}, .chance = 9}};
    marks::Mark over = marks::markOf(*begin(line(80, Red, false, 20, 380)));
    over.id = 3;
    Image result = painter.drawn(sheetWith({under, blur}, whole));
    CHECK(redIn(result, hidden) == 0 && redIn(result, {20, 45, 100, 55}) > 700 && redIn(result, {300, 45, 380, 55}) > 700);
    result = painter.drawn(sheetWith({under, blur, over}, whole));
    CHECK(redIn(result, {100, 75, 300, 85}) > 1700);
}

void saysHowQuickItIs() {
    using Clock = std::chrono::steady_clock;
    const auto ms = [](Clock::time_point from) { return std::chrono::duration<double, std::milli>(Clock::now() - from).count(); };
    for (const auto& [width, height] : {std::pair{1920u, 1080u}, std::pair{3840u, 2160u}}) {
        const Image page = ui::samplePage(width, height);
        const auto start = Clock::now();
        const Image drawn = withLine(page, line(50), {0, 0, static_cast<int>(width), static_cast<int>(height)});
        const double inked = ms(start);
        const auto size = files::toPng(drawn).size();
        std::printf("%u x %u: drawn after %.0f ms, packed after %.0f ms, %zu KB\n", width, height, inked, ms(start), size / 1024);
    }
}

}  // namespace

int main() {
    const controls::Controls controls;
    drawsIntoThePicture();
    finishesThePicture();
    keepsItsStrokesAsTheyAre();
    showsWhatItSaves();
    blursForGood();
    saysHowQuickItIs();
    controls::Controls::endProcess(snip::test::checkResult());
}

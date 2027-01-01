// What can lie on a picture: where it is, how it is taken hold of, and how it is laid over what is there.

#include "Check.h"
#include "marks/Grip.h"
#include "marks/Mark.h"
#include "marks/MarkPicture.h"

#include <algorithm>
#include <cstring>
#include <memory>
#include <stdexcept>

using namespace snip;
using namespace snip::marks;

namespace {

Mark shape(Shape::Kind kind, Point from, Point to, int width = 4) {
    return {.id = 1, .style = {.color = 0xFF0000, .fill = std::nullopt, .opacity = 100, .width = width, .corner = 0}, .what = Shape{.kind = kind, .from = from, .to = to}};
}

Mark line(std::vector<InkSpot> spots, float width = 4) {
    return {.id = 2, .style = {}, .what = inkOf(std::move(spots), {.width = width, .height = width})};
}

Mark words(Point at, Size taken, int font = 20) {
    return {.id = 3, .style = {.color = 0, .fill = std::nullopt, .opacity = 100, .width = font, .corner = 0}, .what = Words{.at = at, .text = L"Click here", .room = 300, .taken = taken}};
}

const Shape& asShape(const Mark& mark) { return std::get<Shape>(mark.what); }

void knowsWhereItIs() {
    CHECK((frameOf(shape(Shape::Kind::Arrow, {100, 50}, {20, 80})) == Rect{20, 50, 100, 80}));
    CHECK((frameOf(line({{.x = 10.5f, .y = 20}, {.x = 30, .y = 5.2f}})) == Rect{10, 5, 30, 20}));
    CHECK((frameOf(words({7, 8}, {100, 24})) == Rect{7, 8, 107, 32}));
    const Mark step{.id = 4, .style = {.width = 20}, .what = Step{.at = {50, 50}, .number = 3}};
    CHECK((frameOf(step) == Rect{32, 32, 68, 68}));
    CHECK((frameOf(moved(step, -10, 5)) == Rect{22, 37, 58, 73}));
    CHECK((frameOf(moved(line({{.x = 10, .y = 20}, {.x = 30, .y = 5}}), 100, 1)) == Rect{110, 6, 130, 21}));
    CHECK((frameOf(line({})) == Rect{}));

    // With its pen, and an arrow with its head.
    CHECK((touchedBy(shape(Shape::Kind::Box, {10, 10}, {20, 30})) == Rect{4, 4, 26, 36}));
    CHECK(touchedBy(shape(Shape::Kind::Arrow, {0, 50}, {100, 50})).height() > 20);
    CHECK((touchedBy(line({{.x = 10, .y = 20}}, 6)) == Rect{5, 15, 15, 25}));
}

void drawsShapes() {
    const auto arrow = lineOf({.kind = Shape::Kind::Arrow, .from = {0, 0}, .to = {100, 0}}, 4);
    CHECK(arrow.size() == 5 && arrow[1].x == 100 && arrow[2].x < 90 && arrow[2].y == -arrow[4].y);
    CHECK(lineOf({.kind = Shape::Kind::Box, .from = {0, 0}, .to = {10, 0}}, 4).empty());
    CHECK(lineOf({.kind = Shape::Kind::Line, .from = {3, 3}, .to = {3, 3}}, 4).empty());
    CHECK(isFlat({.kind = Shape::Kind::Box, .to = {0, 10}}) && !isFlat({.kind = Shape::Kind::Arrow, .to = {0, 10}}) && isFlat({.kind = Shape::Kind::Ellipse}));
    CHECK((evenLine({0, 0}, {100, 9}) == Point{100, 0}) && (evenLine({0, 0}, {-50, 48}) == Point{-49, 49}));
    CHECK((evenBox({10, 10}, {40, 0}) == Point{40, -20}));
}

void isTakenWhereItIsPainted() {
    const Mark arrow = shape(Shape::Kind::Arrow, {0, 0}, {100, 100});
    CHECK(isNear(arrow, 50, 50, 4) && isNear(arrow, 54, 50, 4) && !isNear(arrow, 70, 50, 4));
    Mark box = shape(Shape::Kind::Box, {0, 0}, {100, 60});
    CHECK(isNear(box, 1, 30, 4) && isNear(box, 104, 63, 4) && !isNear(box, 50, 30, 4));
    box.style.fill = 0xFFFFFF;
    CHECK(isNear(box, 50, 30, 4));
    Mark circle = shape(Shape::Kind::Ellipse, {0, 0}, {100, 60});
    CHECK(isNear(circle, 50, 0, 4) && isNear(circle, 100, 30, 4) && !isNear(circle, 50, 30, 4) && !isNear(circle, 0, 0, 4));
    circle.style.fill = 0;
    CHECK(isNear(circle, 50, 30, 4) && !isNear(circle, 0, 0, 4));
    const Mark pen = line({{.x = 0, .y = 0}, {.x = 100, .y = 0}, {.x = 100, .y = 100}}, 10);
    CHECK(isNear(pen, 50, 8, 4) && isNear(pen, 100, 100, 4) && !isNear(pen, 50, 50, 4));
    CHECK(isNear(words({0, 0}, {100, 24}), 50, 12, 0) && !isNear(words({0, 0}, {100, 24}), 50, 40, 4));
}

void hasHandles() {
    const Mark arrow = shape(Shape::Kind::Arrow, {10, 20}, {100, 120});
    CHECK((handlesOf(arrow) == std::vector<Handle>{{Grip::Start, {10, 20}}, {Grip::End, {100, 120}}}));
    CHECK(handleAt(arrow, 98, 125, 6) == Grip::End && !handleAt(arrow, 50, 60, 6));
    const Mark box = shape(Shape::Kind::Box, {100, 60}, {0, 0});  // drawn from the lower right
    CHECK(handlesOf(box).size() == 8 && handleAt(box, 2, 2, 6) == Grip::TopLeft && handleAt(box, 100, 32, 6) == Grip::Right);
    CHECK(handlesOf(words({0, 0}, {100, 24})).size() == 6);
    // On something tiny the nearest one counts.
    CHECK(handleAt(shape(Shape::Kind::Box, {0, 0}, {6, 6}), 6, 6, 6) == Grip::BottomRight);
}

void isDragged() {
    using enum Grip;
    const Mark arrow = shape(Shape::Kind::Arrow, {10, 20}, {100, 120});
    CHECK((asShape(dragged(arrow, End, 5, -5)).to == Point{105, 115}) && (asShape(dragged(arrow, End, 5, -5)).from == Point{10, 20}));
    CHECK((asShape(dragged(arrow, Start, 0, 100, true)).from == Point{10, 120}));
    CHECK((asShape(dragged(arrow, Whole, 7, 3, true)).from == Point{17, 20}));

    const Mark box = shape(Shape::Kind::Box, {0, 0}, {100, 60});
    CHECK((frameOf(dragged(box, Right, 20, 99)) == Rect{0, 0, 120, 60}));
    CHECK((frameOf(dragged(box, TopLeft, -10, -20)) == Rect{-10, -20, 100, 60}));
    CHECK((frameOf(dragged(box, Left, 130, 0)) == Rect{100, 0, 130, 60}));  // over the other side
    CHECK((frameOf(dragged(box, BottomRight, 20, 0, true)) == Rect{0, 0, 120, 120}));
    // One pixel is left, on the side where it was.
    CHECK((frameOf(dragged(box, Right, -100, 0)) == Rect{0, 0, 1, 60}) && (frameOf(dragged(box, TopLeft, 100, 60)) == Rect{99, 59, 100, 60}));
    CHECK(!isFlat(asShape(dragged(arrow, End, -90, -100))) && (asShape(dragged(arrow, End, -90, -100)).from == Point{10, 20}));

    const Mark pen = line({{.x = 0, .y = 0}, {.x = 100, .y = 50}});
    CHECK((frameOf(dragged(pen, BottomRight, 100, 50)) == Rect{0, 0, 200, 100}));
    CHECK((frameOf(dragged(pen, TopLeft, 50, 0)) == Rect{50, 0, 100, 50}));
    CHECK((frameOf(dragged(moved(pen, 10, 10), Right, 100, 0)) == Rect{10, 10, 210, 60}));
    CHECK((frameOf(dragged(pen, Right, -500, 0)) == Rect{0, 0, 2, 50}));
    CHECK((frameOf(dragged(dragged(pen, Right, -500, 0), Right, 98, 0)) == Rect{0, 0, 100, 50}));
    CHECK((frameOf(dragged(pen, BottomRight, 100, 0, true)) == Rect{0, 0, 200, 100}));
    const Mark upright = line({{.x = 5, .y = 0}, {.x = 5, .y = 50}});
    CHECK((frameOf(dragged(upright, Right, 40, 0)) == Rect{5, 0, 5, 50}));  // a line without any width has none to grow

    const Mark text = words({10, 10}, {100, 24}, 20);
    const Mark larger = dragged(text, BottomRight, 0, 24);
    CHECK(larger.style.width == 40 && (frameOf(larger) == Rect{10, 10, 210, 58}) && std::get<Words>(larger.what).room == 600);
    CHECK((frameOf(dragged(text, TopLeft, 0, 12)) == Rect{60, 22, 110, 34}));
    CHECK(std::get<Words>(dragged(text, Right, -40, 0).what).room == 60);
    CHECK(std::get<Words>(dragged(text, Left, 40, 0).what).at.x == 50);
    CHECK(dragged(text, BottomRight, 0, -500).style.width == SmallestFont);

    const Mark step{.id = 4, .style = {.width = 20}, .what = Step{.at = {50, 50}, .number = 3}};
    CHECK(dragged(step, BottomRight, 18, 0).style.width == 40 && dragged(step, TopLeft, -18, 0).style.width == 40);
}

void holdsAnotherPicture() {
    using enum Grip;
    const Mark logo{.id = 5, .style = {.width = 30}, .what = Photo{.picture = std::make_shared<const Image>(200, 100), .place = {10, 20, 110, 70}}};
    CHECK((frameOf(logo) == Rect{10, 20, 110, 70}) && touchedBy(logo) == frameOf(logo) && handlesOf(logo).size() == 8);
    CHECK(isNear(logo, 60, 40, 4) && !isNear(logo, 120, 40, 4) && (frameOf(moved(logo, 5, -20)) == Rect{15, 0, 115, 50}));

    // Its corners keep the proportions, its sides and Shift don't.
    CHECK((frameOf(dragged(logo, BottomRight, 100, 50)) == Rect{10, 20, 210, 120}) && (frameOf(dragged(logo, TopLeft, -100, -50)) == Rect{-90, -30, 110, 70}));
    CHECK((frameOf(dragged(logo, BottomRight, 100, 0)) == Rect{10, 20, 190, 110}));
    CHECK((frameOf(dragged(logo, BottomRight, 100, 0, true)) == Rect{10, 20, 210, 70}) && (frameOf(dragged(logo, Right, 20, 90)) == Rect{10, 20, 130, 70}));
    CHECK((frameOf(dragged(logo, TopRight, -900, 900)) == Rect{10, 69, 11, 70}) && (frameOf(dragged(logo, Left, 900, 0)) == Rect{109, 20, 110, 70}));
    CHECK((frameOf(sized(logo, 50, 50)) == Rect{10, 20, 60, 45}) && (frameOf(sized(logo, 100, 100)) == Rect{10, 20, 210, 120}));
    CHECK(std::get<Photo>(dragged(logo, BottomRight, -90, -45).what).picture == std::get<Photo>(logo.what).picture);  // so nothing is lost

    const Mark aside = turned(logo, 200);
    CHECK((frameOf(aside) == Rect{130, 10, 180, 110}) && std::get<Photo>(aside.what).turns == 1);
    CHECK(turned(turned(turned(aside, 300), 200), 300) == logo);
}

Image filled(std::uint32_t width, std::uint32_t height, std::uint32_t color) {
    Image image(width, height);
    for (std::size_t i = 0; i < image.pixels().size(); i += Image::BytesPerPixel) {
        std::memcpy(&image.pixels()[i], &color, sizeof color);
    }
    return image;
}
std::uint32_t colorAt(const Image& image, std::uint32_t x, std::uint32_t y) {
    std::uint32_t color = 0;
    std::memcpy(&color, &image.row(y)[x * Image::BytesPerPixel], sizeof color);
    return color;
}
void put(Image& image, std::uint32_t x, std::uint32_t y, std::uint32_t color) { std::memcpy(&image.row(y)[x * Image::BytesPerPixel], &color, sizeof color); }

void liesOverAPicture() {
    Image painted(100, 80);
    for (std::uint32_t x = 20; x < 90; ++x) {
        put(painted, x, 10, 0xFF0000FF);
        put(painted, x, 60, 0xFF0000FF);
    }
    put(painted, 5, 30, 0x80008000);  // half of a green
    const MarkPicture mark({200, 100}, painted);
    CHECK((mark.place() == Rect{205, 110, 290, 161}) && mark.runs().size() == 3 && !mark.isHighlighter());

    Image picture = filled(150, 150, 0xFFFFFFFF);
    mark.draw(picture, {180, 90}, {0, 0, 1000, 1000});
    CHECK(colorAt(picture, 40, 20) == 0xFF0000FF && colorAt(picture, 39, 20) == 0xFFFFFFFF && colorAt(picture, 109, 70) == 0xFF0000FF);
    CHECK(colorAt(picture, 25, 40) == 0xFF7FFF7F);
    // Only in that part, and never beside the picture.
    picture = filled(150, 150, 0xFFFFFFFF);
    mark.draw(picture, {180, 90}, {250, 0, 260, 120});
    CHECK(colorAt(picture, 69, 20) == 0xFFFFFFFF && colorAt(picture, 70, 20) == 0xFF0000FF && colorAt(picture, 80, 20) == 0xFFFFFFFF && colorAt(picture, 75, 70) == 0xFFFFFFFF);
    mark.draw(picture, {280, 155}, {0, 0, 1000, 1000});
    mark.draw(picture, {1000, 1000}, {0, 0, 5000, 5000});
    CHECK(colorAt(picture, 9, 5) == 0xFF0000FF);

    CHECK(MarkPicture({5, 5}, Image(10, 10)).place().empty() && MarkPicture().bytes() == 0);
}

void highlights() {
    const MarkPicture mark({0, 0}, filled(4, 1, 0xFF000000), 0xFFFF00);
    Image picture(4, 1);
    put(picture, 0, 0, 0xFFFFFFFF);
    put(picture, 1, 0, 0xFF000000);  // stays readable
    put(picture, 2, 0, 0xFF3366CC);
    mark.draw(picture, {}, picture.whole());
    CHECK(colorAt(picture, 0, 0) == 0xFFFFFF00 && colorAt(picture, 1, 0) == 0xFF000000 && colorAt(picture, 2, 0) == 0xFF336600);
    // Twice is no darker than once.
    mark.draw(picture, {}, picture.whole());
    CHECK(colorAt(picture, 0, 0) == 0xFFFFFF00);
    const MarkPicture edge({0, 0}, filled(1, 1, 0x80000000), 0xFFFF00);
    put(picture, 0, 0, 0xFFFFFFFF);
    edge.draw(picture, {}, picture.whole());
    CHECK(colorAt(picture, 0, 0) == 0xFFFFFF7F);
}

void showsOnWhatIsSeeThrough() {
    // Colors are multiplied by their alpha there. A mark covers it all the same.
    const MarkPicture mark({0, 0}, filled(1, 1, 0xFFE81123));
    Image picture(1, 1);
    mark.drawSeeThrough(picture, {}, picture.whole());
    CHECK(colorAt(picture, 0, 0) == 0xFFE81123);
    const MarkPicture half({0, 0}, filled(1, 1, 0x80800000));
    put(picture, 0, 0, 0);
    half.drawSeeThrough(picture, {}, picture.whole());
    CHECK(colorAt(picture, 0, 0) == 0x80800000);
    // A highlighter is on white paper where there is nothing, and as usual where there is something.
    const MarkPicture highlighter({0, 0}, filled(1, 1, 0xFF000000), 0xFFFF00);
    put(picture, 0, 0, 0);
    highlighter.drawSeeThrough(picture, {}, picture.whole());
    CHECK(colorAt(picture, 0, 0) == 0xFFFFFF00);
    put(picture, 0, 0, 0xFF3366CC);
    highlighter.drawSeeThrough(picture, {}, picture.whole());
    CHECK(colorAt(picture, 0, 0) == 0xFF336600);
}

void comesBackFromItsRuns() {
    Image painted(9, 3);
    put(painted, 2, 0, 0xFF112233);
    put(painted, 3, 2, 0xFF112233);
    const MarkPicture mark({5, 6}, painted);
    CHECK(MarkPicture(mark.place(), false, mark.rows(), mark.runs()) == mark);
    const auto isRefused = [](const Rect& place, std::vector<std::uint32_t> rows, std::vector<MarkPicture::Run> runs) {
        return test::throws<std::invalid_argument>([&] { (void)MarkPicture(place, false, std::move(rows), std::move(runs)); });
    };
    CHECK(isRefused({0, 0, 2, 1}, {1}, {{.left = 1, .width = 2, .color = 0}}));
    CHECK(isRefused({0, 0, 2, 2}, {1}, {{.left = 1, .width = 1, .color = 0}}));
    CHECK(isRefused({0, 0, 2, 2}, {1, 0}, {}));
    CHECK(isRefused({0, 0, 2, 1}, {2}, {{.left = 1, .width = 1, .color = 0}}));
    CHECK(isRefused({5, 0, 2, 0}, {}, {}));
}

}  // namespace

int main() {
    knowsWhereItIs();
    drawsShapes();
    isTakenWhereItIsPainted();
    hasHandles();
    isDragged();
    holdsAnotherPicture();
    liesOverAPicture();
    highlights();
    showsOnWhatIsSeeThrough();
    comesBackFromItsRuns();
    return test::checkResult();
}

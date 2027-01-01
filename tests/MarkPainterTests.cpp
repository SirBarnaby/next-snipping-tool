// What marks look like, painted by Windows. Nothing of it needs a screen.

#include "Check.h"
#include "marks/MarkPainter.h"

#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

using namespace snip;
using namespace snip::marks;

namespace {

constexpr Rect Page{0, 0, 200, 150};
constexpr std::uint32_t White = 0xFFFFFF;
constexpr std::uint32_t Black = 0x000000;
constexpr std::uint32_t Red = 0xE81224;
constexpr std::uint32_t Blue = 0x0078D7;

// The mark on a page of one color.
class Sheet {
public:
    Sheet(const MarkPicture& mark, std::uint32_t paper) : picture_(static_cast<std::uint32_t>(Page.width()), static_cast<std::uint32_t>(Page.height())) {
        const auto pixels = picture_.pixels();
        for (std::size_t i = 0; i < pixels.size(); ++i) {
            pixels[i] = static_cast<std::byte>(i % 4 == 3 ? 255 : paper >> (8 * (i % 4)) & 0xFF);
        }
        mark.draw(picture_, {0, 0}, Page);
    }

    [[nodiscard]] std::uint32_t at(int x, int y) const {
        const auto pixel = picture_.pixels().subspan((static_cast<std::size_t>(y) * picture_.width() + static_cast<std::size_t>(x)) * 4);
        return std::to_integer<std::uint32_t>(pixel[0]) | std::to_integer<std::uint32_t>(pixel[1]) << 8 | std::to_integer<std::uint32_t>(pixel[2]) << 16;
    }
    [[nodiscard]] int count(const Rect& part, std::uint32_t color) const {
        int count = 0;
        for (int y = part.top; y < part.bottom; ++y) {
            for (int x = part.left; x < part.right; ++x) {
                count += at(x, y) == color ? 1 : 0;
            }
        }
        return count;
    }

private:
    Image picture_;
};

bool isNearly(std::uint32_t a, std::uint32_t b) {
    for (int shift = 0; shift < 24; shift += 8) {
        if (std::abs(static_cast<int>(a >> shift & 0xFF) - static_cast<int>(b >> shift & 0xFF)) > 2) {
            return false;
        }
    }
    return true;
}

Mark shape(Shape::Kind kind, Point from, Point to, const Style& style) { return {.id = 1, .style = style, .what = Shape{.kind = kind, .from = from, .to = to}}; }

Mark line(const std::vector<Point>& through, Pen pen, std::uint32_t color) {
    std::vector<InkSpot> spots;
    for (const Point& at : through) {
        spots.push_back({.x = static_cast<float>(at.x), .y = static_cast<float>(at.y), .time = spots.size() * 10'000});
    }
    return {.id = 1, .style = {.color = color}, .what = inkOf(std::move(spots), pen)};
}

void paintsShapes(MarkPainter& painter) {
    const Sheet thin(painter.paint(shape(Shape::Kind::Box, {20, 20}, {120, 90}, {.color = Red, .width = 1}), Page), White);
    // One row and no more, as sharp as a pixel.
    CHECK(thin.at(60, 20) == Red && thin.at(60, 19) == White && thin.at(60, 21) == White && thin.at(20, 50) == Red && thin.at(120, 90) == Red);
    CHECK(thin.at(60, 50) == White);

    const Sheet box(painter.paint(shape(Shape::Kind::Box, {120, 90}, {20, 20}, {.color = Red, .fill = Blue, .width = 4}), Page), White);
    CHECK(box.at(60, 50) == Blue && box.at(60, 18) == Red && box.at(60, 21) == Red && box.at(60, 17) == White && box.at(18, 18) == Red);
    const Sheet round(painter.paint(shape(Shape::Kind::Box, {20, 20}, {120, 90}, {.color = Red, .fill = Blue, .width = 4, .corner = 20}), Page), White);
    CHECK(round.at(18, 18) == White && round.at(22, 22) == White && round.at(60, 18) == Red && round.at(60, 50) == Blue);

    const Sheet circle(painter.paint(shape(Shape::Kind::Ellipse, {20, 20}, {120, 100}, {.color = Red, .width = 6}), Page), White);
    CHECK(circle.at(70, 20) == Red && circle.at(20, 60) == Red && circle.at(70, 60) == White && circle.at(22, 22) == White);

    const MarkPicture arrow = painter.paint(shape(Shape::Kind::Arrow, {20, 75}, {120, 75}, {.color = Red, .width = 6}), Page);
    const Sheet pointing(arrow, White);
    CHECK(pointing.at(60, 75) == Red && pointing.at(118, 75) == Red && pointing.at(98, 75 - 13) == Red && pointing.at(98, 75 + 12) == Red);
    CHECK(pointing.at(60, 75 - 13) == White && arrow.place().left < 20 && arrow.place().right > 120);

    // All of it at once, or it would be darker where the line lies over the ground.
    const Sheet half(painter.paint(shape(Shape::Kind::Box, {20, 20}, {120, 90}, {.color = Black, .fill = Black, .opacity = 50, .width = 6}), Page), White);
    CHECK(isNearly(half.at(60, 50), 0x7F7F7F) && isNearly(half.at(60, 20), 0x7F7F7F) && isNearly(half.at(60, 22), 0x7F7F7F));

    // Nothing to see, or nobody who could see it.
    CHECK(painter.paint(shape(Shape::Kind::Line, {300, 20}, {400, 20}, {.color = Red}), Page).place().empty());
    CHECK(painter.paint(shape(Shape::Kind::Line, {30, 20}, {30, 20}, {.color = Red}), Page).place().empty());
    const Rect over = painter.paint(shape(Shape::Kind::Box, {-50, -50}, {100, 100}, {.color = Red, .fill = Red}), Page).place();
    CHECK(over.left == 0 && over.top == 0 && over.right > 100 && over.right < 106);
}

void paintsInk(MarkPainter& painter) {
    const Sheet pen(painter.paint(line({{20, 40}, {60, 40}, {100, 40}, {140, 40}}, {.width = 6, .height = 6, .ignoresPressure = true}, Blue), Page), White);
    CHECK(pen.at(80, 40) == Blue && pen.at(30, 40) == Blue && pen.at(80, 32) == White && pen.at(160, 40) == White);
    const Sheet dot(painter.paint(line({{50, 50}}, {.width = 10, .height = 10, .ignoresPressure = true}, Blue), Page), White);
    CHECK(dot.at(50, 50) == Blue && dot.at(60, 50) == White);

    Mark moved = line({{20, 40}, {60, 40}, {100, 40}}, {.width = 6, .height = 6, .ignoresPressure = true}, Blue);
    std::get<Ink>(moved.what).shift = {.acrossX = 1.5f, .byX = 10, .byY = 60};
    const Sheet there(painter.paint(moved, Page), White);
    CHECK(there.at(60, 100) == Blue && there.at(155, 100) == Blue && there.at(30, 100) == White && there.at(60, 40) == White && there.at(100, 106) == White);

    // Black stays black under a highlighter, and white gets its color.
    const Mark wide = line({{20, 40}, {80, 40}, {140, 40}},
                           {.kind = Pen::Kind::Highlighter, .isSquare = true, .width = 8, .height = 24, .ignoresPressure = true}, 0xFFE600);
    const MarkPicture highlighter = painter.paint(wide, Page);
    CHECK(highlighter.isHighlighter() && Sheet(highlighter, White).at(80, 40) == 0xFFE600 && Sheet(highlighter, White).at(80, 49) == 0xFFE600 &&
          Sheet(highlighter, White).at(80, 56) == White && Sheet(highlighter, Black).at(80, 40) == Black);
}

void paintsWords(MarkPainter& painter) {
    Mark mark{.id = 1, .style = {.color = Red, .width = 24}, .what = Words{.at = {20, 30}, .text = L"Click here", .room = 180}};
    mark = painter.measured(mark);
    const Size one = std::get<Words>(mark.what).taken;
    CHECK(one.width > 60 && one.width < 180 && one.height > 24 && one.height < 48);
    const Rect frame = frameOf(mark);
    const Sheet words(painter.paint(mark, Page), White);
    const int painted = words.count(frame, Red);
    CHECK(painted > 100 && words.count(Page, White) > Page.width() * Page.height() - frame.width() * frame.height());

    std::get<Words>(mark.what).room = 80;
    mark = painter.measured(mark);
    const Size two = std::get<Words>(mark.what).taken;
    CHECK(two.width <= 80 && two.height >= 2 * one.height - 2);
    const Sheet broken(painter.paint(mark, Page), White);
    CHECK(broken.count({20, 30 + one.height, 120, 30 + two.height}, Red) > 30);

    mark.style.fill = Black;
    const Sheet ground(painter.paint(mark, Page), White);
    CHECK(ground.at(20 - 5, 31) == Black && ground.at(20 - 7, 31) == White && ground.count(frameOf(mark), Red) > 80);
}

void paintsSteps(MarkPainter& painter) {
    const auto step = [&](int number, std::uint32_t color) {
        return Sheet(painter.paint({.id = 1, .style = {.color = color, .width = 20}, .what = Step{.at = {100, 75}, .number = number}}, Page), 0x808080);
    };
    const Rect inside{82, 57, 118, 93};
    for (const int number : {1, 28, 113}) {
        const Sheet dark = step(number, Red);
        CHECK(dark.at(100, 59) == Red && dark.at(100, 91) == Red && dark.at(84, 75) == Red && dark.at(116, 75) == Red && dark.at(80, 75) == 0x808080);
        CHECK(dark.count(inside, White) > 10 && dark.count(inside, Black) == 0);
        CHECK(step(number, 0xFFE600).count(inside, Black) > 10);
    }
}

// Red at the left and blue at the right, and see-through below.
void paintsOtherPictures(MarkPainter& painter) {
    Image flag(40, 20);
    for (std::uint32_t y = 0; y < 10; ++y) {
        for (std::uint32_t x = 0; x < 40; ++x) {
            const std::uint32_t color = 0xFF000000 | (x < 20 ? Red : Blue);
            std::memcpy(&flag.row(y)[x * Image::BytesPerPixel], &color, sizeof color);
        }
    }
    const auto paint = [&, picture = std::make_shared<const Image>(std::move(flag))](const Rect& place, int turns = 0, int opacity = 100) {
        return painter.paint({.id = 1, .style = {.opacity = opacity}, .what = Photo{.picture = picture, .place = place, .turns = turns}}, Page);
    };
    const Sheet same(paint({50, 30, 90, 50}), White);
    CHECK(same.count({50, 30, 70, 40}, Red) == 200 && same.count({70, 30, 90, 40}, Blue) == 200);  // each pixel where it was
    CHECK(same.count(Page, White) == Page.width() * Page.height() - 400);
    const Sheet large(paint({10, 10, 170, 90}), White);
    CHECK(large.at(40, 30) == Red && large.at(140, 30) == Blue && large.at(40, 70) == White && large.at(5, 30) == White);
    const Sheet half(paint({50, 30, 90, 50}, 0, 50), White);
    CHECK(half.at(60, 35) != Red && half.at(60, 35) != White && half.at(60, 45) == White);

    // Turned to the right, its left side is at the top and its lower one at the left.
    const Sheet aside(paint({50, 30, 70, 70}, 1), White);
    CHECK(aside.count({60, 30, 70, 50}, Red) == 200 && aside.count({60, 50, 70, 70}, Blue) == 200 && aside.at(55, 40) == White);
    const Sheet around(paint({50, 30, 90, 50}, 2), White);
    CHECK(around.count({50, 40, 70, 50}, Blue) == 200 && around.count({70, 40, 90, 50}, Red) == 200);
    CHECK(paint({50, 30, 90, 50}).place().width() == 40);
}

}  // namespace

int main() {
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) {
        return 1;
    }
    {
        MarkPainter painter;
        paintsShapes(painter);
        paintsInk(painter);
        paintsWords(painter);
        paintsSteps(painter);
        paintsOtherPictures(painter);
    }
    CoUninitialize();
    return test::checkResult();
}

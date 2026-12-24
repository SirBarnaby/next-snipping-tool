// The real window for drawing, with Windows' own ink, which never reaches the screen here. What a
// person would draw is put there as strokes. Its registry place is its own and is removed again.

#include "Check.h"
#include "OnWindows.h"
#include "controls/Parts.h"
#include "draw/DrawWindow.h"
#include "files/Png.h"
#include "ui/Sample.h"

#include <winrt/Windows.Foundation.Numerics.h>

#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <new>
#include <vector>

using namespace snip;
using namespace snip::controls;
using namespace snip::draw;
using Command = DrawWindow::Command;
using link::Message;
using What = Message::What;
using winrt::Windows::UI::Input::Inking::InkDrawingAttributes;
using winrt::Windows::UI::Input::Inking::InkPoint;
using winrt::Windows::UI::Input::Inking::InkStroke;
using winrt::Windows::UI::Input::Inking::InkStrokeBuilder;

namespace {

constexpr winrt::Windows::UI::Color Red{255, 255, 0, 0};
constexpr winrt::Windows::UI::Color Yellow{255, 255, 255, 0};

// A straight line from left to right.
Strokes line(float y, winrt::Windows::UI::Color color = Red, bool isHighlighter = false, float from = 20, float to = 180) {
    InkDrawingAttributes how;
    how.Color(color);
    how.Size({10, 10});
    how.IgnorePressure(true);
    how.DrawAsHighlighter(isHighlighter);
    InkStrokeBuilder builder;
    builder.SetDefaultDrawingAttributes(how);
    const auto points = winrt::single_threaded_vector<InkPoint>();
    for (int i = 0; i <= 10; ++i) {
        points.Append(InkPoint({from + (to - from) * static_cast<float>(i) / 10, y}, 0.5f));
    }
    return winrt::single_threaded_vector<InkStroke>(
        {builder.CreateStrokeFromInkPoints(points, winrt::Windows::Foundation::Numerics::float3x2::identity())});
}

std::uint32_t pixel(const Image& image, std::uint32_t x, std::uint32_t y) {
    std::uint32_t value = 0;
    std::memcpy(&value, image.row(y).data() + x * Image::BytesPerPixel, sizeof value);
    return value;
}

Image plain(std::uint32_t width, std::uint32_t height, std::uint32_t color) {
    Image image(width, height);
    auto* const pixels = reinterpret_cast<std::uint32_t*>(image.pixels().data());
    std::fill_n(pixels, std::size_t{width} * height, color);
    return image;
}

struct Tested {
    explicit Tested(Image picture = plain(200, 100, 0xFFFFFFFF), link::Message::Saved saved = {L"D:\\Work\\a.png", 5})
        : window({.picture = std::move(picture),
                  .snip = 7,
                  .saved = saved,
                  .registry = key.name(),
                  .isUnseen = true,
                  .write = [this](const Image& image) -> DrawLife::Written {
                      if (hasNoMemory) {
                          throw std::bad_alloc();
                      }
                      if (isFull) {
                          return SaveFailure::DiskFull;
                      }
                      written.push_back(image);
                      return L"new.png";
                  },
                  .remove = [](const std::wstring&) {},
                  .isAppThere = [] { return true; },
                  .send =
                      [this](const Message& message) {
                          sent.push_back(message);
                          return true;
                      },
                  .startApp = [] {}}) {
        window.window().show();
        handle();
    }
    void handle() {
        for (int i = 0; i < 5; ++i) {
            window.window().step(10);
        }
    }
    [[nodiscard]] std::wstring title() const {
        wchar_t words[256]{};
        GetWindowTextW(const_cast<DrawWindow&>(window).window().window(), words, 256);
        return words;
    }

    test::OwnKey key{L"Draw"};
    bool isFull = false;
    bool hasNoMemory = false;
    std::vector<Image> written;
    std::vector<Message> sent;
    DrawWindow window;
};

void drawsIntoThePicture() {
    const Image white = plain(200, 100, 0xFFFFFFFF);
    const Image drawn = withInk(white, line(50), {0, 0, 200, 100});
    CHECK(pixel(drawn, 100, 50) == 0xFFFF0000 && pixel(drawn, 100, 20) == 0xFFFFFFFF && pixel(drawn, 5, 50) == 0xFFFFFFFF);
    // Only the part that stays, and everything on it still in its place
    const Image part = withInk(white, line(50), {90, 40, 150, 95});
    CHECK(part.width() == 60 && part.height() == 55);
    CHECK(pixel(part, 10, 10) == 0xFFFF0000 && pixel(part, 10, 40) == 0xFFFFFFFF);

    // What is written under the highlighter can still be read.
    const Image black = withInk(plain(200, 100, 0xFF000000), line(50, Yellow, true), {0, 0, 200, 100});
    const std::uint32_t under = pixel(black, 100, 50);
    std::printf("yellow highlighter over black: #%06X, over white: #%06X\n", under & 0xFFFFFF,
                pixel(withInk(white, line(50, Yellow, true), {0, 0, 200, 100}), 100, 50) & 0xFFFFFF);
    CHECK((under >> 16 & 0xFF) < 0x80);

    // Outside a freeform snip it stays see-through, and half see-through at the edge.
    Image shape = plain(200, 100, 0x00000000);
    std::uint32_t edge = 0x80204060;
    std::memcpy(shape.pixels().data() + 3 * Image::BytesPerPixel, &edge, sizeof edge);
    const Image freeform = withInk(shape, line(50), {0, 0, 200, 100});
    CHECK(pixel(freeform, 100, 50) == 0xFFFF0000 && pixel(freeform, 100, 10) == 0);
    CHECK(pixel(freeform, 3, 0) >> 24 == 0x80 && (pixel(freeform, 3, 0) >> 8 & 0xFF) - 0x3F <= 2);
}

void takesTheKeysAtOnce() {
    Tested tested;
    const auto focused = [&] {
        const auto here = tested.window.window().root().XamlRoot();
        const auto element = here ? xaml::Input::FocusManager::GetFocusedElement(here) : nullptr;
        const auto part = element ? element.try_as<xaml::FrameworkElement>() : nullptr;
        return part ? part.Name() : winrt::hstring();
    };
    CHECK(test::waitFor([&] { return focused() == L"Room"; }, [&] { tested.handle(); return true; }));
}

void undoesStrokes() {
    Tested tested;
    DrawWindow& window = tested.window;
    CHECK(!window.isOn(Command::Undo) && !window.isOn(Command::Save) && window.isOn(Command::Copy));
    window.draw(line(20));
    window.draw(line(50));
    window.draw(line(80));
    CHECK(window.shownStrokes() == 3 && window.isOn(Command::Undo) && window.isOn(Command::Save));
    window.rubOut(std::array{StrokeNumber{1}});
    CHECK(window.shownStrokes() == 2 && pixel(window.result(), 100, 50) == 0xFFFFFFFF);
    window.run(Command::Undo);
    CHECK(window.shownStrokes() == 3 && pixel(window.result(), 100, 50) == 0xFFFF0000);
    window.run(Command::Undo);
    window.run(Command::Undo);
    CHECK(window.shownStrokes() == 1 && pixel(window.result(), 100, 80) == 0xFFFFFFFF);
    window.run(Command::Redo);
    CHECK(window.shownStrokes() == 2 && pixel(window.result(), 100, 50) == 0xFFFF0000);
    window.run(Command::Undo);
    window.run(Command::Undo);
    CHECK(window.shownStrokes() == 0 && !window.isOn(Command::Undo) && !window.isOn(Command::Save));
}

void crops() {
    Tested tested;
    DrawWindow& window = tested.window;
    window.draw(line(50));
    window.run(Command::Crop);
    CHECK(!window.isOn(Command::Undo) && !window.isOn(Command::Save) && window.isOn(Command::Done));
    window.dragCrop(CropGrip::TopLeft, 50, 30);
    // Narrator calls it the area to crop, but only as long as it is.
    const auto name = [&] {
        const auto room = controls::findInside<controls::xaml::Controls::ScrollViewer>(window.window().root());
        return controls::xaml::Automation::AutomationProperties::GetName(room);
    };
    CHECK(!name().empty());
    window.run(Command::Cancel);
    CHECK(name().empty());
    CHECK((window.drawing().now().crop == Rect{0, 0, 200, 100}));
    window.run(Command::Crop);
    window.dragCrop(CropGrip::TopLeft, 50, 30);
    window.run(Command::Done);
    CHECK((window.drawing().now().crop == Rect{50, 30, 200, 100}));
    const Image result = window.result();
    CHECK(result.width() == 150 && result.height() == 70 && pixel(result, 50, 20) == 0xFFFF0000);
    window.run(Command::Crop);  // it can also get larger again
    window.dragCrop(CropGrip::TopLeft, -500, -500);
    window.run(Command::Done);
    CHECK((window.drawing().now().crop == Rect{0, 0, 200, 100}));
    window.run(Command::Undo);
    window.run(Command::Undo);
    CHECK((window.drawing().now().crop == Rect{0, 0, 200, 100}) && window.shownStrokes() == 1);
    tested.handle();
}

void savesAndCloses() {
    Tested tested;
    DrawWindow& window = tested.window;
    CHECK(tested.title() == L"a.png");
    window.draw(line(50));
    window.run(Command::Save);
    CHECK(tested.sent.size() == 1 && tested.sent[0].isSnip && tested.sent[0].recording == 7);
    CHECK(tested.written.size() == 1 && pixel(tested.written[0], 100, 50) == 0xFFFF0000);
    CHECK(window.hear({.what = What::GifSaved, .recording = 7, .isSnip = true, .saved = {L"D:\\Work\\b.png", 6}}));
    CHECK(tested.title() == L"b.png" && !window.isOn(Command::Save));

    window.draw(line(80));
    PostMessageW(window.window().window(), WM_CLOSE, 0, 0);
    tested.handle();
    CHECK(tested.sent.size() == 1 && window.window().step(0));  // it asks first
    tested.hasNoMemory = true;
    window.run(Command::Save);
    CHECK(window.life().problem() && !window.life().problem()->why && window.life().hasUnsaved());
    tested.hasNoMemory = false;
    // Windows waits for as long as the drawing would be lost.
    CHECK(SendMessageW(window.window().window(), WM_QUERYENDSESSION, 0, 0) == FALSE);
    tested.handle();
    window.answer(DrawLife::Answer::Cancel);
    tested.isFull = true;
    window.answer(DrawLife::Answer::Save);
    CHECK(window.life().problem()->why == SaveFailure::DiskFull && tested.sent.size() == 1);
    tested.isFull = false;
    window.run(Command::Save);
    CHECK(!window.life().problem() && tested.sent.size() == 2);
}

void remembersThePen(const std::wstring& place) {
    const auto make = [&] {
        return std::make_unique<DrawWindow>(DrawWindow::Setup{.picture = plain(100, 100, 0xFFFFFFFF),
                                                              .snip = 1,
                                                              .saved = {},
                                                              .registry = place,
                                                              .isUnseen = true,
                                                              .write = {},
                                                              .remove = {},
                                                              .isAppThere = [] { return true; },
                                                              .send = [](const Message&) { return true; },
                                                              .startApp = {}});
    };
    const auto openAndClose = [&](bool atOnce) {
        const auto window = make();
        for (int i = 0; !atOnce && i < 30; ++i) {
            window->window().show();
            window->window().step(10);
        }
        PostMessageW(window->window().window(), WM_CLOSE, 0, 0);
        window->run();  // nothing has changed, so it just ends
    };
    openAndClose(false);
    CHECK(readUserNumber(place.c_str(), L"PenColor") && readUserNumber(place.c_str(), L"Tool"));
    writeNumber(HKEY_CURRENT_USER, place.c_str(), L"HighlighterColor", 3);
    writeNumber(HKEY_CURRENT_USER, place.c_str(), L"PenWidth", 9);
    writeNumber(HKEY_CURRENT_USER, place.c_str(), L"PenColor", 100000);  // there is no such color
    openAndClose(true);  // perhaps before the pens are there, and then nothing may be written
    CHECK(readUserNumber(place.c_str(), L"HighlighterColor") == 3u);
    openAndClose(false);
    CHECK(readUserNumber(place.c_str(), L"HighlighterColor") == 3u && readUserNumber(place.c_str(), L"PenWidth") == 9u);
    CHECK(readUserNumber(place.c_str(), L"PenColor") < 100u);
}

void saysHowQuickItIs() {
    using Clock = std::chrono::steady_clock;
    const auto ms = [](Clock::time_point from) { return std::chrono::duration<double, std::milli>(Clock::now() - from).count(); };
    for (const auto& [width, height] : {std::pair{1920u, 1080u}, std::pair{3840u, 2160u}}) {
        const Image page = ui::samplePage(width, height);
        const auto start = Clock::now();
        const Image drawn = withInk(page, line(50), {0, 0, static_cast<int>(width), static_cast<int>(height)});
        const double inked = ms(start);
        const auto size = files::toPng(drawn).size();
        std::printf("%u x %u: drawn after %.0f ms, packed after %.0f ms, %zu KB\n", width, height, inked, ms(start), size / 1024);
    }
}

}  // namespace

int main() {
    try {
        const Controls controls;
        const auto start = std::chrono::steady_clock::now();
        {
            const Tested first;
            std::printf("window ready after %lld ms\n",
                        static_cast<long long>((std::chrono::steady_clock::now() - start) / std::chrono::milliseconds(1)));
        }
        drawsIntoThePicture();
        takesTheKeysAtOnce();
        undoesStrokes();
        crops();
        savesAndCloses();
        remembersThePen(test::OwnKey(L"Pen").name());
        saysHowQuickItIs();
        Controls::endProcess(snip::test::checkResult());
    } catch (const winrt::hresult_error& error) {
        std::fprintf(stderr, "0x%08X %ls\n", static_cast<unsigned>(error.code().value), error.message().c_str());
        return 1;
    }
}

// Draws the preview in each of its states, the toolbar, the panel, the pointer, pins and the recording bar into
// PNG files, to judge their look by eye.
//
//   Pictures <folder>

#include "Picture.h"

#include "core/Saving.h"
#include "core/Settings.h"
#include "core/Shadow.h"
#include "files/Disk.h"
#include "files/Png.h"
#include "recorder/BarPaint.h"
#include "theme/AccentLine.h"
#include "ui/Paint.h"
#include "ui/PinFace.h"
#include "ui/PinShadow.h"
#include "ui/Sample.h"
#include "win/CrossPointer.h"

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace snip;
using namespace snip::ui;
using probe::ComPtr;

namespace {

Colors colorsFor(bool dark) {
    return {dark ? look::Dark : look::Light, look::rgb(0x0078D7)};  // the accent of the PC
}

// As in Windows' own high contrast themes "Black" and "White".
Colors contrast(bool black) {
    look::Palette palette{.surface = look::rgb(0x000000), .menu = look::rgb(0x000000),
        .menuEdge = look::rgb(0xFFFFFF), .text = look::rgb(0xFFFFFF), .quietText = look::rgb(0xFFFFFF),
        .separator = look::rgb(0xFFFFFF), .button = look::rgb(0x000000), .chosen = look::rgb(0x1AEBFF),
        .panelEdge = look::rgb(0xFFFFFF), .chosenText = look::rgb(0x000000), .edge = look::rgb(0xFFFFFF)};
    if (!black) {
        palette.surface = palette.menu = palette.button = look::rgb(0xFFFFFF);
        palette.menuEdge = palette.separator = look::rgb(0x000000);
        palette.text = palette.quietText = palette.panelEdge = palette.edge = look::rgb(0x000000);
        palette.chosen = look::rgb(0x37006E);
        palette.chosenText = look::rgb(0xFFFFFF);
    }
    return {palette, black ? look::rgb(0x1AEBFF) : look::rgb(0x37006E)};
}

struct Shot {
    Card card;
    PreviewSettings settings;
    bool dark = true;
};

// All shots side by side on a gray that stands for the desktop.
void save(const std::vector<Shot>& shots, Size snip, const std::filesystem::path& file) {
    const auto factory = probe::pictureFactory();
    ComPtr<ID2D1Factory> d2d;
    probe::require(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d.GetAddressOf()), "D2D1CreateFactory");
    Fonts fonts;
    const auto measure = [&](std::wstring_view words, int size, int width) { return fonts.measure(words, size, width); };

    std::vector<PreviewLayout> layouts;
    int width = 24;
    int height = 0;
    for (const Shot& shot : shots) {
        layouts.push_back(layOutPreview(shot.card, snip, shot.settings, measure));
        width += layouts.back().size.width + 24;
        height = std::max(height, layouts.back().size.height + 48);
    }
    ComPtr<IWICBitmap> page;
    probe::require(factory->CreateBitmap(static_cast<UINT>(width), static_cast<UINT>(height), GUID_WICPixelFormat32bppPBGRA,
                                         WICBitmapCacheOnLoad, &page), "page");
    ComPtr<ID2D1RenderTarget> pageTarget;
    probe::require(d2d->CreateWicBitmapRenderTarget(page.Get(), D2D1::RenderTargetProperties(), &pageTarget), "page target");
    pageTarget->BeginDraw();
    pageTarget->Clear(D2D1::ColorF(0x7A8794));
    float x = 24;
    for (std::size_t i = 0; i < shots.size(); ++i) {
        const Size size = layouts[i].size;
        ComPtr<ID2D1BitmapRenderTarget> target;
        const D2D1_SIZE_F room{static_cast<float>(size.width), static_cast<float>(size.height)};
        probe::require(pageTarget->CreateCompatibleRenderTarget(room, &target), "card target");
        const auto picture = toBitmap(*target.Get(), samplePage(static_cast<std::uint32_t>(snip.width),
                                                                static_cast<std::uint32_t>(snip.height)));
        target->BeginDraw();
        paint(Canvas(*target.Get(), fonts), layouts[i], colorsFor(shots[i].dark), picture.Get());
        probe::require(target->EndDraw(), "drawing a card");
        ComPtr<ID2D1Bitmap> done;
        probe::require(target->GetBitmap(&done), "card bitmap");
        pageTarget->DrawBitmap(done.Get(), D2D1_RECT_F{x, 24, x + room.width, 24 + room.height});
        x += room.width + 24;
    }
    probe::require(pageTarget->EndDraw(), "drawing the page");

    probe::savePng(*factory.Get(), *page.Get(), file.c_str());
}

// Toolbars below each other with the panel beside them, on a page that is dimmed as the screen is.
void saveToolbars(const std::filesystem::path& file) {
    const auto factory = probe::pictureFactory();
    ComPtr<ID2D1Factory> d2d;
    probe::require(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d.GetAddressOf()), "D2D1CreateFactory");
    ComPtr<IWICBitmap> page;
    probe::require(factory->CreateBitmap(1180, 620, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &page), "page");
    ComPtr<ID2D1RenderTarget> target;
    probe::require(d2d->CreateWicBitmapRenderTarget(page.Get(), D2D1::RenderTargetProperties(), &target), "page target");
    Fonts fonts;
    const auto measure = [&](std::wstring_view words, int size, int width) { return fonts.measure(words, size, width); };
    const auto put = [&](Size size, int x, int y, const auto& draw) {
        ComPtr<ID2D1BitmapRenderTarget> part;
        probe::require(target->CreateCompatibleRenderTarget(
                           D2D1_SIZE_F{static_cast<float>(size.width), static_cast<float>(size.height)}, &part), "part");
        part->BeginDraw();
        draw(Canvas(*part.Get(), fonts));
        probe::require(part->EndDraw(), "drawing a part");
        ComPtr<ID2D1Bitmap> done;
        probe::require(part->GetBitmap(&done), "part bitmap");
        const D2D1_RECT_F place{static_cast<float>(x), static_cast<float>(y), static_cast<float>(x + size.width),
                                static_cast<float>(y + size.height)};
        target->DrawBitmap(done.Get(), place);
    };

    target->BeginDraw();
    target->Clear(D2D1::ColorF(0x666666));  // white under Windows' dim
    Settings extras;
    Settings likeWindows;
    applyLook(likeWindows, Look::LikeWindows);
    struct Bar {
        const Settings& settings;
        std::optional<std::wstring> folder;
        ToolbarStyle style;
        bool dark;
        int textPercent = 100;
    };
    int y = 20;
    for (const Bar& bar : {Bar{extras, L"Client work", pickedStyle(), true}, Bar{extras, {}, pickedStyle(), true},
                           Bar{extras, L"Client work", windowsStyle(), true}, Bar{extras, {}, windowsStyle(), false},
                           Bar{likeWindows, {}, windowsStyle(), true}, Bar{likeWindows, {}, windowsStyle(), false},
                           Bar{likeWindows, L"A folder with quite a long name", windowsStyle(), false},
                           Bar{extras, L"Client work", pickedStyle(), true, 200}}) {
        const auto layout = layOutToolbar(toolbarButtons(bar.settings, bar.folder.has_value()), {.folder = bar.folder},
                                          bar.style, 96, bar.textPercent, measure);
        put(layout.size, 20, y, [&](const Canvas& canvas) { paint(canvas, layout, colorsFor(bar.dark)); });
        y += layout.size.height + 20;
    }
    PanelFacts facts = samplePanel();
    facts.folder = L"Client work";
    int x = 760;
    for (const bool dark : {true, false}) {
        const auto layout = layOutPanel(extras, facts, 96, 100, measure);
        put(layout.size, x, 20, [&](const Canvas& canvas) { paint(canvas, layout, colorsFor(dark)); });
        x += layout.size.width + 20;
    }
    // The two lines without a box, on the dimmed screen and on something bright, with a few accents
    Settings minimal;
    minimal.panelMinimal = true;
    x = 760;
    for (const bool isOnBright : {false, true}) {
        ComPtr<ID2D1SolidColorBrush> behind;
        probe::require(target->CreateSolidColorBrush(toF(look::rgb(isOnBright ? 0xF5F6F7 : 0x3A3F44)), &behind), "a brush");
        target->FillRectangle(D2D1_RECT_F{static_cast<float>(x), 260, static_cast<float>(x) + 180, 500}, behind.Get());
        int top = 270;
        for (const std::uint32_t accent : {0x0078D7U, 0x00188FU, 0xFFB900U, 0xE81123U, 0x4C4A48U}) {
            auto layout = layOutPanel(minimal, facts, 96, 100, measure);
            layout.isOnBright = isOnBright;
            put(layout.size, x + 20, top, [&](const Canvas& canvas) { paint(canvas, layout, {look::Light, look::rgb(accent)}); });
            top += layout.size.height + 10;
        }
        x += 200;
    }
    probe::require(target->EndDraw(), "drawing the page");
    probe::savePng(*factory.Get(), *page.Get(), file.c_str());
}

// The pointer on the guide lines, five times as large: at three scalings, over what is dimmed and what
// isn't, with an accent, without one and with a light one.
void saveCrosses(const std::filesystem::path& file) {
    constexpr int Room = 72;
    constexpr int Times = 5;
    Fonts fonts;
    const Image crosses = drawImage({12 * Room, 3 * Room}, fonts, [&](const Canvas& canvas, ID2D1RenderTarget& target) {
        int row = 0;
        for (const auto& [side, line] : {std::pair(32, 1), std::pair(48, 2), std::pair(64, 2)}) {
            int column = 0;
            for (const std::uint32_t behind : {0x000000U, 0x666666U, 0xFFFFFFU, 0x0078D7U}) {
                for (const look::Color color : {look::rgb(0x0078D7), look::rgb(0xFFFFFF), look::rgb(0xFFB900)}) {
                    const Rect room{column * Room, row * Room, (column + 1) * Room - 2, (row + 1) * Room - 2};
                    const Point at{room.left + Room / 2, room.top + Room / 2};
                    canvas.fill(room, look::rgb(behind));
                    const look::Color edge = look::edgeBeside(color);
                    canvas.fill({room.left, at.y + line, room.right, at.y + line + look::EdgeWidth}, edge);
                    canvas.fill({at.x + line, room.top, at.x + line + look::EdgeWidth, room.bottom}, edge);
                    canvas.fill({room.left, at.y, room.right, at.y + line}, color);
                    canvas.fill({at.x, room.top, at.x + line, room.bottom}, color);
                    const Point corner{at.x - crossingIn(side), at.y - crossingIn(side)};
                    canvas.picture({corner.x, corner.y, corner.x + side, corner.y + side}, toBitmap(target, crossPicture(side, line, color)).Get());
                    ++column;
                }
            }
            ++row;
        }
    });
    Image large(crosses.width() * Times, crosses.height() * Times);
    for (std::uint32_t y = 0; y < large.height(); ++y) {
        const auto from = crosses.row(y / Times);
        const auto to = large.row(y);
        for (std::size_t x = 0; x < to.size(); ++x) {
            to[x] = from[x / 4 / Times * 4 + x % 4];
        }
    }
    const auto bytes = files::toPng(large);
    std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

// The recording bar in its states, one row for each way to show it.
void saveBars(const std::filesystem::path& file) {
    using recorder::BarFacts;
    using recorder::BarLayout;
    using recorder::BarSettings;
    const look::Color blue = look::rgb(0x0078D7);
    struct Row {
        Colors colors;
        BarSettings settings;
    };
    const std::vector<Row> rows{{{look::Dark, blue}, {}},
                                {{look::Light, blue}, {}},
                                {contrast(true), {}},
                                {contrast(false), {}},
                                {{look::Dark, look::rgb(0x2D2D30)}, {}},   // an accent that is nearly the surface
                                {{look::Light, look::rgb(0xFFF100)}, {}},  // and a very light one
                                {{look::Dark, blue}, {.dpi = 144}},
                                {{look::Light, blue}, {.dpi = 192}},
                                {{look::Dark, blue}, {.textPercent = 200}},
                                {{look::Dark, blue}, {.width = 200}},  // below smaller and larger areas
                                {{look::Light, blue}, {.width = 320}},
                                {{look::Dark, blue}, {.width = 646}}};
    const BarFacts recording{.length = recorder::Hundredths{340}, .bytes = 13'926, .frames = 51, .framesPerSecond = 15, .area = {640, 360}};
    const BarFacts longer{.length = recorder::Hundredths{75'900}, .bytes = std::uint64_t{206} << 20, .frames = 9804, .framesPerSecond = 20,
                          .area = {1920, 1080}};
    BarFacts paused = recording;
    paused.paused = true;
    BarFacts message = recording;
    message.cannotRecordWindow = true;

    const auto factory = probe::pictureFactory();
    ComPtr<ID2D1Factory> d2d;
    probe::require(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d.GetAddressOf()), "D2D1CreateFactory");
    Fonts fonts;
    const auto measure = [&](std::wstring_view words, int size, int width) { return fonts.measure(words, size, width); };
    ComPtr<IWICBitmap> page;
    ComPtr<ID2D1RenderTarget> target;
    // Once to see how much room it takes, and once to draw.
    int width = 1;
    int height = 1;
    for (const bool draws : {false, true}) {
        if (draws) {
            probe::require(factory->CreateBitmap(static_cast<UINT>(width), static_cast<UINT>(height),
                                                 GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &page), "page");
            probe::require(d2d->CreateWicBitmapRenderTarget(page.Get(), D2D1::RenderTargetProperties(), &target), "page target");
            target->BeginDraw();
            target->Clear(D2D1::ColorF(0x7A8794));
        }
        int y = 16;
        for (const Row& row : rows) {
            int x = 16;
            int tallest = 0;
            const auto put = [&](const BarFacts& facts, const Pointed& pointed) {
                const BarLayout layout = recorder::layOutBar(facts, row.settings, measure);
                if (draws) {
                    ComPtr<ID2D1BitmapRenderTarget> part;
                    const D2D1_SIZE_F room{static_cast<float>(layout.size.width), static_cast<float>(layout.size.height)};
                    probe::require(target->CreateCompatibleRenderTarget(room, &part), "part");
                    part->BeginDraw();
                    recorder::paint(Canvas(*part.Get(), fonts), layout, row.colors, pointed);
                    probe::require(part->EndDraw(), "drawing a bar");
                    ComPtr<ID2D1Bitmap> done;
                    probe::require(part->GetBitmap(&done), "part bitmap");
                    const D2D1_RECT_F place{static_cast<float>(x), static_cast<float>(y), static_cast<float>(x) + room.width,
                                            static_cast<float>(y) + room.height};
                    target->DrawBitmap(done.Get(), place);
                }
                x += layout.size.width + 16;
                tallest = std::max(tallest, layout.size.height);
            };
            put(recording, {});
            put(longer, {.button = 0});
            put(paused, {.button = 1, .pressed = true});
            put(message, {.button = 2});
            width = std::max(width, x);
            y += tallest + 16;
        }
        height = y;
    }
    probe::require(target->EndDraw(), "drawing the page");
    probe::savePng(*factory.Get(), *page.Get(), file.c_str());
}

// Pins with each border, with their shadow and without, over a light, a middle and a dark window.
void savePins(const std::filesystem::path& file) {
    constexpr int Width = 240;
    constexpr int Height = 150;
    constexpr int Beside = 90;
    const ShadowStyle soft = PinShadow::styleFor(96);
    constexpr std::array<std::uint32_t, 3> Behind{0xFFFFFF, 0x7A8794, 0x1F1F1F};
    const auto borders = pinBorders();
    Fonts fonts;
    const int across = static_cast<int>(borders.size()) * 2 * (Width + Beside) + Beside;
    const int along = static_cast<int>(Behind.size()) * (Height + Beside);
    Image page(static_cast<std::uint32_t>(across), static_cast<std::uint32_t>(along));
    // What is drawn has its alpha multiplied in.
    const auto put = [&page](const Image& picture, int left, int top) {
        for (std::uint32_t y = 0; y < picture.height(); ++y) {
            const auto from = picture.row(y);
            const auto to = page.row(static_cast<std::uint32_t>(top) + y).subspan(static_cast<std::size_t>(left) * 4, from.size());
            for (std::size_t i = 0; i < from.size(); ++i) {
                const int alpha = std::to_integer<int>(from[i / 4 * 4 + 3]);
                to[i] = static_cast<std::byte>(std::min(255, std::to_integer<int>(from[i]) + std::to_integer<int>(to[i]) * (255 - alpha) / 255));
            }
        }
    };
    int top = Beside / 2;
    for (std::size_t i = 0; i < Behind.size(); ++i) {
        auto* const pixels = reinterpret_cast<std::uint32_t*>(page.pixels().data());
        const std::size_t part = page.pixels().size() / 4 / Behind.size();
        std::fill_n(pixels + i * part, part, 0xFF000000U | Behind[i]);
        int left = Beside;
        for (const int border : borders) {
            for (const bool hasShadow : {false, true}) {
                const int edge = border;
                const Size whole{Width + 2 * edge, Height + 2 * edge};
                if (hasShadow) {
                    put(shadowOf(whole.width, whole.height, soft), left - edge - soft.margin(), top - edge - soft.margin());
                }
                put(drawImage(whole, fonts,
                              [&](const Canvas& canvas, ID2D1RenderTarget& target) {
                                  paintPin(canvas, target, toBitmap(target, samplePage(Width, Height)).Get(), {Width, Height}, edge, look::rgb(0x0078D7));
                              }),
                    left - edge, top - edge);
                left += Width + Beside;
            }
        }
        top += Height + Beside;
    }
    probe::require(files::writeNew(file.wstring(), files::toPng(page)) == ERROR_SUCCESS ? S_OK : E_FAIL, "writing the pins");
}

// What F1 shows on the dimmed screen, the hint about folders there, and the line below a pin.
void saveHints(const std::filesystem::path& file) {
    struct Look {
        Colors colors;
        unsigned dpi = 96;
        int textPercent = 100;
        bool isHelp = true;
    };
    const std::vector<Look> looks{{.colors = colorsFor(true)},
                                  {.colors = colorsFor(false), .isHelp = false},
                                  {.colors = contrast(true)},
                                  {.colors = contrast(false), .isHelp = false},
                                  {.colors = colorsFor(false), .dpi = 144},
                                  {.colors = colorsFor(true), .dpi = 144, .isHelp = false},
                                  {.colors = colorsFor(true), .textPercent = 200},
                                  {.colors = colorsFor(true), .textPercent = 200, .isHelp = false}};
    constexpr Size Screen{1366, 768};
    constexpr int Below = 90;  // for the line about pins
    constexpr int PerRow = 2;
    const int rows = static_cast<int>(looks.size()) / PerRow;
    Fonts fonts;
    const auto measure = [&](std::wstring_view words, int size, int width) { return fonts.measure(words, size, width); };
    const std::vector<KeyMeaning> keys{{L"R", Text::AgainHelp},
                                       {L"C", Text::ColorHelp},
                                       {std::wstring(text(Text::NumberKeys)), Text::NumberHelp},
                                       {L"0", Text::ClipboardOnly},
                                       {L"E", Text::ExplorerHelp}};
    const Image page = drawImage({PerRow * (Screen.width + 20), rows * (Screen.height + Below + 20)}, fonts, [&](const Canvas& canvas, ID2D1RenderTarget& target) {
        const auto put = [&](const Rect& place, const Painter::Draw& draw) {
            canvas.picture(place, toBitmap(target, drawImage({place.width(), place.height()}, fonts, draw)).Get());
        };
        for (std::size_t i = 0; i < looks.size(); ++i) {
            const Look& look = looks[i];
            const int left = static_cast<int>(i) % PerRow * (Screen.width + 20);
            const int top = static_cast<int>(i) / PerRow * (Screen.height + Below + 20);
            const Rect screen{left, top, left + Screen.width, top + Screen.height};
            canvas.fill(screen, look::rgb(0x666666));  // white under Windows' dim
            const auto bar = layOutToolbar(toolbarButtons({}, false), {}, pickedStyle(), look.dpi, look.textPercent, measure);
            const Rect barPlace = Rect{0, 0, bar.size.width, bar.size.height}.moved(left + (Screen.width - bar.size.width) / 2, top + bar.fromTop);
            put(barPlace, [&](const Canvas& on, ID2D1RenderTarget&) { paint(on, bar, look.colors); });
            if (look.isHelp) {
                const auto help = layOutHelp({.toolbar = bar, .toolbarPlace = barPlace, .screen = screen, .gifKeys = L"Win+Shift+G", .keys = keys, .dpi = look.dpi, .textPercent = look.textPercent}, measure);
                put(help.place, [&](const Canvas& on, ID2D1RenderTarget&) { paint(on, help, look.colors); });
            } else {
                const auto folder = std::ranges::find(bar.buttons, ToolbarButton::Folder, &ToolbarLayout::ButtonPlace::button)->place;
                const auto tip = layOutTip({.at = {barPlace.left + (folder.left + folder.right) / 2, barPlace.bottom},
                                            .screen = screen,
                                            .title = Text::SeveralTitle,
                                            .words = Text::SeveralHint,
                                            .button = Text::ChooseFolder,
                                            .dpi = look.dpi,
                                            .textPercent = look.textPercent},
                                           measure);
                put(tip.place, [&](const Canvas& on, ID2D1RenderTarget&) { paint(on, tip, look.colors); });
            }
            const Rect under{left, screen.bottom, screen.right, screen.bottom + Below};
            canvas.fill(under, look::rgb(0xF0F0F0));
            const auto line = layOutPinHint({.pin = {left + 20, top, left + 420, screen.bottom + 10}, .screen = under, .words = Text::FirstPin, .dpi = look.dpi, .textPercent = look.textPercent}, measure);
            put(line.place, [&](const Canvas& on, ID2D1RenderTarget&) { paint(on, line, look.colors); });
        }
    });
    probe::require(files::writeNew(file.wstring(), files::toPng(page)) == ERROR_SUCCESS ? S_OK : E_FAIL, "writing the hints");
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) {
        std::fputs("Pictures <folder>\n", stderr);
        return 2;
    }
    try {
        probe::require(CoInitializeEx(nullptr, COINIT_MULTITHREADED), "CoInitializeEx");
        const std::filesystem::path folder(argv[1]);
        const Folder work{L"D:\\Client work", L"Client work"};
        std::vector<Shot> dark;
        Saving saving({L"C:\\Screenshots", L"Screenshots"});
        const auto keep = [&](std::vector<Shot>& shots, const PreviewSettings& settings, bool isDark) {
            Settings chosen;
            applyLook(chosen, settings.likeWindows ? Look::LikeWindows : Look::WithExtras);
            shots.push_back({saving.card().value(), settings, isDark});
            keepWantedButtons(shots.back().card, chosen);
            shots.back().settings.isOpen = settings.isOpen || isForItsButtons(shots.back().card);
        };
        (void)saving.snipTaken(1);
        std::vector<Shot> low;
        for (const bool isOpen : {false, true}) {
            keep(dark, {.isOpen = isOpen}, true);
            keep(low, {.isOpen = isOpen}, true);
        }
        saving.choose(work);
        for (SnipNumber number = 2; number < 9; ++number) {
            (void)saving.snipTaken(number);
            saving.saved(number);
        }
        std::vector<Shot> variants;
        std::vector<Shot> large;
        for (const bool isOpen : {false, true}) {
            keep(dark, {.isOpen = isOpen}, true);
            keep(low, {.isOpen = isOpen}, true);
            keep(variants, {.isOpen = isOpen}, false);
            keep(large, {96, 200, false, isOpen}, true);
        }
        keep(variants, {96, 100, true}, true);
        keep(variants, {144, 100, false, true}, true);
        saving.choose({});
        keep(dark, {}, true);
        for (SnipNumber number = 10; number < 13; ++number) {
            (void)saving.snipTaken(number);
        }
        keep(dark, {}, true);
        saving.cardClosed();
        saving.choose(work);
        for (SnipNumber number = 20; number < 25; ++number) {
            (void)saving.snipTaken(number);
            saving.failed(number, SaveFailure::FolderGone);
        }
        keep(dark, {}, true);
        keep(large, {96, 200}, true);
        save(dark, {1920, 1080}, folder / L"preview-states.png");
        save(variants, {1200, 760}, folder / L"preview-variants.png");
        save(large, {300, 500}, folder / L"preview-large-text.png");
        save(low, {1920, 160}, folder / L"preview-low.png");
        saveToolbars(folder / L"toolbar-and-panel.png");
        saveCrosses(folder / L"pointer.png");
        saveBars(folder / L"recording-bar.png");
        savePins(folder / L"pins.png");
        saveHints(folder / L"hints.png");
        Card first{.lines = {std::wstring(text(Text::Copied))}, .atRest = std::wstring(text(Text::CopiedAndMore))};
        std::vector<Shot> greeting;
        for (const bool isDark : {true, false}) {
            greeting.push_back({welcomeCard(L"Win+Shift+S"), {.isOpen = true}, isDark});
            greeting.push_back({first, {}, isDark});
        }
        greeting.push_back({welcomeCard(L"Win+Shift+S"), {144, 100, false, true}, true});
        greeting.push_back({welcomeCard(L"Ctrl+Win+Alt+Shift+S"), {96, 200, false, true}, true});
        greeting.push_back({first, {96, 200}, true});
        save(greeting, {1920, 1080}, folder / L"preview-greeting.png");
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    return 0;
}
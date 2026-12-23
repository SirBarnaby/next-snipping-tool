// Draws the preview in each of its states, the toolbar, the panel and the recording bar into PNG
// files, to judge their look by eye.
//
//   Pictures <folder>

#include "Picture.h"

#include "core/Saving.h"
#include "core/Settings.h"
#include "recorder/BarPaint.h"
#include "ui/Paint.h"

#include <filesystem>
#include <string>
#include <vector>

using namespace snip;
using namespace snip::ui;
using probe::ComPtr;

namespace {

// A made-up document page, so no real screen is in the pictures.
ComPtr<IWICBitmap> sampleSnip(IWICImagingFactory* factory, UINT width, UINT height) {
    std::vector<std::uint32_t> pixels(std::size_t{width} * height, 0xFFFFFFFF);
    for (UINT y = 0; y < height; ++y) {
        for (UINT x = 0; x < width; ++x) {
            const bool title = y < 60;
            const bool line = !title && y % 34 > 20 && y % 34 < 28 && x > 40 && x < width - 60 - (y / 34 * 53) % 200;
            const bool chart = x > width / 2 && y > height / 2 && y > height - (x % 90 < 60 ? (x / 90 * 71) % 160 + 40 : 0);
            pixels[std::size_t{y} * width + x] = title ? 0xFF2B579A : chart ? 0xFF4A9E6B : line ? 0xFFB8B8B8 : 0xFFFFFFFF;
        }
    }
    ComPtr<IWICBitmap> bitmap;
    probe::require(factory->CreateBitmapFromMemory(width, height, GUID_WICPixelFormat32bppPBGRA, width * 4,
                                                   static_cast<UINT>(pixels.size() * 4),
                                                   reinterpret_cast<BYTE*>(pixels.data()), &bitmap),
                   "sample picture");
    return bitmap;
}

Colors colorsFor(bool dark) {
    return {dark ? look::Dark : look::Light, look::rgb(0x0078D7)};  // the accent of the PC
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
        ComPtr<ID2D1Bitmap> picture;
        const auto sample = sampleSnip(factory.Get(), static_cast<UINT>(snip.width), static_cast<UINT>(snip.height));
        probe::require(target->CreateBitmapFromWicBitmap(sample.Get(), &picture), "snip bitmap");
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
    PanelFacts facts;
    for (int i = 0; i < PanelFacts::Side * PanelFacts::Side; ++i) {
        const int row = i / PanelFacts::Side;
        const int column = i % PanelFacts::Side;
        facts.pixels[static_cast<std::size_t>(i)] = look::rgb(row < 4 ? 0x2B579A : (row + column) % 5 == 0 ? 0x4A9E6B : 0xFFFFFF);
    }
    facts.position = {1204, 388};
    facts.area = Size{400, 400};
    facts.folder = L"Client work";
    int x = 760;
    for (const bool dark : {true, false}) {
        const auto layout = layOutPanel(extras, facts, 96, 100, measure);
        put(layout.size, x, 20, [&](const Canvas& canvas) { paint(canvas, layout, colorsFor(dark)); });
        x += layout.size.width + 20;
    }
    probe::require(target->EndDraw(), "drawing the page");
    probe::savePng(*factory.Get(), *page.Get(), file.c_str());
}

// The recording bar in its states, one row for each way to show it.
void saveBars(const std::filesystem::path& file) {
    using recorder::BarFacts;
    using recorder::BarLayout;
    using recorder::BarSettings;
    // As in Windows' own high contrast themes "Black" and "White".
    const look::Palette contrastBlack{.surface = look::rgb(0x000000), .menu = look::rgb(0x000000),
        .menuEdge = look::rgb(0xFFFFFF), .text = look::rgb(0xFFFFFF), .quietText = look::rgb(0xFFFFFF),
        .separator = look::rgb(0xFFFFFF), .button = look::rgb(0x000000), .chosen = look::rgb(0x1AEBFF),
        .panelEdge = look::rgb(0xFFFFFF), .hover = look::rgb(0x1AEBFF, 0.4), .pressed = look::rgb(0x1AEBFF, 0.6)};
    look::Palette contrastWhite = contrastBlack;
    contrastWhite.surface = look::rgb(0xFFFFFF);
    contrastWhite.text = contrastWhite.quietText = contrastWhite.panelEdge = look::rgb(0x000000);
    const look::Color blue = look::rgb(0x0078D7);
    struct Row {
        Colors colors;
        BarSettings settings;
    };
    const std::vector<Row> rows{{{look::Dark, blue}, {}},
                                {{look::Light, blue}, {}},
                                {{contrastBlack, look::rgb(0x1AEBFF)}, {}},
                                {{contrastWhite, look::rgb(0x37006E)}, {}},
                                {{look::Dark, look::rgb(0x2D2D30)}, {}},   // an accent that is nearly the surface
                                {{look::Light, look::rgb(0xFFF100)}, {}},  // and a very light one
                                {{look::Dark, blue}, {.dpi = 144}},
                                {{look::Light, blue}, {.dpi = 192}},
                                {{look::Dark, blue}, {.textPercent = 200}}};
    const BarFacts recording{.length = recorder::Hundredths{340}, .bytes = 13'926};
    const BarFacts longer{.length = recorder::Hundredths{75'900}, .bytes = std::uint64_t{206} << 20};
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
            applyLook(chosen, settings.sizeOfWindowsOwn ? Look::LikeWindows : Look::WithExtras);
            shots.push_back({saving.card().value(), settings, isDark});
            keepWantedButtons(shots.back().card, chosen);
        };
        (void)saving.snipTaken(1);
        keep(dark, {}, true);
        saving.choose(work);
        for (SnipNumber number = 2; number < 9; ++number) {
            (void)saving.snipTaken(number);
            saving.saved(number);
        }
        keep(dark, {}, true);
        std::vector<Shot> variants;
        keep(variants, {}, false);
        keep(variants, {96, 100, true}, true);
        keep(variants, {144, 100}, true);
        std::vector<Shot> large;
        keep(large, {96, 200}, true);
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
        saveToolbars(folder / L"toolbar-and-panel.png");
        saveBars(folder / L"recording-bar.png");
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    return 0;
}
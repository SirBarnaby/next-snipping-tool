// Draws the preview in each of its states into PNG files, to judge its look by eye.
//
//   PreviewPictures <folder>

#include "Picture.h"

#include "core/Saving.h"
#include "ui/PreviewPainter.h"

#include <cmath>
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

struct Shot {
    Card card;
    PreviewSettings settings;
    bool dark = true;
};

// All shots side by side on a gray that stands for the desktop.
void save(const std::vector<Shot>& shots, Size snip, const std::filesystem::path& file) {
    ComPtr<IWICImagingFactory> factory;
    probe::require(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)), "WIC");
    ComPtr<ID2D1Factory> d2d;
    probe::require(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d.GetAddressOf()), "D2D1CreateFactory");
    const PreviewPainter painter;
    const auto measure = [&](std::wstring_view words, int size, int width) { return painter.measure(words, size, width); };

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
        painter.paint(*target.Get(), layouts[i], {shots[i].dark ? look::Dark : look::Light, look::rgb(0x0078D7)},
                      picture.Get());
        probe::require(target->EndDraw(), "drawing a card");
        ComPtr<ID2D1Bitmap> done;
        probe::require(target->GetBitmap(&done), "card bitmap");
        pageTarget->DrawBitmap(done.Get(), D2D1_RECT_F{x, 24, x + room.width, 24 + room.height});
        x += room.width + 24;
    }
    probe::require(pageTarget->EndDraw(), "drawing the page");

    ComPtr<IWICStream> stream;
    probe::require(factory->CreateStream(&stream), "stream");
    probe::require(stream->InitializeFromFilename(file.c_str(), GENERIC_WRITE), "file");
    ComPtr<IWICBitmapEncoder> encoder;
    probe::require(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder), "encoder");
    probe::require(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache), "encoder set-up");
    ComPtr<IWICBitmapFrameEncode> frame;
    probe::require(encoder->CreateNewFrame(&frame, nullptr), "frame");
    probe::require(frame->Initialize(nullptr), "frame set-up");
    probe::require(frame->WriteSource(page.Get(), nullptr), "pixels");
    probe::require(frame->Commit(), "frame commit");
    probe::require(encoder->Commit(), "commit");
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) {
        std::fputs("PreviewPictures <folder>\n", stderr);
        return 2;
    }
    try {
        probe::require(CoInitializeEx(nullptr, COINIT_MULTITHREADED), "CoInitializeEx");
        const std::filesystem::path folder(argv[1]);
        const Folder work{L"D:\\Client work", L"Client work"};
        std::vector<Shot> dark;
        Saving saving({L"C:\\Screenshots", L"Screenshots"});
        const auto keep = [&](std::vector<Shot>& shots, PreviewSettings settings, bool isDark) {
            settings.savingIsOn = saving.chosen().has_value();
            shots.push_back({saving.card(settings.likeWindows).value(), settings, isDark});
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
        keep(variants, {96, 100, true, true}, true);
        keep(variants, {144, 100, false, true}, true);
        std::vector<Shot> large;
        keep(large, {96, 200, false, true}, true);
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
        keep(large, {96, 200, false, true}, true);
        save(dark, {1200, 760}, folder / L"preview-states.png");
        save(variants, {1200, 760}, folder / L"preview-variants.png");
        save(large, {300, 500}, folder / L"preview-large-text.png");
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    return 0;
}
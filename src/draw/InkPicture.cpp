#include "draw/InkPicture.h"

#include "win/Com.h"

#include <d2d1_1.h>
#include <d3d11.h>
#include <inkrenderer.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <variant>

namespace snip::draw {

namespace {

constexpr D2D1_PIXEL_FORMAT Format{DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED};

void divideByAlpha(Image& image) {
    const auto pixels = image.pixels();
    for (std::size_t i = 0; i < pixels.size(); i += Image::BytesPerPixel) {
        const auto alpha = std::to_integer<unsigned>(pixels[i + 3]);
        for (std::size_t color = i; alpha != 255 && color < i + 3; ++color) {
            const auto value = std::to_integer<unsigned>(pixels[color]);
            pixels[color] = static_cast<std::byte>(alpha == 0 ? 0 : std::min(255u, (value * 255 + alpha / 2) / alpha));
        }
    }
}

ComPtr<ID2D1DeviceContext> makeContext() {
    // On the processor. It is quick enough for one picture, and it can't be lost halfway.
    ComPtr<ID3D11Device> device;
    require(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0,
                              D3D11_SDK_VERSION, &device, nullptr, nullptr),
            "D3D11CreateDevice");
    ComPtr<IDXGIDevice> chip;
    require(device.As(&chip), "IDXGIDevice");
    ComPtr<ID2D1Factory1> factory;
    require(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf()), "D2D1CreateFactory");
    ComPtr<ID2D1Device> drawing;
    require(factory->CreateDevice(chip.Get(), &drawing), "ID2D1Device");
    ComPtr<ID2D1DeviceContext> context;
    require(drawing->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &context), "ID2D1DeviceContext");
    return context;
}

ComPtr<ID2D1Bitmap1> makeBitmap(ID2D1DeviceContext& context, D2D1_SIZE_U size, D2D1_BITMAP_OPTIONS options,
                                const Image* image = nullptr) {
    ComPtr<ID2D1Bitmap1> bitmap;
    require(context.CreateBitmap(size, image ? image->pixels().data() : nullptr,
                                 image ? static_cast<UINT32>(image->stride()) : 0,
                                 D2D1::BitmapProperties1(options, Format), &bitmap),
            "a bitmap");
    return bitmap;
}

void write(ID2D1DeviceContext& context, const Words& words, const Rect& place, ui::Fonts& fonts) {
    const auto part = [&](int shift) { return static_cast<float>(words.color >> shift & 0xFF) / 255; };
    ComPtr<ID2D1SolidColorBrush> brush;
    require(context.CreateSolidColorBrush({part(16), part(8), part(0), 1}, &brush), "CreateSolidColorBrush");
    // Every pixel can end up in another program, on another screen.
    context.SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    context.DrawText(words.text.data(), static_cast<UINT32>(words.text.size()),
                     fonts.get(ui::Font::Words, words.size, ui::Align::Left, ui::Lines::Break),
                     {static_cast<float>(place.left), static_cast<float>(place.top), static_cast<float>(place.right), static_cast<float>(place.bottom)},
                     brush.Get(), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
}

// Where the lines break. The same on the screen and in the file.
Rect roomOf(const Words& words, const Rect& whole) {
    return {words.at.x, words.at.y, std::max(words.at.x + 1, whole.right), std::max(words.at.y + 1, whole.bottom)};
}

// Only what is on the picture, since nobody ever sees the rest, and a long text would need more room
// than the graphics chip has.
Rect placeOf(const Words& words, const Rect& whole, ui::Fonts& fonts) {
    const ui::Size size = fonts.measure(words.text, words.size, std::max(1, whole.right - words.at.x));
    // Some letters reach over their own place, such as a j to the left.
    const int over = words.size / 4;
    return Rect{words.at.x - over, words.at.y, words.at.x + size.width + over, words.at.y + size.height}.intersected(whole);
}

Image readBack(ID2D1DeviceContext& context, ID2D1Bitmap1& target, D2D1_SIZE_U size) {
    const auto readable = makeBitmap(context, size, D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW);
    require(readable->CopyFromBitmap(nullptr, &target, nullptr), "reading what was drawn");
    D2D1_MAPPED_RECT rows{};
    require(readable->Map(D2D1_MAP_OPTIONS_READ, &rows), "reading what was drawn");
    Image result = Image::fromRows(size.width, size.height,
                                   {reinterpret_cast<const std::byte*>(rows.bits), std::size_t{rows.pitch} * size.height},
                                   rows.pitch);
    readable->Unmap();
    return result;
}

Image draw(const Image& picture, const StrokeOf& strokeOf, const Sheet& sheet, const Rect& part, bool withRest) {
    const Image source = multipliedByAlpha(picture);
    const D2D1_SIZE_U size{static_cast<UINT32>(part.width()), static_cast<UINT32>(part.height())};
    const Rect whole{0, 0, static_cast<int>(picture.width()), static_cast<int>(picture.height())};
    ui::Fonts fonts;
    const auto isGround = groundOf(sheet, [&](const Mark& mark) { return boundsOf(mark, strokeOf, whole, fonts); });
    const auto places = blurredPlaces(sheet);

    const auto context = makeContext();
    const auto page = makeBitmap(*context.Get(), {source.width(), source.height()}, D2D1_BITMAP_OPTIONS_NONE, &source);
    const auto target = makeBitmap(*context.Get(), size, D2D1_BITMAP_OPTIONS_TARGET);
    ComPtr<IInkD2DRenderer> ink;
    require(CoCreateInstance(__uuidof(InkD2DRenderer), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&ink)), "InkD2DRenderer");
    const auto drawStrokes = [&](const winrt::Windows::Foundation::Collections::IVector<InkStroke>& strokes) {
        // High contrast is about the screen. The colors in the file stay those that were chosen.
        const Strokes all = strokes;
        require(ink->Draw(context.Get(), all.as<::IUnknown>().get(), FALSE), "drawing the strokes");
    };
    const auto drawWords = [&](const Words& words) {
        write(*context.Get(), words, roomOf(words, whole), fonts);
    };

    context->SetTarget(target.Get());
    context->BeginDraw();
    context->Clear();
    context->SetTransform(D2D1::Matrix3x2F::Translation(static_cast<float>(-part.left), static_cast<float>(-part.top)));
    context->DrawBitmap(page.Get());
    for (std::size_t i = 0; i < sheet.marks.size(); ++i) {
        const Mark& mark = sheet.marks[i];
        if (!isGround[i]) {
            continue;
        }
        if (const auto* const blur = std::get_if<Blur>(&mark)) {
            const Image hidden = blurred(picture, *blur, places);
            const auto bitmap = makeBitmap(*context.Get(), {hidden.width(), hidden.height()}, D2D1_BITMAP_OPTIONS_NONE, &hidden);
            const D2D1_RECT_F place{static_cast<float>(blur->area.left), static_cast<float>(blur->area.top), static_cast<float>(blur->area.right),
                                    static_cast<float>(blur->area.bottom)};
            context->DrawBitmap(bitmap.Get(), place, 1, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
        } else if (const auto* const words = std::get_if<Words>(&mark)) {
            drawWords(*words);
        } else {
            drawStrokes(winrt::single_threaded_vector<InkStroke>({strokeOf(std::get<StrokeNumber>(mark))}));
        }
    }
    if (withRest) {
        const auto strokes = winrt::single_threaded_vector<InkStroke>();
        for (std::size_t i = 0; i < sheet.marks.size(); ++i) {
            if (const auto* const stroke = std::get_if<StrokeNumber>(&sheet.marks[i]); stroke && !isGround[i]) {
                strokes.Append(strokeOf(*stroke));
            }
        }
        if (strokes.Size() > 0) {
            drawStrokes(strokes);
        }
        for (std::size_t i = 0; i < sheet.marks.size(); ++i) {
            if (const auto* const words = std::get_if<Words>(&sheet.marks[i]); words && !isGround[i]) {
                drawWords(*words);
            }
        }
    }
    require(context->EndDraw(), "drawing on the snip");
    Image result = readBack(*context.Get(), *target.Get(), size);
    divideByAlpha(result);
    return result;
}

}  // namespace

Rect boundsOf(const Mark& mark, const StrokeOf& strokeOf, const Rect& whole, ui::Fonts& fonts) {
    if (const auto* const blur = std::get_if<Blur>(&mark)) {
        return blur->area;
    }
    if (const auto* const words = std::get_if<Words>(&mark)) {
        return placeOf(*words, whole, fonts);
    }
    const auto place = strokeOf(std::get<StrokeNumber>(mark)).BoundingRect();
    return {static_cast<int>(std::floor(place.X)), static_cast<int>(std::floor(place.Y)), static_cast<int>(std::ceil(place.X + place.Width)),
            static_cast<int>(std::ceil(place.Y + place.Height))};
}

WrittenWords writtenWords(const Words& words, const Rect& whole) {
    ui::Fonts fonts;
    const Rect place = placeOf(words, whole, fonts);
    if (place.empty()) {
        return {.place = {}, .picture = Image(1, 1)};
    }
    const D2D1_SIZE_U size{static_cast<UINT32>(place.width()), static_cast<UINT32>(place.height())};
    const auto context = makeContext();
    const auto target = makeBitmap(*context.Get(), size, D2D1_BITMAP_OPTIONS_TARGET);
    context->SetTarget(target.Get());
    context->BeginDraw();
    context->Clear();
    context->SetTransform(D2D1::Matrix3x2F::Translation(static_cast<float>(-place.left), static_cast<float>(-place.top)));
    write(*context.Get(), words, roomOf(words, whole), fonts);
    require(context->EndDraw(), "drawing the words");
    return {.place = place, .picture = readBack(*context.Get(), *target.Get(), size)};
}

Image drawnOn(const Image& picture, const StrokeOf& strokeOf, const Sheet& sheet) { return draw(picture, strokeOf, sheet, sheet.crop, true); }

Image groundPicture(const Image& picture, const StrokeOf& strokeOf, const Sheet& sheet) {
    return draw(picture, strokeOf, sheet, {0, 0, static_cast<int>(picture.width()), static_cast<int>(picture.height())}, false);
}

}  // namespace snip::draw

#include "draw/InkPicture.h"

#include <d3d11.h>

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

}  // namespace

void SheetPainter::getReady() {
    if (context_) {
        return;
    }
    const Image source = multipliedByAlpha(picture_);
    auto context = makeContext();
    page_ = makeBitmap(*context.Get(), {source.width(), source.height()}, D2D1_BITMAP_OPTIONS_NONE, &source);
    require(CoCreateInstance(__uuidof(InkD2DRenderer), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(ink_.ReleaseAndGetAddressOf())),
            "InkD2DRenderer");
    context_ = std::move(context);
}

// One part of the picture, in whose units everything is drawn.
Image SheetPainter::paint(const Rect& part, const Draw& draw) {
    getReady();
    try {
        const D2D1_SIZE_U size{static_cast<UINT32>(part.width()), static_cast<UINT32>(part.height())};
        const auto target = makeBitmap(*context_.Get(), size, D2D1_BITMAP_OPTIONS_TARGET);
        context_->SetTarget(target.Get());
        context_->BeginDraw();
        context_->Clear();
        context_->SetTransform(D2D1::Matrix3x2F::Translation(static_cast<float>(-part.left), static_cast<float>(-part.top)));
        draw(*context_.Get());
        require(context_->EndDraw(), "drawing on the snip");
        Image result = readBack(*context_.Get(), *target.Get(), size);
        context_->SetTarget(nullptr);
        return result;
    } catch (...) {
        context_.Reset();  // it may be in the middle of something, so the next one begins anew
        throw;
    }
}

void SheetPainter::write(const Words& words) {
    ComPtr<ID2D1SolidColorBrush> brush;
    require(context_->CreateSolidColorBrush(ui::toF(look::rgb(words.color)), &brush), "CreateSolidColorBrush");
    // Every pixel can end up in another program, on another screen.
    context_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    // Where the lines break, the same on the screen and in the file.
    const Rect whole = picture_.whole();
    const Rect room{words.at.x, words.at.y, std::max(words.at.x + 1, whole.right), std::max(words.at.y + 1, whole.bottom)};
    context_->DrawText(words.text.data(), static_cast<UINT32>(words.text.size()),
                       fonts_.get(ui::Font::Words, words.size, ui::Align::Left, ui::Lines::Break), ui::toF(room), brush.Get(),
                       D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
}

// Only what is on the picture, since nobody ever sees the rest, and a long text would need more room
// than the graphics chip has.
Rect SheetPainter::placeOf(const Words& words) {
    const Rect whole = picture_.whole();
    const ui::Size size = fonts_.measure(words.text, words.size, std::max(1, whole.right - words.at.x));
    // Some letters reach over their own place, such as a j to the left.
    const int over = words.size / 4;
    return Rect{words.at.x - over, words.at.y, words.at.x + size.width + over, words.at.y + size.height}.intersected(whole);
}

Rect SheetPainter::boundsOf(const Mark& mark, const StrokeOf& strokeOf) {
    if (const auto* const blur = std::get_if<Blur>(&mark)) {
        return blur->area;
    }
    if (const auto* const words = std::get_if<Words>(&mark)) {
        return placeOf(*words);
    }
    const auto place = strokeOf(std::get<StrokeNumber>(mark)).BoundingRect();
    return {static_cast<int>(std::floor(place.X)), static_cast<int>(std::floor(place.Y)), static_cast<int>(std::ceil(place.X + place.Width)),
            static_cast<int>(std::ceil(place.Y + place.Height))};
}

WrittenWords SheetPainter::written(const Words& words) {
    const Rect place = placeOf(words);
    return place.empty() ? WrittenWords{.place = {}, .picture = Image(1, 1)}
                         : WrittenWords{.place = place, .picture = paint(place, [&](ID2D1DeviceContext&) { write(words); })};
}

Image SheetPainter::shown(const StrokeOf& strokeOf, const Sheet& sheet) {
    return paint(sheet.crop, [&](ID2D1DeviceContext& context) {
        const auto drawStrokes = [&](const winrt::Windows::Foundation::Collections::IVector<InkStroke>& strokes) {
            // High contrast is about the screen. The colors in the file stay those that were chosen.
            const Strokes all = strokes;
            require(ink_->Draw(&context, all.as<::IUnknown>().get(), FALSE), "drawing the strokes");
        };
        const auto places = blurredPlaces(sheet);
        const Layers layers = layersOf(sheet, [&](const Mark& mark) { return boundsOf(mark, strokeOf); });
        context.DrawBitmap(page_.Get());
        for (const std::size_t i : layers.ground) {
            const Mark& mark = sheet.marks[i];
            if (const auto* const blur = std::get_if<Blur>(&mark)) {
                const Image hidden = blurred(picture_, *blur, places);
                const auto bitmap = makeBitmap(context, {hidden.width(), hidden.height()}, D2D1_BITMAP_OPTIONS_NONE, &hidden);
                context.DrawBitmap(bitmap.Get(), ui::toF(blur->area), 1, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
            } else if (const auto* const words = std::get_if<Words>(&mark)) {
                write(*words);
            } else {
                drawStrokes(winrt::single_threaded_vector<InkStroke>({strokeOf(std::get<StrokeNumber>(mark))}));
            }
        }
        const auto strokes = winrt::single_threaded_vector<InkStroke>();
        for (const std::size_t i : layers.strokes) {
            strokes.Append(strokeOf(std::get<StrokeNumber>(sheet.marks[i])));
        }
        if (strokes.Size() > 0) {
            drawStrokes(strokes);
        }
        for (const std::size_t i : layers.words) {
            write(std::get<Words>(sheet.marks[i]));
        }
    });
}

Image SheetPainter::drawn(const StrokeOf& strokeOf, const Sheet& sheet) {
    Image result = shown(strokeOf, sheet);
    divideByAlpha(result);
    return result;
}

}  // namespace snip::draw

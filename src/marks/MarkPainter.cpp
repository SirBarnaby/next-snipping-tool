#include "marks/MarkPainter.h"

#include "theme/Look.h"

#include <d3d11.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.Numerics.h>
#include <winrt/Windows.UI.Input.Inking.h>

namespace snip::marks {
namespace {

using winrt::Windows::UI::Input::Inking::InkDrawingAttributes;
using winrt::Windows::UI::Input::Inking::InkPoint;
using winrt::Windows::UI::Input::Inking::InkStroke;
using winrt::Windows::UI::Input::Inking::InkStrokeBuilder;
using winrt::Windows::UI::Input::Inking::PenTipShape;

constexpr std::uint32_t Black = 0x000000;

ComPtr<ID2D1DeviceContext> makeContext() {
    // On the processor. It is quick enough for one mark, and it can't be lost halfway.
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

ComPtr<ID2D1Bitmap1> makeBitmap(ID2D1DeviceContext& context, D2D1_SIZE_U size, D2D1_BITMAP_OPTIONS options) {
    ComPtr<ID2D1Bitmap1> bitmap;
    require(context.CreateBitmap(size, nullptr, 0,
                                 D2D1::BitmapProperties1(options, {DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED}), &bitmap),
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

void fade(Image& image, int opacity) {
    if (opacity < 100) {
        for (std::byte& each : image.pixels()) {
            each = static_cast<std::byte>((std::to_integer<int>(each) * opacity + 50) / 100);
        }
    }
}

Rect grownBy(const Rect& rect, int by) noexcept { return {rect.left - by, rect.top - by, rect.right + by, rect.bottom + by}; }

InkStroke strokeOf(const Ink& ink) {
    const Pen& pen = ink.pen;
    const bool isPencil = pen.kind == Pen::Kind::Pencil;
    InkDrawingAttributes look = isPencil ? InkDrawingAttributes::CreateForPencil() : InkDrawingAttributes();
    if (isPencil) {
        look.PencilProperties().Opacity(pen.pencilOpacity);
    } else {
        look.PenTip(pen.isSquare ? PenTipShape::Rectangle : PenTipShape::Circle);
        look.PenTipTransform({pen.tilt.across1, pen.tilt.across2, pen.tilt.down1, pen.tilt.down2, 0, 0});
    }
    look.Size({pen.width, pen.height});
    look.FitToCurve(pen.isSmooth);
    look.IgnorePressure(pen.ignoresPressure);
    look.IgnoreTilt(pen.ignoresTilt);

    const auto spots = winrt::single_threaded_vector<InkPoint>();
    for (const InkSpot& spot : *ink.spots) {
        spots.Append(InkPoint({spot.x, spot.y}, spot.pressure, spot.tiltX, spot.tiltY, spot.time));
    }
    InkStrokeBuilder builder;
    builder.SetDefaultDrawingAttributes(look);
    const Shift& to = ink.shift;
    return builder.CreateStrokeFromInkPoints(spots, {to.acrossX, to.acrossY, to.downX, to.downY, to.byX, to.byY});
}

}  // namespace

void MarkPainter::getReady() {
    if (context_) {
        return;
    }
    auto context = makeContext();
    ComPtr<ID2D1Factory> factory;
    context->GetFactory(&factory);
    require(factory->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND),
                                       nullptr, 0, round_.ReleaseAndGetAddressOf()),
            "CreateStrokeStyle");
    require(CoCreateInstance(__uuidof(InkD2DRenderer), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(ink_.ReleaseAndGetAddressOf())),
            "InkD2DRenderer");
    // Every pixel can end up in another program, on another screen.
    context->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    context_ = std::move(context);
}

// Everything is drawn in pixels of the whole picture.
Image MarkPainter::painted(const Rect& part, const Draw& draw) {
    getReady();
    try {
        const D2D1_SIZE_U size{static_cast<UINT32>(part.width()), static_cast<UINT32>(part.height())};
        const auto target = makeBitmap(*context_.Get(), size, D2D1_BITMAP_OPTIONS_TARGET);
        context_->SetTarget(target.Get());
        context_->BeginDraw();
        context_->Clear();
        context_->SetTransform(D2D1::Matrix3x2F::Translation(static_cast<float>(-part.left), static_cast<float>(-part.top)));
        draw();
        require(context_->EndDraw(), "painting a mark");
        Image result = readBack(*context_.Get(), *target.Get(), size);
        context_->SetTarget(nullptr);
        return result;
    } catch (...) {
        context_.Reset();  // it may be in the middle of something, so the next one begins anew
        throw;
    }
}

Mark MarkPainter::measured(Mark mark) {
    if (auto* const words = std::get_if<Words>(&mark.what)) {
        const ui::Size size = fonts_.measure(words->text, mark.style.width, std::max(1, words->room));
        words->taken = {size.width, size.height};
    }
    return mark;
}

MarkPicture MarkPainter::paint(const Mark& mark, const Rect& picture) {
    if (const auto* const ink = std::get_if<Ink>(&mark.what)) {
        try {
            return paintInk(*ink, mark.style, picture);
        } catch (const winrt::hresult_error& error) {
            require(error.code(), "a line by hand");  // as all other failures here
            throw;
        }
    }
    const Rect part = reachOf(mark).intersected(picture);
    if (part.empty()) {
        return {};
    }
    Image image = painted(part, [&] {
        std::visit(
            [&]<typename What>(const What& what) {
                if constexpr (!std::is_same_v<What, Ink>) {
                    draw(what, mark.style);
                }
            },
            mark.what);
    });
    fade(image, mark.style.opacity);
    return MarkPicture({part.left, part.top}, image);
}

// Windows itself draws them, so that they look just as in its own programs.
MarkPicture MarkPainter::paintInk(const Ink& ink, const Style& style, const Rect& picture) {
    if (!ink.spots || ink.spots->empty()) {
        return {};
    }
    const InkStroke stroke = strokeOf(ink);
    const bool isHighlighter = ink.pen.kind == Pen::Kind::Highlighter;
    // Of a highlighter only counts what it covers, see MarkPicture.
    const std::uint32_t color = isHighlighter ? Black : style.color;
    InkDrawingAttributes look = stroke.DrawingAttributes();
    look.Color({255, static_cast<std::uint8_t>(color >> 16), static_cast<std::uint8_t>(color >> 8), static_cast<std::uint8_t>(color)});
    stroke.DrawingAttributes(look);

    const auto place = stroke.BoundingRect();
    const Rect all{static_cast<int>(std::floor(place.X)), static_cast<int>(std::floor(place.Y)), static_cast<int>(std::ceil(place.X + place.Width)),
                   static_cast<int>(std::ceil(place.Y + place.Height))};
    const Rect part = grownBy(all, 1).intersected(picture);
    if (part.empty()) {
        return {};
    }
    Image image = painted(part, [&] {
        const winrt::Windows::Foundation::Collections::IIterable<InkStroke> strokes = winrt::single_threaded_vector<InkStroke>({stroke});
        // High contrast is about the screen. The colors in the picture stay those that were chosen.
        require(ink_->Draw(context_.Get(), strokes.as<::IUnknown>().get(), FALSE), "drawing a line");
    });
    fade(image, style.opacity);
    return MarkPicture({part.left, part.top}, image, isHighlighter ? std::optional(style.color) : std::nullopt);
}

// Everything that it can touch.
Rect MarkPainter::reachOf(const Mark& mark) {
    const Style& style = mark.style;
    if (const auto* const shape = std::get_if<Shape>(&mark.what)) {
        Rect all = frameOf(mark);
        for (const Spot& spot : lineOf(*shape, style.width)) {  // the head of an arrow is wider
            const Point at{static_cast<int>(spot.x), static_cast<int>(spot.y)};
            all = {std::min(all.left, at.x), std::min(all.top, at.y), std::max(all.right, at.x), std::max(all.bottom, at.y)};
        }
        return grownBy(all, style.width + 2);
    }
    // Some letters reach over their own place, such as a j to the left.
    return grownBy(frameOf(mark), std::holds_alternative<Words>(mark.what) ? style.width / 4 + 1 : 1);
}

ComPtr<ID2D1SolidColorBrush> MarkPainter::brush(std::uint32_t color) {
    ComPtr<ID2D1SolidColorBrush> brush;
    require(context_->CreateSolidColorBrush(ui::toF(look::rgb(color)), &brush), "CreateSolidColorBrush");
    return brush;
}

void MarkPainter::draw(const Shape& shape, const Style& style) {
    // A line with an odd width lies in the middle of its pixels, or it would be blurred.
    const float half = style.width % 2 == 0 ? 0 : 0.5f;
    const auto width = static_cast<float>(style.width);
    const auto line = brush(style.color);
    const auto fill = style.fill ? brush(*style.fill) : nullptr;
    const Rect frame = Rect::between(shape.from, shape.to);
    const D2D1_RECT_F place{static_cast<float>(frame.left) + half, static_cast<float>(frame.top) + half, static_cast<float>(frame.right) + half,
                            static_cast<float>(frame.bottom) + half};
    if (shape.kind == Shape::Kind::Ellipse) {
        const D2D1_ELLIPSE ellipse{{(place.left + place.right) / 2, (place.top + place.bottom) / 2}, (place.right - place.left) / 2, (place.bottom - place.top) / 2};
        if (fill) {
            context_->FillEllipse(ellipse, fill.Get());
        }
        context_->DrawEllipse(ellipse, line.Get(), width);
        return;
    }
    if (shape.kind == Shape::Kind::Box) {
        const float corner = roundness(style, frame);
        const D2D1_ROUNDED_RECT box{place, corner, corner};
        if (fill) {
            context_->FillRoundedRectangle(box, fill.Get());
        }
        corner > 0 ? context_->DrawRoundedRectangle(box, line.Get(), width) : context_->DrawRectangle(place, line.Get(), width);
        return;
    }
    const std::vector<Spot> spots = lineOf(shape, style.width);
    if (spots.empty()) {
        return;
    }
    // As one line, or its parts would show where they meet.
    ComPtr<ID2D1Factory> factory;
    context_->GetFactory(&factory);
    ComPtr<ID2D1PathGeometry> path;
    require(factory->CreatePathGeometry(&path), "CreatePathGeometry");
    ComPtr<ID2D1GeometrySink> sink;
    require(path->Open(&sink), "a line");
    sink->BeginFigure({spots.front().x + half, spots.front().y + half}, D2D1_FIGURE_BEGIN_HOLLOW);
    for (const Spot& spot : spots) {
        sink->AddLine({spot.x + half, spot.y + half});
    }
    sink->EndFigure(D2D1_FIGURE_END_OPEN);
    require(sink->Close(), "a line");
    context_->DrawGeometry(path.Get(), line.Get(), width, round_.Get());
}

void MarkPainter::draw(const Words& words, const Style& style) {
    const Rect frame{words.at.x, words.at.y, words.at.x + words.taken.width, words.at.y + words.taken.height};
    if (style.fill) {
        const int beside = besideWords(style);
        const Rect ground{frame.left - beside, frame.top, frame.right + beside, frame.bottom};
        const float corner = roundness(style, ground);
        context_->FillRoundedRectangle(D2D1_ROUNDED_RECT{ui::toF(ground), corner, corner}, brush(*style.fill).Get());
    }
    // The lines break where they did when it was measured.
    const Rect room{frame.left, frame.top, frame.left + std::max(1, words.room), std::max(frame.top + 1, frame.bottom)};
    context_->DrawText(words.text.data(), static_cast<UINT32>(words.text.size()),
                       fonts_.get(ui::Font::Words, style.width, ui::Align::Left, ui::Lines::Break), ui::toF(room), brush(style.color).Get(),
                       D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
}

void MarkPainter::draw(const Step& step, const Style& style) {
    const auto reach = static_cast<float>(marks::reachOf(step, style));
    const D2D1_POINT_2F middle{static_cast<float>(step.at.x), static_cast<float>(step.at.y)};
    context_->FillEllipse({middle, reach, reach}, brush(style.color).Get());
    const std::wstring number = std::to_wstring(step.number);
    const int font = numberFont(step, style);
    const ui::Size size = fonts_.measure(number, font, 10'000);
    // Digits lie lower than the middle of their line, by this much of their size.
    constexpr float Lower = 0.064f;
    const float top = middle.y - static_cast<float>(size.height) / 2 - Lower * static_cast<float>(font);
    const D2D1_RECT_F room{middle.x - 2 * reach, top, middle.x + 2 * reach, top + static_cast<float>(size.height)};
    context_->DrawText(number.data(), static_cast<UINT32>(number.size()), fonts_.get(ui::Font::Words, font, ui::Align::Center, ui::Lines::OneWithDots),
                       room, brush(numberColor(style)).Get());
}

}  // namespace snip::marks

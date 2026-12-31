#include "ui/Canvas.h"

#include <cmath>

namespace snip::ui {

D2D1_RECT_F toF(const Rect& rect) noexcept {
    return {static_cast<float>(rect.left), static_cast<float>(rect.top), static_cast<float>(rect.right),
            static_cast<float>(rect.bottom)};
}

D2D1_COLOR_F toF(look::Color color) noexcept {
    return {static_cast<float>(color.red) / 255, static_cast<float>(color.green) / 255,
            static_cast<float>(color.blue) / 255, static_cast<float>(color.alpha) / 255};
}

namespace {

D2D1_ELLIPSE circleIn(const Rect& place, float inset) {
    const D2D1_RECT_F edges = toF(place);
    return {{(edges.left + edges.right) / 2, (edges.top + edges.bottom) / 2},
            (edges.right - edges.left) / 2 - inset,
            (edges.bottom - edges.top) / 2 - inset};
}

}  // namespace

Fonts::Fonts() {
    require(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), &factory_), "DWriteCreateFactory");
}

IDWriteTextFormat* Fonts::get(Font font, int size, Align align, Lines lines) {
    ComPtr<IDWriteTextFormat>& format = formats_[{font, size, align, lines}];
    if (!format) {
        ComPtr<IDWriteTextFormat> made;
        require(factory_->CreateTextFormat(font == Font::Icons ? look::font::Icons : look::font::Words, nullptr,
                                           font == Font::Strong ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
                                           DWRITE_FONT_STYLE_NORMAL,
                                           DWRITE_FONT_STRETCH_NORMAL, static_cast<float>(size), L"en-us", &made),
                "CreateTextFormat");
        if (align == Align::Center) {
            require(made->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER), "SetTextAlignment");
        }
        if (lines == Lines::OneWithDots) {
            ComPtr<IDWriteInlineObject> dots;
            require(factory_->CreateEllipsisTrimmingSign(made.Get(), &dots), "CreateEllipsisTrimmingSign");
            const DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
            require(made->SetTrimming(&trimming, dots.Get()), "SetTrimming");
            require(made->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP), "SetWordWrapping");
        } else {
            // Between words if it can, inside a long name if it must.
            require(made->SetWordWrapping(DWRITE_WORD_WRAPPING_EMERGENCY_BREAK), "SetWordWrapping");
        }
        if (align == Align::Center || lines == Lines::OneWithDots) {
            require(made->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER), "SetParagraphAlignment");
        }
        format = std::move(made);
    }
    return format.Get();
}

Size Fonts::measure(std::wstring_view words, int size, int width) {
    ComPtr<IDWriteTextLayout> layout;
    require(factory_->CreateTextLayout(words.data(), static_cast<UINT32>(words.size()),
                                       get(Font::Words, size, Align::Left, Lines::Break), static_cast<float>(width),
                                       10000.0f, &layout),
            "CreateTextLayout");
    DWRITE_TEXT_METRICS metrics{};
    require(layout->GetMetrics(&metrics), "GetMetrics");
    return {static_cast<int>(std::ceil(metrics.width)), static_cast<int>(std::ceil(metrics.height))};
}

Canvas::Canvas(ID2D1RenderTarget& target, Fonts& fonts) : target_(target), fonts_(fonts) {
    require(target.CreateSolidColorBrush(D2D1_COLOR_F{}, &brush_), "CreateSolidColorBrush");
}

void Canvas::clear(look::Color color) const {
    target_.Clear(toF(color));
}

void Canvas::fill(const Rect& place, look::Color color) const {
    if (!place.empty()) {
        brush_->SetColor(toF(color));
        target_.FillRectangle(toF(place), brush_.Get());
    }
}

void Canvas::disc(const Rect& place, look::Color color) const {
    brush_->SetColor(toF(color));
    target_.FillEllipse(circleIn(place, 0), brush_.Get());
}

void Canvas::ring(const Rect& place, int width, look::Color color) const {
    brush_->SetColor(toF(color));
    // The line lies on both sides of its circle.
    target_.DrawEllipse(circleIn(place, static_cast<float>(width) / 2), brush_.Get(), static_cast<float>(width));
}

void Canvas::frame(const Rect& place, int width, look::Color color) const {
    fill({place.left, place.top, place.right, place.top + width}, color);
    fill({place.left, place.bottom - width, place.right, place.bottom}, color);
    fill({place.left, place.top + width, place.left + width, place.bottom - width}, color);
    fill({place.right - width, place.top + width, place.right, place.bottom - width}, color);
}

void Canvas::picture(const Rect& place, ID2D1Bitmap* bitmap) const {
    if (bitmap && !place.empty()) {
        target_.DrawBitmap(bitmap, toF(place), 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    }
}

void Canvas::words(const Rect& place, std::wstring_view words, int size, look::Color color, Align align,
                   Lines lines) const {
    write(place, words, fonts_.get(Font::Words, size, align, lines), color);
}

void Canvas::strong(const Rect& place, std::wstring_view words, int size, look::Color color) const {
    write(place, words, fonts_.get(Font::Strong, size, Align::Left, Lines::Break), color);
}

void Canvas::beak(const Rect& place, look::Color color) const {
    const D2D1_RECT_F edges = toF(place);
    ComPtr<ID2D1Factory> factory;
    target_.GetFactory(&factory);
    ComPtr<ID2D1PathGeometry> path;
    ComPtr<ID2D1GeometrySink> sink;
    require(factory->CreatePathGeometry(&path), "a beak");
    require(path->Open(&sink), "a beak");
    sink->BeginFigure({edges.left, edges.bottom}, D2D1_FIGURE_BEGIN_FILLED);
    sink->AddLine({(edges.left + edges.right) / 2, edges.top});
    sink->AddLine({edges.right, edges.bottom});
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    require(sink->Close(), "a beak");
    brush_->SetColor(toF(color));
    target_.FillGeometry(path.Get(), brush_.Get());
}

void Canvas::icon(const Rect& place, wchar_t icon, int size, look::Color color) const {
    write(place, {&icon, 1}, fonts_.get(Font::Icons, size, Align::Center, Lines::Break), color);
}

Canvas::Held::Held(const Canvas& canvas, const Rect& button, bool isHeld) : target_(canvas.target_) {
    target_.GetTransform(&before_);
    if (isHeld) {
        const auto middle = D2D1::Point2F(static_cast<float>(button.left + button.right) / 2, static_cast<float>(button.top + button.bottom) / 2);
        target_.SetTransform(D2D1::Matrix3x2F::Scale(look::HeldButton, look::HeldButton, middle) * *D2D1::Matrix3x2F::ReinterpretBaseType(&before_));
    }
}

Canvas::Held::~Held() {
    target_.SetTransform(before_);
}

void Canvas::write(const Rect& place, std::wstring_view words, IDWriteTextFormat* format, look::Color color) const {
    brush_->SetColor(toF(color));
    target_.DrawText(words.data(), static_cast<UINT32>(words.size()), format, toF(place), brush_.Get(),
                     D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

}  // namespace snip::ui

#include "ui/PreviewPainter.h"

#include <cmath>

namespace snip::ui {

namespace {

constexpr wchar_t CloseIcon[] = L"\xE711";

D2D1_RECT_F toF(const Rect& rect) {
    return {static_cast<float>(rect.left), static_cast<float>(rect.top), static_cast<float>(rect.right),
            static_cast<float>(rect.bottom)};
}

D2D1_COLOR_F toF(look::Color color) {
    return {static_cast<float>(color.red) / 255, static_cast<float>(color.green) / 255,
            static_cast<float>(color.blue) / 255, static_cast<float>(color.alpha) / 255};
}

}  // namespace

PreviewPainter::PreviewPainter() {
    require(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), &words_), "DWriteCreateFactory");
}

IDWriteTextFormat* PreviewPainter::use(Format& kept, const wchar_t* font, int size, bool centered) {
    if (kept.size != size) {
        kept = {};
        require(words_->CreateTextFormat(font, nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                                         DWRITE_FONT_STRETCH_NORMAL, static_cast<float>(size), L"en-us", &kept.format),
                "CreateTextFormat");
        // Between words if it can, inside a long name if it must.
        require(kept.format->SetWordWrapping(DWRITE_WORD_WRAPPING_EMERGENCY_BREAK), "SetWordWrapping");
        if (centered) {
            require(kept.format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER), "SetTextAlignment");
            require(kept.format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER), "SetParagraphAlignment");
        }
        kept.size = size;
    }
    return kept.format.Get();
}

Size PreviewPainter::measure(std::wstring_view words, int fontSize, int width) {
    ComPtr<IDWriteTextLayout> layout;
    require(words_->CreateTextLayout(words.data(), static_cast<UINT32>(words.size()),
                                     use(line_, look::font::Words, fontSize, false), static_cast<float>(width),
                                     10000.0f, &layout),
            "CreateTextLayout");
    DWRITE_TEXT_METRICS metrics{};
    require(layout->GetMetrics(&metrics), "GetMetrics");
    return {static_cast<int>(std::ceil(metrics.width)), static_cast<int>(std::ceil(metrics.height))};
}

void PreviewPainter::paint(ID2D1RenderTarget& target, const PreviewLayout& layout, const PreviewLook& look,
                           ID2D1Bitmap* snip, std::optional<std::size_t> pointed, bool pressed) {
    ComPtr<ID2D1SolidColorBrush> brush;
    require(target.CreateSolidColorBrush(toF(look.palette.text), &brush), "CreateSolidColorBrush");
    const auto color = [&](look::Color wanted) {
        brush->SetColor(toF(wanted));
        return brush.Get();
    };
    const auto write = [&](std::wstring_view words, IDWriteTextFormat* with, const Rect& place, look::Color wanted) {
        target.DrawText(words.data(), static_cast<UINT32>(words.size()), with, toF(place), color(wanted),
                        D2D1_DRAW_TEXT_OPTIONS_CLIP);
    };

    target.Clear(toF(look.palette.surface));
    if (!layout.mark.empty()) {
        target.FillRectangle(toF(layout.mark), color(look.accent));
    }
    for (const PreviewLayout::Words& line : layout.lines) {
        write(line.words, use(line_, look::font::Words, layout.fontSize, false), line.place,
              line.quiet ? look.palette.quietText : look.palette.text);
    }
    write(CloseIcon, use(icon_, look::font::Icons, layout.closeIconSize, true), layout.close, look.palette.quietText);
    if (snip && !layout.picture.empty()) {
        target.DrawBitmap(snip, toF(layout.picture), 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    }
    for (std::size_t i = 0; i < layout.buttons.size(); ++i) {
        const auto& button = layout.buttons[i];
        target.FillRectangle(toF(button.place), color(look.palette.button));
        if (pointed == i) {
            target.FillRectangle(toF(button.place), color(pressed ? look.palette.pressed : look.palette.hover));
        }
        write(button.words, use(label_, look::font::Words, layout.fontSize, true), button.place, look.palette.text);
    }
}

}  // namespace snip::ui

#pragma once

#include "theme/Look.h"
#include "ui/PreviewLayout.h"
#include "win/Com.h"

#include <d2d1.h>
#include <dwrite.h>

#include <cstddef>
#include <optional>
#include <string_view>

namespace snip::ui {

struct PreviewLook {
    look::Palette palette;
    look::Color accent;
};

// Draws the preview into anything Direct2D can draw into.
class PreviewPainter {
public:
    PreviewPainter();

    [[nodiscard]] Size measure(std::wstring_view words, int fontSize, int width);
    // `pointed` is the button under the pointer, `pressed` whether it is held down.
    void paint(ID2D1RenderTarget& target, const PreviewLayout& layout, const PreviewLook& look, ID2D1Bitmap* snip,
               std::optional<std::size_t> pointed = {}, bool pressed = false);

private:
    // Kept for as long as its size stays the same, because making one takes time.
    struct Format {
        ComPtr<IDWriteTextFormat> format;
        int size = 0;
    };
    IDWriteTextFormat* use(Format& kept, const wchar_t* font, int size, bool centered);

    ComPtr<IDWriteFactory> words_;
    Format line_;
    Format label_;
    Format icon_;
};

}  // namespace snip::ui

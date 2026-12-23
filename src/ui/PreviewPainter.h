#pragma once

#include "core/Saving.h"
#include "theme/Look.h"
#include "ui/PreviewLayout.h"
#include "win/Com.h"

#include <d2d1.h>
#include <dwrite.h>

#include <optional>

namespace snip::ui {

struct PreviewLook {
    look::Palette palette;
    look::Color accent;
};

// Draws the preview into anything Direct2D can draw into.
class PreviewPainter {
public:
    PreviewPainter();

    [[nodiscard]] Size measure(std::wstring_view words, int fontSize, int width) const;
    // `pointed` is the button under the pointer, `pressed` whether it is held down.
    void paint(ID2D1RenderTarget& target, const PreviewLayout& layout, const PreviewLook& look, ID2D1Bitmap* snip,
               std::optional<std::size_t> pointed = {}, bool pressed = false) const;

private:
    [[nodiscard]] ComPtr<IDWriteTextFormat> format(const wchar_t* font, int size, DWRITE_WORD_WRAPPING wrapping) const;

    ComPtr<IDWriteFactory> words_;
};

}  // namespace snip::ui

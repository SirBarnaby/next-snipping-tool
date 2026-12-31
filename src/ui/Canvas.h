#pragma once

#include "core/Rect.h"
#include "theme/Look.h"
#include "ui/Measure.h"
#include "win/Com.h"

#include <d2d1.h>
#include <dwrite.h>

#include <map>
#include <string_view>
#include <tuple>

namespace snip::ui {

[[nodiscard]] D2D1_RECT_F toF(const Rect& rect) noexcept;
[[nodiscard]] D2D1_COLOR_F toF(look::Color color) noexcept;

enum class Font { Words, Strong, Icons };
enum class Align { Left, Center };
enum class Lines { Break, OneWithDots };  // what happens to words that are too long

// Fonts at the sizes in use. Kept while the app runs, because making one takes time.
class Fonts {
public:
    Fonts();
    Fonts(const Fonts&) = delete;
    Fonts& operator=(const Fonts&) = delete;

    [[nodiscard]] Size measure(std::wstring_view words, int size, int width);
    [[nodiscard]] IDWriteTextFormat* get(Font font, int size, Align align, Lines lines);

private:
    ComPtr<IDWriteFactory> factory_;
    std::map<std::tuple<Font, int, Align, Lines>, ComPtr<IDWriteTextFormat>> formats_;
};

// Draws the app's few kinds of things into anything Direct2D can draw into. Made for one drawing.
class Canvas {
public:
    Canvas(ID2D1RenderTarget& target, Fonts& fonts);

    void clear(look::Color color) const;
    void fill(const Rect& place, look::Color color) const;
    void disc(const Rect& place, look::Color color) const;
    void ring(const Rect& place, int width, look::Color color) const;  // inside the same circle
    void frame(const Rect& place, int width, look::Color color) const;  // inside the place
    void picture(const Rect& place, ID2D1Bitmap* bitmap) const;
    void words(const Rect& place, std::wstring_view words, int size, look::Color color, Align align = Align::Left,
               Lines lines = Lines::Break) const;
    void strong(const Rect& place, std::wstring_view words, int size, look::Color color) const;  // a title
    void beak(const Rect& place, look::Color color) const;  // a triangle that points up
    void icon(const Rect& place, wchar_t icon, int size, look::Color color) const;

    // A button that is held down goes back a little, as Windows' own do. All of it that is drawn while this lives
    // is a little smaller. One that isn't held is drawn as ever.
    class Held {
    public:
        Held(const Canvas& canvas, const Rect& button, bool isHeld);
        ~Held();
        Held(const Held&) = delete;
        Held& operator=(const Held&) = delete;

    private:
        ID2D1RenderTarget& target_;
        D2D1_MATRIX_3X2_F before_{};
    };

private:
    void write(const Rect& place, std::wstring_view words, IDWriteTextFormat* format, look::Color color) const;

    ID2D1RenderTarget& target_;
    Fonts& fonts_;
    ComPtr<ID2D1SolidColorBrush> brush_;
};

}  // namespace snip::ui

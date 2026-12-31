#pragma once

#include "controls/CropFrameView.h"
#include "marks/MarkLayer.h"
#include "recorder/editor/EditorModel.h"
#include "recorder/editor/FinishedGif.h"
#include "recorder/editor/PictureMaker.h"
#include "recorder/editor/Places.h"
#include "recorder/editor/window/Xaml.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace snip::recorder::editor {

// The large picture, and everything that is done in it with a tool.
class PictureView {
public:
    // What it can't do by itself.
    struct Doors {
        Change change;
        Later later;
        std::function<void()> looked;            // it shows at another size, or pointed() says something else
        std::function<void(Rgb)> picked;         // with the tool for that
        std::function<void(winrt::Windows::Foundation::Point)> menu;  // is wanted here, from the corner of the window
        std::function<std::shared_ptr<const FinishedGif::Known>()> written;  // the GIF as it was written last
        std::function<void()> typed;  // words that aren't in the model yet, see hasWords()
    };
    // What the pointer is over: a pixel of the GIF, or of the recorded picture while it is cropped.
    struct Pointed {
        std::uint32_t x = 0;
        std::uint32_t y = 0;
        Rgb color = 0;

        friend bool operator==(const Pointed&, const Pointed&) = default;
    };

    // Works on the parts of the window named in Markup.h.
    PictureView(const xaml::FrameworkElement& window, EditorModel& model, Doors doors);
    PictureView(const PictureView&) = delete;
    PictureView& operator=(const PictureView&) = delete;

    // Shows what the model says now.
    void refresh();
    // Its size on the screen has changed, or how large a pixel is.
    void fit(look::Color accent);
    void focus() const;
    [[nodiscard]] bool hasFocus() const;

    // What shows, for Narrator.
    [[nodiscard]] std::wstring name() const;
    [[nodiscard]] bool isDragging() const noexcept { return cropDrag_.has_value(); }
    // The picture is always there, so everything that Narrator should say by itself comes from it.
    void say(std::wstring_view words) const { controls::announce(whole_, words); }

    // ---- How large it shows ----

    void zoomTo(std::uint32_t percent);  // or Zoom::Fit
    void zoomBy(bool isLarger);
    // By so many pixels of the window. False if all of it is in view.
    bool move(double right, double down);
    [[nodiscard]] std::uint32_t percent() const noexcept { return place_ ? place_->percent() : 100; }
    [[nodiscard]] const Zoom& zoom() const noexcept { return zoom_; }
    [[nodiscard]] const std::optional<Pointed>& pointed() const noexcept { return pointed_; }

    // ---- Words that somebody is writing on the picture ----

    // They count from now on.
    void endWriting();
    // Whether something would change then.
    [[nodiscard]] bool hasWords() const { return model_.marks().hand().isChanged(layer_.written()); }
    [[nodiscard]] const marks::MarkLayer& layer() const noexcept { return layer_; }

    // The picture at the moment. Null before the first one.
    [[nodiscard]] const PictureMaker::Picture& shown() const noexcept { return shown_; }

private:
    using Point = winrt::Windows::Foundation::Point;
    using PointerEvent = xaml::Input::PointerRoutedEventArgs;

    void bindPointer();
    [[nodiscard]] std::shared_ptr<const gif::Palette> palette();

    void showLatest();
    void draw();
    void showCropFrame();
    void showStroke();
    void showHiding();
    void showMarks();
    void showBrush(std::optional<Point> at);
    void showCursor(Point at, bool isFinger);
    void showMarkCursor(Point at, bool isFinger);
    void showPointed(std::optional<Point> at);
    void show(const Zoom& zoom);

    [[nodiscard]] bool isBusy() const;  // with something that began when the button went down
    void press(const PointerEvent& pointer);
    void hold(const PointerEvent& pointer);  // nobody else counts until it is let go
    [[nodiscard]] bool isHeldBy(const PointerEvent& pointer) const { return heldBy_ == pointer.Pointer().PointerId(); }
    void useTool(Point at, const PointerEvent& pointer);
    void pressMarks(const PointerEvent& pointer);
    void dragMarks(const PointerEvent& pointer);
    void chooseUnder(Point at);
    void hear(const PointerEvent& pointer);
    void drag(Point at, const PointerEvent& pointer);
    void turnWheel(const PointerEvent& pointer);
    void release(bool counts);
    [[nodiscard]] marks::InkSpot spotOf(const winrt::Windows::UI::Input::PointerPoint& point) const;
    [[nodiscard]] double markReach(bool isFinger) const;
    [[nodiscard]] std::optional<CropGrip> gripUnder(Point at, bool isFinger) const;
    [[nodiscard]] std::optional<Pointed> under(Point at) const;

    EditorModel& model_;
    Doors doors_;

    xaml::Controls::UserControl whole_;  // takes the focus
    xaml::Controls::Grid ground_;
    xaml::Controls::Canvas room_;
    xaml::Controls::Image image_;
    xaml::Shapes::Polyline stroke_;
    xaml::Controls::Canvas hiding_;
    std::array<xaml::Shapes::Ellipse, 2> brush_;
    marks::MarkLayer layer_;
    controls::CropFrameView cropFrame_;
    Tool tool_ = Tool::Select;  // that shows now
    look::Color accent_;        // of the cross for choosing a place

    Zoom zoom_;
    std::optional<PicturePlace> place_;
    View placedView_;
    bool waits_ = false;  // for the first picture of another view, since the old one has another shape
    std::optional<Pointed> pointed_;

    PictureMaker::Wanted wanted_;
    PictureMaker::Picture shown_;
    // What the bitmap has of it now.
    struct Drawn {
        PictureMaker::Picture picture;
        Area part;
        std::uint32_t times = 1;

        friend bool operator==(const Drawn&, const Drawn&) = default;
    };
    Drawn drawn_;
    xaml::Media::Imaging::WriteableBitmap bitmap_{nullptr};
    std::shared_ptr<const gif::Palette> palette_;  // see palette()
    ColorChoice paletteOf_;

    struct CropDrag {
        Area from;
        CropGrip grip{};
        Mask::Point start;
    };
    std::optional<CropDrag> cropDrag_;
    struct Move {
        PicturePlace from;
        Point start;
    };
    std::optional<Move> move_;
    std::optional<std::uint32_t> heldBy_;  // the finger, pen or mouse that has begun something

    PictureMaker maker_;  // last, so that nothing comes from it any more when the rest goes
};

}  // namespace snip::recorder::editor

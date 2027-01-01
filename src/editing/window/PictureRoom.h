#pragma once

#include "controls/CropFrameView.h"
#include "editing/Model.h"
#include "editing/Places.h"
#include "editing/window/Xaml.h"
#include "marks/MarkLayer.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace snip::editing {

// The large picture, and what is done in it with the tools that both editors have. What the picture is, and what
// their other tools do, each of them adds.
class PictureRoom {
public:
    // What it can't do by itself.
    struct Doors {
        Change change;
        Later later;
        std::function<void()> looked;                 // it shows at another size, or pointed() says something else
        std::function<void(std::uint32_t)> picked;    // a color, with the tool for that
        std::function<void(winrt::Windows::Foundation::Point)> menu;  // is wanted here, from the corner of the window
        std::function<void()> typed;                  // words that aren't in the model yet, see hasWords()
    };
    // What the pointer is over: a pixel of the finished picture, or of the whole one while it is cropped.
    struct Pointed {
        std::uint32_t x = 0;
        std::uint32_t y = 0;
        std::uint32_t color = 0;

        friend bool operator==(const Pointed&, const Pointed&) = default;
    };

    // Works on the parts of the window named in Markup.h.
    PictureRoom(const xaml::FrameworkElement& window, Model& model, Doors doors);
    virtual ~PictureRoom() = default;
    PictureRoom(const PictureRoom&) = delete;
    PictureRoom& operator=(const PictureRoom&) = delete;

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

    void show(const Zoom& zoom);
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
    [[nodiscard]] bool hasWords() const { return model_.hand().isChanged(layer_.written()); }
    [[nodiscard]] const marks::MarkLayer& layer() const noexcept { return layer_; }

    // ---- Keys that nothing else has a use for. Each says whether it was used ----

    // With Ctrl.
    bool pressToZoom(winrt::Windows::System::VirtualKey key);
    bool pressForMarks(winrt::Windows::System::VirtualKey key, bool shift);

    // The picture at the moment. Null before the first one.
    [[nodiscard]] const std::shared_ptr<const Image>& shown() const noexcept { return shown_; }

protected:
    using Point = winrt::Windows::Foundation::Point;
    using PointerEvent = xaml::Input::PointerRoutedEventArgs;

    // ---- What each editor adds ----

    // Has the picture made as the model says, for the place(). Whenever there is one, it goes to take().
    virtual void makePicture() = 0;
    // Whether what shows has all marks that aren't in the hand any more.
    [[nodiscard]] virtual bool hasAllMarks() = 0;
    // What shows is of another shape than place(), until the next one comes.
    [[nodiscard]] virtual bool isOutdated() const { return false; }
    // Marks that the picture shows even while they are in the hand, since no shape of Windows looks like them.
    [[nodiscard]] virtual bool isInPicture(const marks::Mark& /*mark*/) const { return false; }
    // Whether the marks that are chosen can be told from the others now.
    [[nodiscard]] virtual bool showsChosen() const { return true; }
    // If only the picture itself can be meant, and no mark or frame for cropping.
    [[nodiscard]] virtual std::wstring pictureName() const = 0;

    // The tools that this knows nothing of. Whether something has begun that goes on until the button is let go.
    virtual bool useTool(Point /*at*/, const PointerEvent& /*pointer*/) { return false; }
    [[nodiscard]] virtual bool isUsingTool() const { return false; }
    virtual void moveTool(Point /*at*/, const PointerEvent& /*pointer*/) {}
    virtual void endTool(bool /*counts*/) {}
    // Whether this one is for them, whatever the tool in hand is.
    [[nodiscard]] virtual bool isForTool(const PointerEvent& /*pointer*/) const { return false; }
    // Whatever they show over the picture.
    virtual void showTool() {}
    // Of the one in the hand, in pixels of the window. 0 if it has none.
    [[nodiscard]] virtual double brushSize() const { return 0; }

    // ---- For them ----

    void take(std::shared_ptr<const Image> picture);
    // `at` is a place in the room(), or nothing if it was asked for with a key.
    void openMenu(std::optional<Point> at);
    // How much stays free on each side of the picture.
    void setAround(double around);
    [[nodiscard]] double around() const noexcept { return around_; }
    void showMarks();
    void showPointed(std::optional<Point> at);
    [[nodiscard]] bool isBusy() const;  // with something that began when the button went down
    [[nodiscard]] const std::optional<PicturePlace>& place() const noexcept { return place_; }
    [[nodiscard]] const Doors& doors() const noexcept { return doors_; }
    [[nodiscard]] const xaml::Controls::Canvas& room() const noexcept { return room_; }
    // What the room lies in. Nothing has a Parent() before the window has its content.
    [[nodiscard]] const xaml::Controls::Grid& ground() const noexcept { return ground_; }

private:
    void bindPointer();

    void draw();
    void showCropFrame();
    void showBrush(std::optional<Point> at);
    void showCursor(Point at, bool isFinger);
    void showMarkCursor(Point at, bool isFinger);

    void press(const PointerEvent& pointer);
    void hold(const PointerEvent& pointer);  // nobody else counts until it is let go
    [[nodiscard]] bool isHeldBy(const PointerEvent& pointer) const { return heldBy_ == pointer.Pointer().PointerId(); }
    void pressTool(Point at, const PointerEvent& pointer);
    void pressMarks(const PointerEvent& pointer);
    void dragMarks(const PointerEvent& pointer);
    void dragCrop(Point at);
    void chooseUnder(Point at);
    void hear(const PointerEvent& pointer);
    void drag(Point at, const PointerEvent& pointer);
    void turnWheel(const PointerEvent& pointer);
    void release(bool counts);
    [[nodiscard]] marks::InkSpot spotOf(const winrt::Windows::UI::Input::PointerPoint& point) const;
    [[nodiscard]] double markReach(bool isFinger) const;
    [[nodiscard]] std::optional<CropGrip> gripUnder(Point at, bool isFinger) const;
    [[nodiscard]] std::optional<Pointed> under(Point at) const;

    Model& model_;
    Doors doors_;

    xaml::Controls::UserControl whole_;  // takes the focus
    xaml::Controls::Grid ground_;
    xaml::Controls::Canvas room_;
    xaml::Controls::Image image_;
    std::array<xaml::Shapes::Ellipse, 2> brush_;
    marks::MarkLayer layer_;
    controls::CropFrameView cropFrame_;
    Tool tool_ = Tool::Select;  // that shows now
    look::Color accent_;        // of the cross for choosing a place

    double around_;
    Zoom zoom_;
    std::optional<PicturePlace> place_;
    Framing placed_;
    std::optional<Pointed> pointed_;

    std::shared_ptr<const Image> shown_;
    // What the bitmap has of it now.
    struct Drawn {
        std::shared_ptr<const Image> picture;
        Area part;
        std::uint32_t times = 1;

        friend bool operator==(const Drawn&, const Drawn&) = default;
    };
    Drawn drawn_;
    xaml::Media::Imaging::WriteableBitmap bitmap_{nullptr};

    struct CropDrag {
        Area from;
        CropGrip grip{};
        Spot start;
    };
    std::optional<CropDrag> cropDrag_;
    struct Move {
        PicturePlace from;
        Point start;
    };
    std::optional<Move> move_;
    std::optional<std::uint32_t> heldBy_;  // the finger, pen or mouse that has begun something
};

// Puts it where the box is.
void placeAt(const xaml::FrameworkElement& element, const Box& box);
[[nodiscard]] bool isHeld(const xaml::Input::PointerRoutedEventArgs& pointer, winrt::Windows::System::VirtualKeyModifiers key);

}  // namespace snip::editing

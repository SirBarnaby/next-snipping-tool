#pragma once

#include "controls/CropFrameView.h"
#include "recorder/editor/EditorModel.h"
#include "recorder/editor/PictureMaker.h"
#include "recorder/editor/Places.h"
#include "recorder/editor/window/Xaml.h"

#include <array>
#include <optional>
#include <string>
#include <string_view>

namespace snip::recorder::editor {

// The large picture, with the frame for cropping and the brush for freezing.
class PictureView {
public:
    // Works on the parts of the window named in Markup.h.
    PictureView(const xaml::FrameworkElement& window, EditorModel& model, Change change, const Later& later);
    PictureView(const PictureView&) = delete;
    PictureView& operator=(const PictureView&) = delete;

    // Shows what the model says now.
    void refresh();
    // Its size on the screen has changed, or how large a pixel is.
    void fit(look::Color accent);
    void focus() const;

    // What shows, for Narrator.
    [[nodiscard]] std::wstring name() const;
    [[nodiscard]] bool isDragging() const noexcept { return cropDrag_.has_value(); }
    // The picture is always there, so everything that Narrator should say by itself comes from it.
    void say(std::wstring_view words) const { controls::announce(whole_, words); }

    // The picture at the moment. Null before the first one.
    [[nodiscard]] const PictureMaker::Picture& shown() const noexcept { return shown_; }

private:
    using Point = winrt::Windows::Foundation::Point;

    void placePicture();
    void showLatest();
    void showCropFrame();
    void showStroke();
    void showHiding();
    void showBrush(std::optional<Point> at);

    void press(const xaml::Input::PointerRoutedEventArgs& pointer);
    void move(const xaml::Input::PointerRoutedEventArgs& pointer);
    void release(bool counts);
    [[nodiscard]] std::optional<CropGrip> gripUnder(Point at, bool isFinger) const;

    EditorModel& model_;
    Change change_;

    xaml::Controls::UserControl whole_;  // takes the focus
    xaml::Controls::Grid ground_;
    xaml::Controls::Canvas room_;
    xaml::Controls::Image image_;
    xaml::Shapes::Polyline stroke_;
    xaml::Controls::Canvas hiding_;
    std::array<xaml::Shapes::Ellipse, 2> brush_;
    controls::CropFrameView cropFrame_;
    bool isCropping_ = false;
    bool isBlurring_ = false;
    look::Color accent_;  // of the cross for choosing a place

    std::optional<PicturePlace> place_;
    View placedView_;
    xaml::Media::Imaging::WriteableBitmap bitmap_{nullptr};
    PictureMaker::Picture shown_;

    struct CropDrag {
        Area from;
        CropGrip grip{};
        Mask::Point start;
    };
    std::optional<CropDrag> cropDrag_;

    PictureMaker maker_;  // last, so that nothing comes from it any more when the rest goes
};

}  // namespace snip::recorder::editor

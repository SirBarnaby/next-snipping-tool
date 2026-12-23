#pragma once

#include "recorder/editor/EditorModel.h"
#include "recorder/editor/PictureMaker.h"
#include "recorder/editor/Places.h"
#include "recorder/editor/window/Xaml.h"

#include <array>
#include <optional>

namespace snip::recorder::editor {

// The large picture, with the frame for cropping and the brush for freezing.
class PictureView {
public:
    // Works on the parts of the window named in Markup.h.
    PictureView(const xaml::FrameworkElement& window, EditorModel& model, Edit edit, const Later& later);
    PictureView(const PictureView&) = delete;
    PictureView& operator=(const PictureView&) = delete;

    // Shows what the model says now.
    void refresh();
    // Its size on the screen has changed, or how large a pixel is.
    void fit();
    void focus() const;
    [[nodiscard]] bool hasFocus() const;

    // What shows at the moment. Null before the first one.
    [[nodiscard]] const PictureMaker::Picture& shown() const noexcept { return shown_; }

private:
    void nameIt();
    void placePicture();
    void showLatest();
    void showCropFrame();
    void showStroke();
    void showBrush(std::optional<xaml::Input::PointerRoutedEventArgs> at);
    void setPointer(std::optional<CropGrip> grip) const;

    void press(const xaml::Input::PointerRoutedEventArgs& pointer);
    void move(const xaml::Input::PointerRoutedEventArgs& pointer);
    void release(bool counts);
    [[nodiscard]] std::optional<CropGrip> gripUnder(const xaml::Input::PointerRoutedEventArgs& pointer) const;
    [[nodiscard]] winrt::Windows::Foundation::Point placeOf(const xaml::Input::PointerRoutedEventArgs& pointer) const;

    EditorModel& model_;
    Edit edit_;

    xaml::Controls::UserControl whole_;  // takes the focus
    xaml::Controls::Grid ground_;
    xaml::Controls::Canvas room_;
    xaml::Controls::Image image_;
    xaml::Shapes::Polyline stroke_;
    std::array<xaml::Shapes::Ellipse, 2> brush_;
    xaml::Controls::Canvas cropFrame_;
    xaml::Shapes::Path cutOff_;
    xaml::Shapes::Rectangle frameEdge_;
    std::array<xaml::Shapes::Ellipse, 8> grips_{nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};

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

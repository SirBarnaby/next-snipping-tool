#pragma once

#include "recorder/editor/EditorModel.h"
#include "recorder/editor/PictureMaker.h"
#include "recorder/editor/Places.h"
#include "recorder/editor/window/Xaml.h"

#include <cstddef>
#include <optional>
#include <unordered_map>

namespace snip::recorder::editor {

// The frames below the large picture, as a list of Windows' own, with an end to drag at both
// sides. Only what is in view, and a little around it, has a picture.
class FrameStrip {
public:
    // Works on the parts of the window named in Markup.h.
    FrameStrip(const xaml::FrameworkElement& window, EditorModel& model, Edit edit, const Later& later);
    FrameStrip(const FrameStrip&) = delete;
    FrameStrip& operator=(const FrameStrip&) = delete;

    // Shows what the model says now.
    void refresh();
    // The same while the clip plays, when only the current frame is another one.
    void follow();
    // How large a pixel is has changed.
    void fit();

    // One step with the arrow keys on an end that has the focus. False if none has.
    bool moveEnd(int by);
    bool dropEnd(bool counts);
    // Goes from the frames to their ends and back, which a list doesn't do by itself. False if
    // there is nothing further in that direction.
    bool moveFocus(bool back);
    [[nodiscard]] bool hasFocus() const;

    // For tests: how many frames have a picture now.
    [[nodiscard]] std::size_t picturesShown() const noexcept { return shown_.size(); }

private:
    struct Range {
        int first = -1;
        int last = -1;
    };

    void setCount(std::size_t count);
    void fill(const xaml::Controls::Primitives::SelectorItem& item, std::size_t frame);
    void showPicture(const xaml::Controls::Primitives::SelectorItem& item, std::size_t frame);
    void fillAll();
    void wantPictures();
    void wantPicturesSoon();
    void hearSelection(const xaml::Controls::SelectionChangedEventArgs& change);
    void select();
    void bringIntoView(std::size_t frame);
    void showEnds();

    void beginDrag(TrimEnd end, const xaml::Input::PointerRoutedEventArgs& pointer);
    void drag(double x);
    void endDrag(bool counts);
    void scrollOn();

    [[nodiscard]] Range filled() const;
    [[nodiscard]] StripPlace place() const;
    [[nodiscard]] PictureMaker::Wanted wantedFor(std::size_t frame) const;
    [[nodiscard]] std::optional<std::size_t> focusedFrame() const;
    [[nodiscard]] std::optional<TrimEnd> focusedEnd() const;

    EditorModel& model_;
    Edit edit_;
    Later later_;

    xaml::Controls::ListView list_;
    xaml::Controls::ScrollViewer scroller_{nullptr};  // once the list has made it
    xaml::Controls::Primitives::Thumb start_;
    xaml::Controls::Primitives::Thumb end_;
    xaml::Shapes::Rectangle cutBefore_;
    xaml::Shapes::Rectangle cutAfter_;
    xaml::Shapes::Rectangle heldEnd_;
    xaml::Shapes::Rectangle playing_;

    winrt::Windows::Foundation::Collections::IObservableVector<winrt::Windows::Foundation::IInspectable> items_{nullptr};
    std::unordered_map<void*, PictureMaker::Picture> shown_;  // by the list's item
    PictureMaker::Look look_;
    bool isAsking_ = false;     // wantPictures() is on its way
    bool isSelecting_ = false;  // so what the list says about it is no news

    struct Drag {
        TrimEnd end{};
        double grabbed = 0;  // how far from the end's own place
        double x = 0;
    };
    std::optional<Drag> drag_;
    xaml::DispatcherTimer scrollTimer_;

    PictureMaker maker_;  // last, so that nothing comes from it any more when the rest goes
};

}  // namespace snip::recorder::editor

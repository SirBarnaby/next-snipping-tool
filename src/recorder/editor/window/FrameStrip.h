#pragma once

#include "recorder/editor/EditorModel.h"
#include "recorder/editor/PictureMaker.h"
#include "recorder/editor/Places.h"
#include "recorder/editor/window/Xaml.h"

#include <atomic>
#include <cstddef>
#include <functional>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

namespace snip::recorder::editor {

// The frames below the large picture, as a list of Windows' own, with an end to drag at both
// sides. Only what is in view, and a little around it, has a picture.
class FrameStrip {
public:
    // Works on the parts of the window named in Markup.h.
    FrameStrip(const xaml::FrameworkElement& window, EditorModel& model, Change change, const Later& later);
    FrameStrip(const FrameStrip&) = delete;
    FrameStrip& operator=(const FrameStrip&) = delete;

    // Told of a click beside the frames, where few of them leave room.
    void onClickBeside(std::function<void()> clicked) { clickedBeside_ = std::move(clicked); }

    // Shows what the model says now.
    void refresh();
    // The same while the clip plays, when only the current frame is another one.
    void follow();
    // How large a pixel is has changed, or the text that Windows shows, in percent.
    void fit(int textPercent);

    // One step with the arrow keys on an end that has the focus. False if none has.
    bool moveEnd(int by);
    // Lets go of an end that was moved, with the mouse or the keys. False if none was.
    bool dropEnd(bool counts);
    // The same before something else is done, unless the mouse still holds it.
    void settle();
    // Goes from the frames to their ends and back, which a list doesn't do by itself. False if
    // there is nothing further in that direction.
    bool moveFocus(bool back);
    // Whether the focus is on a frame, whose name Narrator reads by itself.
    [[nodiscard]] bool isAtFrame() const { return focusedFrame().has_value(); }
    [[nodiscard]] bool hasFocus() const { return isAtFrame() || focusedEnd(); }

    // How many frames have a picture now.
    [[nodiscard]] std::size_t picturesShown() const noexcept;
    [[nodiscard]] StripPlace place() const;

private:
    using Item = xaml::Controls::Primitives::SelectorItem;
    using Thumb = xaml::Controls::Primitives::Thumb;

    void bindList();
    void bindEnd(TrimEnd end);

    void setCount(std::size_t count);
    void fill(const Item& item, std::size_t frame);
    void showPicture(const Item& item, std::size_t frame);
    void fillAll();
    void wantPictures();
    void wantPicturesSoon();
    void hearSelection(const xaml::Controls::SelectionChangedEventArgs& change);
    void select();
    void bringIntoView(std::size_t frame);
    void showEnds();

    void beginDrag(TrimEnd end, const xaml::Input::PointerRoutedEventArgs& pointer);
    void drag(double x);
    void scrollOn();

    [[nodiscard]] const Thumb& thumbOf(TrimEnd end) const noexcept { return end == TrimEnd::Start ? start_ : end_; }
    // The frame that an end is at now.
    [[nodiscard]] std::size_t frameAt(TrimEnd end) const noexcept;
    [[nodiscard]] xaml::Controls::ItemsStackPanel panel() const;
    [[nodiscard]] std::vector<FrameRange> selectedInList() const;
    [[nodiscard]] PictureMaker::Wanted wantedFor(std::size_t frame) const;
    [[nodiscard]] std::optional<std::size_t> focusedFrame() const;
    [[nodiscard]] std::optional<TrimEnd> focusedEnd() const;

    EditorModel& model_;
    Change change_;
    Later later_;
    std::function<void()> clickedBeside_;

    xaml::Controls::Grid row_;
    xaml::Controls::ListView list_;
    xaml::Controls::ScrollViewer scroller_{nullptr};  // once the list has made it
    Thumb start_;
    Thumb end_;
    xaml::Controls::Canvas over_;
    xaml::Shapes::Rectangle cutBefore_;
    xaml::Shapes::Rectangle cutAfter_;
    xaml::Shapes::Rectangle heldEnd_;
    xaml::Shapes::Rectangle playing_;

    winrt::Windows::Foundation::Collections::IObservableVector<winrt::Windows::Foundation::IInspectable> items_{nullptr};
    std::unordered_map<void*, PictureMaker::Picture> shown_;  // by the list's item
    bool isAsking_ = false;             // wantPictures() is on its way
    std::atomic<bool> isTold_ = false;  // so is fillAll(), after new pictures
    bool isSelecting_ = false;          // so what the list says about it is no news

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

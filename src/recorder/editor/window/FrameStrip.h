#pragma once

#include "recorder/editor/EditorModel.h"
#include "recorder/editor/FrameSizes.h"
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
    // Of the small pictures, in percent.
    static constexpr int SmallestSize = 60;
    static constexpr int LargestSize = 300;

    // How high all of it is to begin with, for a text size in percent.
    [[nodiscard]] static double heightFor(int textPercent) noexcept { return measuresFor(100, textPercent).height + ScrollBar; }

    // Works on the parts of the window named in Markup.h. `sizes` are of the clip that the model has.
    FrameStrip(const xaml::FrameworkElement& window, EditorModel& model, const FrameSizes& sizes, Change change, const Later& later);
    FrameStrip(const FrameStrip&) = delete;
    FrameStrip& operator=(const FrameStrip&) = delete;

    // Told of a click beside the frames, where few of them leave room.
    void onClickBeside(std::function<void()> clicked) { clickedBeside_ = std::move(clicked); }
    // Told where the menu for the chosen frames is wanted, on this element.
    void onMenu(std::function<void(const xaml::UIElement& on, winrt::Windows::Foundation::Point at)> wanted) { menuWanted_ = std::move(wanted); }

    // Shows what the model says now.
    void refresh();
    // The same while the clip plays, when only the current frame is another one.
    void follow();
    // How large a pixel is has changed, or the text that Windows shows, in percent.
    void fit(int textPercent);
    // The size of the small pictures, in percent.
    [[nodiscard]] int size() const noexcept { return size_; }
    void setSize(int percent);
    // Something else is known about the sizes of the frames.
    void showSizes() { fillAll(); }

    // One step with the arrow keys on an end that has the focus. False if none has.
    bool moveEnd(int by);
    // Lets go of an end that was moved, with the mouse or the keys. False if none was.
    bool dropEnd(bool counts);
    // The same before something else is done, unless the mouse still holds it.
    void settle();
    // Goes from the frames to their ends and back, which a list doesn't do by itself. False if
    // there is nothing further in that direction.
    bool moveFocus(bool back);
    // Goes to the frame that shows. False if there is none yet.
    bool focusFrame();
    // Whether the focus is on a frame, whose name Narrator reads by itself.
    [[nodiscard]] bool isAtFrame() const { return focusedFrame().has_value(); }
    [[nodiscard]] bool hasFocus() const { return isAtFrame() || focusedEnd(); }

    // How many frames have a picture now.
    [[nodiscard]] std::size_t picturesShown() const noexcept;
    [[nodiscard]] StripPlace place() const;

private:
    using Item = xaml::Controls::Primitives::SelectorItem;
    using Thumb = xaml::Controls::Primitives::Thumb;

    // Of one frame in the strip.
    struct Measures {
        double picture = 0;  // its height
        double width = 0;    // of all of it
        double height = 0;
    };
    static constexpr double ScrollBar = 14;
    [[nodiscard]] static Measures measuresFor(int size, int textPercent) noexcept;

    void bindList();
    void bindMenu();
    void bindEnd(TrimEnd end);

    void setCount(std::size_t count);
    void fill(const Item& item, std::size_t frame);
    void fillSize(const xaml::Controls::Grid& parts, std::size_t frame) const;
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
    const FrameSizes& sizes_;
    Change change_;
    Later later_;
    std::function<void()> clickedBeside_;
    std::function<void(const xaml::UIElement&, winrt::Windows::Foundation::Point)> menuWanted_;
    int size_ = 100;
    int textPercent_ = 100;
    Measures measures_ = measuresFor(100, 100);

    xaml::Controls::Grid row_;
    xaml::Controls::ListView list_;
    xaml::Controls::ScrollViewer scroller_{nullptr};  // once the list has made it
    Thumb start_;
    Thumb end_;
    xaml::Controls::Canvas over_;
    xaml::Shapes::Rectangle cutBefore_;
    xaml::Shapes::Rectangle cutAfter_;
    xaml::Shapes::Rectangle heldEnd_;
    xaml::Shapes::Rectangle current_;

    winrt::Windows::Foundation::Collections::IObservableVector<winrt::Windows::Foundation::IInspectable> items_{nullptr};
    struct Shown {
        PictureMaker::Picture picture;                  // null if it has none
        std::shared_ptr<const StoredPicture> recorded;  // that it is made from
    };
    std::unordered_map<void*, Shown> shown_;  // by the list's item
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

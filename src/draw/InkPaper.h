#pragma once

#include "controls/Parts.h"

#include <winrt/Windows.UI.Input.Inking.Core.h>
#include <winrt/Windows.UI.Input.Inking.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>

namespace snip::draw {

using Strokes = winrt::Windows::Foundation::Collections::IIterable<winrt::Windows::UI::Input::Inking::InkStroke>;

// Where Windows' own pens draw, over the picture. It only has the line that is just being drawn. Once that is
// done it becomes a mark, and it stays here until the picture is sure to have it.
class InkPaper {
public:
    using Point = winrt::Windows::Foundation::Point;  // on the paper
    struct Doors {
        std::function<void(const Strokes& strokes)> drawn;
        // By the eraser, or by the other end of a pen, which erases whatever is in use.
        std::function<void(Point at, bool isPress)> rubbed;
        // Nothing once the pointer has left. The controls around it hear nothing of what goes on over the paper.
        std::function<void(std::optional<Point> at)> pointed = {};
        std::function<void()> begun = {};      // a line
        std::function<void(Point at)> menu = {};  // the right button was let go there
    };
    enum class Use {
        Nothing,  // whatever lies below hears of the pointer
        Drawing,
        Erasing,
    };

    InkPaper(const controls::xaml::Controls::InkCanvas& canvas, Doors doors);
    ~InkPaper();
    InkPaper(const InkPaper&) = delete;
    InkPaper& operator=(const InkPaper&) = delete;

    void use(Use use);
    [[nodiscard]] Use use() const noexcept { return use_.value_or(Use::Drawing); }
    [[nodiscard]] bool isDrawing() const noexcept { return isDrawing_; }

    // For tests: as if these had just been drawn.
    void take(const Strokes& strokes);
    // Lines that Windows still shows itself, for a moment.
    [[nodiscard]] std::uint32_t drying() const { return canvas_.InkPresenter().StrokeContainer().GetStrokes().Size(); }

private:
    // Windows says where the pointer is on a thread of its own, so this may be gone by the time it is dealt with.
    struct Shared {
        std::atomic<bool> isThere = true;     // and not gone
        std::atomic<bool> isErasing = false;
        std::atomic<bool> isPointing = false;  // the last place where it was is still on its way
    };

    void bindPointer();
    void letGo();  // once the picture has them

    controls::xaml::Controls::InkCanvas canvas_;
    Doors doors_;
    std::optional<Use> use_;  // Windows' own until somebody has said it
    bool isDrawing_ = false;
    winrt::Windows::UI::Input::Inking::Core::CoreInkIndependentInputSource input_{nullptr};
    std::shared_ptr<Shared> shared_ = std::make_shared<Shared>();
    controls::xaml::Media::CompositionTarget::Rendering_revoker drying_;
    int redrawsToDry_ = 0;
};

}  // namespace snip::draw

#pragma once

#include "controls/Parts.h"
#include "marks/Grip.h"
#include "marks/Mark.h"

#include <winrt/Windows.UI.Xaml.Shapes.h>

#include <functional>
#include <string>
#include <vector>

namespace snip::marks {

// The pointer over a place where a mark can be taken hold of.
void showGripCursor(Grip grip);

// Marks that are being made, changed or written, over the picture that has all the others. They are Windows'
// own shapes, so they follow the pointer at once. Once they are done, the picture has them too.
class MarkLayer {
public:
    // Where the upper left corner of the picture shows, and how large one of its pixels is.
    struct Place {
        double left = 0;
        double top = 0;
        double across = 1;
        double down = 1;

        friend bool operator==(const Place&, const Place&) = default;
    };
    struct Doors {
        std::function<void()> changed;  // the words that are being written
        std::function<void()> ended;    // somebody has pressed Esc there
        std::function<void()> left;     // they are about to go, and the keys were for them
    };

    MarkLayer(const controls::xaml::Controls::Canvas& canvas, Doors doors);

    void fit(const Place& place);
    // These and no others, as they are right now.
    void show(const Marks& marks);
    // Around those that are chosen: how far each reaches, and where it can be taken if it is the only one.
    void showChosen(const Marks& marks);

    // A box for the words of that mark, which is in no picture meanwhile. Null takes it away.
    void write(const Mark* words);
    void focus() const;  // on it
    [[nodiscard]] bool isWriting() const noexcept { return writing_ != nullptr; }
    [[nodiscard]] std::wstring written() const;
    void type(std::wstring_view words) const;  // for tests
    [[nodiscard]] bool isInWriting(const winrt::Windows::Foundation::Point& at) const;

private:
    struct Shown {
        Mark mark;
        controls::xaml::FrameworkElement element;
        std::size_t spots = 0;  // of a line by hand, that it has already
    };

    [[nodiscard]] static controls::xaml::FrameworkElement make(const Mark& mark);
    static void update(Shown& shown, const Mark& mark);
    void showWriting(const Mark& words);

    Doors doors_;
    controls::xaml::Controls::Canvas marks_;   // in pixels of the picture
    controls::xaml::Controls::Canvas chosen_;  // in those of the window
    controls::xaml::Media::MatrixTransform transform_;
    Place place_;
    std::vector<Shown> shown_;
    std::vector<controls::xaml::FrameworkElement> frames_;  // these two only grow, and are hidden while there are fewer
    std::vector<controls::xaml::FrameworkElement> handles_;
    controls::xaml::Controls::TextBox writing_{nullptr};
    controls::xaml::Controls::Border ground_{nullptr};  // what the words stand on
    // Windows says a little later that words have changed. The box can be gone by then, or all of this.
    controls::xaml::Controls::TextBox::TextChanged_revoker changed_;
    controls::xaml::UIElement::PreviewKeyDown_revoker pressed_;
    controls::xaml::Media::SolidColorBrush color_;
};

}  // namespace snip::marks

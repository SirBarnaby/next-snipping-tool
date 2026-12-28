#pragma once

#include "controls/ControlsWindow.h"
#include "controls/CropFrameView.h"
#include "controls/SaveQuestion.h"
#include "core/CropFrame.h"
#include "core/Image.h"
#include "draw/DrawLife.h"
#include "draw/Drawing.h"
#include "draw/InkPicture.h"
#include "win/Clock.h"
#include "win/Registry.h"

#include <winrt/Windows.UI.Input.Inking.Core.h>
#include <winrt/Windows.UI.Xaml.Media.Imaging.h>
#include <winrt/Windows.UI.Xaml.Shapes.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace snip::draw {

// The window for drawing on a snip. The pens, the highlighter, the eraser and the ruler are
// Windows' own, as in its own app for screenshots, so they work with a mouse, a pen and a finger
// alike. This adds undo, cropping, a few more tools and what the app does with the result.
//
// One unit in the window's sheet is one pixel of the snip, whatever the zoom and the scaling.
class DrawWindow {
public:
    struct Setup {
        Image picture;
        std::uint64_t snip = 0;  // the app's number for it
        link::Message::Saved saved;
        bool isChanged = false;  // the picture shows more than the saved file
        std::wstring registry;  // remembers the pen
        bool hasTools = true;   // arrow, box, text and blur
        bool isUnseen = false;
        // Those of DrawLife, without what the window does itself.
        std::function<DrawLife::Written(const Image& picture)> write;
        std::function<void(const std::wstring& file)> remove;
        std::function<bool()> isAppThere;
        std::function<bool(const link::Message& message)> send;
        std::function<void()> startApp;
        std::function<std::optional<std::wstring>(HWND owner, const std::wstring& place)> choosePlace;
    };

    explicit DrawWindow(Setup setup);
    ~DrawWindow();
    DrawWindow(const DrawWindow&) = delete;
    DrawWindow& operator=(const DrawWindow&) = delete;

    void run();
    bool bringForward() const { return !isEnding_ && window_.bringForward(); }
    // On this thread. False if it isn't about this snip.
    bool hear(const link::Message& message);

    enum class Command { Undo, Redo, Crop, Copy, Save, SaveAs, Done, Cancel };
    void run(Command command);

    // What Windows' own ink doesn't have.
    enum class Tool { Arrow, Box, Text, Blur };

    // For tests: as if these had just been drawn or rubbed out.
    void draw(const Strokes& strokes);
    void rubOut(std::span<const StrokeNumber> strokes);
    void choose(Tool tool);
    // With the button held down from one place to the other.
    void drag(Point from, Point to, bool isEven = false);
    void type(std::wstring_view words);  // where it was just begun
    void rubOutAt(Point at, bool isPress) { eraseAt(at, isPress); }
    void hold(Point at) { press(at); }  // the button goes down, and stays there
    void moveHeld(Point at) { moveTo(at, false); }
    void release() { letGo(); }
    [[nodiscard]] Rect chosenBlurPlace() const;
    void dragCrop(CropGrip grip, int right, int down);
    void answer(DrawLife::Answer answer);
    [[nodiscard]] const Drawing& drawing() const noexcept { return drawing_; }
    [[nodiscard]] const DrawLife& life() const noexcept { return life_; }
    [[nodiscard]] controls::ControlsWindow& window() noexcept { return window_; }
    [[nodiscard]] std::uint32_t shownStrokes() const;
    [[nodiscard]] std::uint32_t shownWords() const;
    [[nodiscard]] bool isOn(Command command) const;
    [[nodiscard]] Image result() { return painter_.drawn(strokeOf(), drawing_.now()); }

private:
    void bind();
    void bindCropFrame();
    [[nodiscard]] DrawLife::Written write(const Sheet& sheet);
    void step(const std::function<void()>& change);  // something was done, so everything is shown anew
    // What was drawn is on the sheet: the ground, the strokes, and the words, in this order.
    void showMarks();
    void showInk(const std::vector<StrokeNumber>& wanted);
    [[nodiscard]] controls::xaml::Controls::Image pictureOf(const Words& words);
    void showSheet();
    void showCropFrame();
    void showProblem() const;
    void showButtons() const;
    void fit();
    void goOn();
    void save(Command command);
    [[nodiscard]] std::optional<std::wstring> choosePlace(const std::wstring& place) const;
    void fitBars(int textPercent);
    [[nodiscard]] static bool hasPenToDrawWith() noexcept;
    void hearKey(const controls::xaml::Input::KeyRoutedEventArgs& key);
    [[nodiscard]] bool press(winrt::Windows::System::VirtualKey key, bool ctrl, bool shift);
    void takeStrokes(const Strokes& strokes);
    [[nodiscard]] std::vector<StrokeNumber> numbersOf(const Strokes& strokes) const;
    [[nodiscard]] StrokeOf strokeOf() const;
    [[nodiscard]] Rect boundsOf(const Mark& mark) { return painter_.boundsOf(mark, strokeOf()); }

    // ---- our own tools
    // With the button held down.
    struct Making {
        Point from;
        Point to;
        std::optional<Words> words;  // those that lay there
        std::optional<Blur> blur;    // or this
    };
    void addTools();
    void useTool();  // the one that was just chosen
    void bindTools();
    void press(Point at);
    void moveTo(Point at, bool isEven);
    void letGo();
    void letGoOfWords(const Making& made, bool isClick);
    void showMaking();
    void showPointer() const;  // over the sheet, for the tool that is chosen
    void addLine(Tool tool, std::span<const Spot> points);
    void beginWriting(const Words& words, std::optional<Words> instead);
    void endWriting();
    void showWriting() const;  // in the color and size that are chosen
    [[nodiscard]] Words written() const;
    // Whether something would be lost or changed.
    [[nodiscard]] bool isWriting() const {
        return writing_ && (writing_->instead ? *writing_->instead != written() : !written().text.empty());
    }
    void chooseBlur(const std::optional<Blur>& which);
    void removeBlur();
    void eraseAt(Point at, bool isPress);
    // The mark on top there, if it is of this kind.
    template <typename Kind>
    [[nodiscard]] std::optional<Kind> markAt(Point at);
    [[nodiscard]] const controls::xaml::Controls::InkToolbarToolButton& buttonOf(Tool tool) const { return own_[static_cast<std::size_t>(tool)]; }
    [[nodiscard]] std::pair<std::uint32_t, int> penOf(Tool tool) const;  // its color and size
    // The place in the palette that comes nearest.
    [[nodiscard]] static int nearestTo(const winrt::Windows::Foundation::Collections::IVector<controls::xaml::Media::Brush>& palette,
                                         winrt::Windows::UI::Color wanted);
    void findPens();
    void colorChanged(std::size_t pen);

    void loadPen();
    void savePen() const;

    Setup setup_;
    controls::ControlsWindow window_;
    controls::xaml::FrameworkElement content_{nullptr};
    controls::xaml::Controls::InkCanvas ink_{nullptr};
    controls::xaml::Controls::InkToolbar tools_{nullptr};
    controls::xaml::Controls::ScrollViewer room_{nullptr};
    controls::CropFrameView cropFrame_;
    controls::xaml::DispatcherTimer timer_;

    Drawing drawing_;
    DrawLife life_;
    std::vector<InkStroke> strokes_;  // by number. Never on the sheet themselves, only copies of them
    std::map<std::uint32_t, StrokeNumber> shown_;  // Windows' own numbers of the copies on the sheet
    std::optional<Rect> cropping_;                 // the frame, while it is chosen
    struct Drag {
        Rect from;
        CropGrip grip{};
        Point start;
    };
    std::optional<Drag> drag_;

    SheetPainter painter_;
    controls::xaml::Media::Imaging::WriteableBitmap page_{nullptr};    // the snip as it came
    controls::xaml::Media::Imaging::WriteableBitmap ground_{nullptr};  // with everything that belongs to its ground
    std::vector<Mark> groundMarks_;  // what that shows
    std::vector<std::pair<Words, controls::xaml::Controls::Image>> wordsShown_;
    std::array<controls::xaml::Controls::InkToolbarToolButton, 4> own_{nullptr, nullptr, nullptr, nullptr};
    std::optional<Tool> tool_;  // nothing while one of Windows' own is used
    std::optional<Making> making_;
    std::optional<std::uint32_t> drawsWith_;  // the finger, pen or mouse. Any other is left out meanwhile
    controls::xaml::Shapes::Polyline line_;    // the arrow or box so far
    // Each with a menu for its color and width. The color is the one that the person has chosen, since
    // Windows chooses others by itself in high contrast.
    struct Pen {
        controls::xaml::Controls::InkToolbarPenButton button;
        std::wstring name;  // as it is stored
        std::uint32_t color = 0;
        bool isNew = false;  // chosen since the window is open
        bool isMenuOpen = false;
    };
    std::vector<Pen> pens_;  // once its tools are there
    bool wasInHighContrast_ = false;
    std::shared_ptr<bool> isThere_ = std::make_shared<bool>(true);  // for what comes late, when the window may be gone
    // Around a place that is being chosen, or that was: black, the accent and white, from the outside in
    std::array<controls::xaml::Shapes::Rectangle, 3> frame_;
    controls::xaml::Controls::Button removeBlur_;
    struct Writing {
        Point at;
        std::optional<Words> instead;  // of these, which are changed
        controls::xaml::Controls::TextBox box{nullptr};
        controls::xaml::Controls::TextBox::TextChanged_revoker changed;  // it comes a little later, and we may be gone by then
    };
    std::optional<Writing> writing_;
    controls::xaml::Media::SolidColorBrush writingColor_;
    std::optional<Blur> chosenBlur_;
    bool hasErasedBlur_ = false;  // with this touch of the eraser
    Time windowsErasedAt_{};      // when its own eraser took something
    winrt::Windows::UI::Input::Inking::Core::CoreInkIndependentInputSource eraserInput_{nullptr};
    std::shared_ptr<std::atomic<bool>> isErasing_ = std::make_shared<std::atomic<bool>>(false);  // read on Windows' own thread
    controls::SaveQuestion question_;
    std::optional<SaveAnswer> given_;
    std::optional<Command> toSave_;  // Save or Save as, once the click is over
    bool isAsking_ = false;
    bool isFitted_ = true;  // until the person zooms
    bool isEnding_ = false;
};

}  // namespace snip::draw

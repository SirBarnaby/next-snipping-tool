#pragma once

#include "controls/ControlsWindow.h"
#include "controls/CropFrameView.h"
#include "controls/SaveQuestion.h"
#include "core/CropFrame.h"
#include "core/Image.h"
#include "draw/DrawLife.h"
#include "draw/Drawing.h"
#include "draw/SheetPainter.h"
#include "marks/MarkHand.h"
#include "marks/MarkLayer.h"
#include "win/Registry.h"

#include <winrt/Windows.UI.Input.Inking.Core.h>
#include <winrt/Windows.UI.Input.Inking.h>
#include <winrt/Windows.UI.Xaml.Media.Imaging.h>
#include <winrt/Windows.UI.Xaml.Shapes.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace snip::draw {

using Strokes = winrt::Windows::Foundation::Collections::IIterable<winrt::Windows::UI::Input::Inking::InkStroke>;

// The window for drawing on a snip. The pens, the highlighter, the eraser and the ruler are
// Windows' own, as in its own app for screenshots, so they work with a mouse, a pen and a finger
// alike. This adds undo, cropping, a few more tools and what the app does with the result.
//
// Whatever is drawn becomes a mark, as in the GIF editor, and can be changed as long as the window is open.
// Windows' ink only has the line that is just being drawn.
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
        bool hasTools = true;   // to choose, arrow, box, text and blur
        bool isUnseen = false;
        // Those of DrawLife, without what the window does itself.
        std::function<DrawLife::Written(const Image& picture)> write;
        std::function<void(const std::wstring& file)> remove;
        std::function<bool()> isAppThere;
        std::function<bool(const link::Message& message)> send;
        std::function<void()> startApp;
        std::function<std::optional<std::wstring>(HWND owner, const std::wstring& place)> choosePlace;
        std::function<bool()> hasFolder = {};
    };

    explicit DrawWindow(Setup setup);
    ~DrawWindow();
    DrawWindow(const DrawWindow&) = delete;
    DrawWindow& operator=(const DrawWindow&) = delete;

    void run();
    bool bringForward() const { return !isEnding_ && window_.bringForward(); }
    // On this thread. False if it isn't about this snip.
    bool hear(const link::Message& message);

    enum class Command {
        Undo,
        Redo,
        Crop,
        Copy,
        Save,
        SaveAs,
        Done,
        Cancel,
        // For the marks that are chosen
        Duplicate,
        Delete,  // or the blur
        ToFront,
        ToBack,
    };
    void run(Command command);

    // What Windows' own ink doesn't have.
    enum class Tool { Arrow, Box, Text, Blur, Choose };

    // For tests: as if these had just been drawn.
    void draw(const Strokes& strokes) { takeStrokes(strokes); }
    void choose(Tool tool);
    // With the button held down from one place to the other.
    void drag(Point from, Point to, bool isEven = false);
    void type(std::wstring_view words) const { layer_.type(words); }  // where it was just begun
    void rubOutAt(Point at, bool isPress) { rub(at, isPress); }
    void hold(Point at, bool extends = false) { press(spotAt(at), false, extends); }  // the button goes down, and stays there
    void moveHeld(Point at) { moveTo(spotAt(at), false); }
    void release() { letGo(); }
    [[nodiscard]] Rect chosenBlurPlace() const;
    void dragCrop(CropGrip grip, int right, int down);
    void answer(DrawLife::Answer answer);
    [[nodiscard]] const Drawing& drawing() const noexcept { return drawing_; }
    [[nodiscard]] const DrawLife& life() const noexcept { return life_; }
    [[nodiscard]] controls::ControlsWindow& window() noexcept { return window_; }
    [[nodiscard]] const marks::MarkHand& hand() const noexcept { return hand_; }
    // What the picture in the window has. Something that is being changed isn't in it.
    [[nodiscard]] const std::vector<Piece>& onScreen() const noexcept { return onScreen_; }
    // Lines that Windows still shows itself, for a moment.
    [[nodiscard]] std::uint32_t dryingStrokes() const { return ink_.InkPresenter().StrokeContainer().GetStrokes().Size(); }
    [[nodiscard]] bool isOn(Command command) const;
    [[nodiscard]] Image result() { return painter_.drawn(drawing_.now()); }

private:
    void bind();
    void bindCropFrame();
    [[nodiscard]] DrawLife::Written write(const Sheet& sheet);
    void step(const std::function<void()>& change);  // something was done, so everything is shown anew
    void showMarks();
    void showSheet();
    void showCropFrame();
    void showProblem() const;
    void showButtons() const;
    void fit();
    void goOn();
    void save(Command command);
    [[nodiscard]] std::optional<std::wstring> choosePlace(const std::wstring& place) const;
    void fitBars(int textPercent);
    void fitRow();
    [[nodiscard]] static bool hasPenToDrawWith() noexcept;
    void hearKey(const controls::xaml::Input::KeyRoutedEventArgs& key);
    [[nodiscard]] bool press(winrt::Windows::System::VirtualKey key, bool ctrl, bool shift);
    [[nodiscard]] bool pressForMarks(winrt::Windows::System::VirtualKey key, bool shift);
    void takeStrokes(const Strokes& strokes);
    void letInkGo();  // once the picture has it
    // How large a pixel of the window is on the sheet.
    [[nodiscard]] double unit() const { return 1 / static_cast<double>(room_.ZoomFactor()); }

    // ---- our own tools
    void addTools();
    void useTool();  // the one that was just chosen
    void bindTools();
    void bindSheet();
    void bindGround(const controls::xaml::Controls::Canvas& ground);
    void bindEraser();
    [[nodiscard]] marks::MarkHand::Doors handDoors();
    // What a tool of ours is for the hand. Nothing if it has nothing to do with marks.
    [[nodiscard]] static std::optional<marks::Tool> handTool(Tool tool) noexcept;
    [[nodiscard]] static marks::InkSpot spotAt(Point at) noexcept { return {.x = static_cast<float>(at.x), .y = static_cast<float>(at.y)}; }
    [[nodiscard]] double reachOf(bool isFinger) const;
    void press(const marks::InkSpot& at, bool isFinger, bool extends);
    void moveTo(const marks::InkSpot& at, bool isEven);
    void letGo();
    void cancel();  // what the button is held down for
    void showMaking();
    void showPointer(const marks::InkSpot& at, bool isFinger) const;  // over the sheet, for the tool that is chosen
    void fitLayer();
    void openMenu(const controls::xaml::Input::ContextRequestedEventArgs& request);

    // ---- words
    void beginWriting();  // in those that the hand has just taken
    void endWriting();
    // Whether something would be lost or changed.
    [[nodiscard]] bool isWriting() const { return hand_.isChanged(layer_.written()); }

    // ---- blurs and the eraser
    [[nodiscard]] std::optional<Blur> blurInFront(double x, double y) const;  // nothing if a mark lies over it
    void chooseBlur(const std::optional<Blur>& which);
    void removeBlur();
    void rub(Point at, bool isPress);
    void eraseAt(double x, double y, bool isPress);

    // ---- how what they make looks
    [[nodiscard]] const controls::xaml::Controls::InkToolbarToolButton& buttonOf(Tool tool) const { return own_[static_cast<std::size_t>(tool)]; }
    // The place in the palette that comes nearest.
    [[nodiscard]] static int nearestTo(const winrt::Windows::Foundation::Collections::IVector<controls::xaml::Media::Brush>& palette,
                                         winrt::Windows::UI::Color wanted);
    void findPens();
    void colorChanged(std::size_t pen);
    void lookChanged(std::size_t pen);  // of what is chosen or written too
    void takeLook(const marks::Mark& mark);  // the menu of its tool speaks of this one now
    [[nodiscard]] std::wstring nameOf(const marks::Mark& mark) const;  // for Narrator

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
    std::optional<Rect> cropping_;  // the frame, while it is chosen
    struct Drag {
        Rect from;
        CropGrip grip{};
        Point start;
    };
    std::optional<Drag> drag_;

    SheetPainter painter_;
    controls::xaml::Media::Imaging::WriteableBitmap bitmap_{nullptr};
    std::vector<Piece> onScreen_;
    controls::xaml::Media::CompositionTarget::Rendering_revoker drying_;
    int framesToDry_ = 0;

    marks::MarkHand hand_;
    marks::MarkLayer layer_;
    controls::xaml::Media::ScaleTransform layerSize_;
    std::array<controls::xaml::Controls::InkToolbarToolButton, 5> own_{nullptr, nullptr, nullptr, nullptr, nullptr};
    std::optional<Tool> tool_;  // nothing while one of Windows' own is used
    struct Making {
        Point from;
        Point to;
    };
    std::optional<Making> making_;  // the place for a blur, with the button held down
    std::optional<std::uint32_t> drawsWith_;  // the finger, pen or mouse. Any other is left out meanwhile
    // Each with a menu for its color and width. The color is the one that the person has chosen, since
    // Windows chooses others by itself in high contrast.
    struct Pen {
        controls::xaml::Controls::InkToolbarPenButton button;
        std::wstring name;  // as it is stored
        std::optional<Tool> tool;  // if it is one of ours
        std::uint32_t color = 0;
        int width = 0;
        bool isNew = false;  // chosen since the window is open
        bool isMenuOpen = false;
    };
    std::vector<Pen> pens_;  // once its tools are there
    bool wasInHighContrast_ = false;
    bool takesLook_ = false;  // so nobody has chosen what the menus say of themselves
    std::shared_ptr<bool> isThere_ = std::make_shared<bool>(true);  // for what comes late, when the window may be gone
    // Around a place that is being chosen, or that was: black, the accent and white, from the outside in
    std::array<controls::xaml::Shapes::Rectangle, 3> frame_;
    controls::xaml::Controls::Button removeBlur_;
    std::optional<Blur> chosenBlur_;
    bool hasErasedBlur_ = false;  // with this touch of the eraser
    Point rubbedAt_;              // the eraser, the last time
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

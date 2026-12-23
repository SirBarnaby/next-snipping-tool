#pragma once

#include "controls/ControlsWindow.h"
#include "controls/CropFrameView.h"
#include "controls/SaveQuestion.h"
#include "core/CropFrame.h"
#include "core/Image.h"
#include "draw/DrawLife.h"
#include "draw/Drawing.h"
#include "draw/InkPicture.h"
#include "win/Registry.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace snip::draw {

// The window for drawing on a snip. The pens, the highlighter, the eraser and the ruler are
// Windows' own, as in its own app for screenshots, so they work with a mouse, a pen and a finger
// alike. This adds undo, cropping and what the app does with the result.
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
        bool isUnseen = false;
        // Those of DrawLife, without what the window does itself.
        std::function<DrawLife::Written(const Image& picture)> write;
        std::function<void(const std::wstring& file)> remove;
        std::function<bool()> isAppThere;
        std::function<bool(const link::Message& message)> send;
        std::function<void()> startApp;
    };

    explicit DrawWindow(Setup setup);
    ~DrawWindow();
    DrawWindow(const DrawWindow&) = delete;
    DrawWindow& operator=(const DrawWindow&) = delete;

    void run();
    void bringForward() const { window_.bringForward(); }
    // On this thread. False if it isn't about this snip.
    bool hear(const link::Message& message);

    enum class Command { Undo, Redo, Crop, Copy, Save, Done, Cancel };
    void run(Command command);

    // For tests: as if these had just been drawn or rubbed out.
    void draw(const Strokes& strokes);
    void rubOut(std::span<const StrokeNumber> strokes);
    void dragCrop(CropGrip grip, int right, int down);
    void answer(DrawLife::Answer answer);
    [[nodiscard]] const Drawing& drawing() const noexcept { return drawing_; }
    [[nodiscard]] const DrawLife& life() const noexcept { return life_; }
    [[nodiscard]] controls::ControlsWindow& window() noexcept { return window_; }
    [[nodiscard]] std::uint32_t shownStrokes() const;
    [[nodiscard]] bool isOn(Command command) const;
    [[nodiscard]] Image result() const { return withInk(setup_.picture, strokesOf(drawing_.now()), drawing_.now().crop); }

private:
    using InkStroke = winrt::Windows::UI::Input::Inking::InkStroke;

    void bind();
    void bindCropFrame();
    [[nodiscard]] DrawLife::Written write(const Sheet& sheet) const;
    void step(const std::function<void()>& change);  // something was done, so everything is shown anew
    void showInk();
    void showSheet();
    void showCropFrame();
    void showProblem() const;
    void showButtons() const;
    void fit();
    void goOn();
    [[nodiscard]] bool press(winrt::Windows::System::VirtualKey key, bool ctrl, bool shift);
    void takeStrokes(const Strokes& strokes);
    [[nodiscard]] std::vector<StrokeNumber> numbersOf(const Strokes& strokes) const;
    [[nodiscard]] Strokes strokesOf(const Sheet& sheet) const;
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
    controls::SaveQuestion question_;
    std::optional<SaveAnswer> given_;
    bool isAsking_ = false;
    bool isPenLoaded_ = false;
    bool isFitted_ = true;  // until the person zooms
    bool isEnding_ = false;
};

}  // namespace snip::draw

#pragma once

#include "draw/CopiedSign.h"
#include "draw/CropCorners.h"
#include "draw/DrawModel.h"
#include "draw/EasyPens.h"
#include "draw/Face.h"
#include "draw/InkPaper.h"

#include <winrt/Windows.UI.Input.Inking.h>
#include <winrt/Windows.UI.Xaml.Media.Imaging.h>

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace snip::draw {

class DrawWindow;

// Easy mode: like Windows' own app for screenshots, in all sizes, words and keys. This adds what must not get lost
// there: undo for a crop, Save without asking for the file each time, and the way to Pro mode.
//
// One unit in its sheet is one pixel of the snip, whatever the zoom and the scaling.
class EasyFace final : public Face {
public:
    // The window has to stay for as long as this.
    explicit EasyFace(DrawWindow& window);
    ~EasyFace() override;

    [[nodiscard]] const controls::xaml::Controls::Grid& content() const override { return content_; }
    void comes() override;
    void goes() override;
    [[nodiscard]] editing::Zoom zoom() const override;
    void zoomTo(const editing::Zoom& zoom) override;
    void refresh() override;
    void showButtons() override;
    void showProblem(const std::wstring& words) override;
    void showCopied() override;
    void fitLook(const WindowsLook& look) override;
    void settle() override {}  // whatever is done here counts at once
    [[nodiscard]] bool isBegun() const override { return false; }
    void hearKey(const controls::xaml::Input::KeyRoutedEventArgs& key) override;

    // For tests.
    [[nodiscard]] InkPaper& paper() noexcept { return paper_; }
    void rubOutAt(Point at, bool isPress) { rub(at, isPress); }
    void dragCrop(CropGrip grip, int right, int down);
    // What the picture in the window has.
    [[nodiscard]] const marks::Marks& onScreen() const noexcept { return onScreen_; }
    // Also one in the menu, which only comes into the window with it.
    [[nodiscard]] controls::xaml::Controls::AppBarButton button(std::wstring_view name) const;
    [[nodiscard]] double percent() const;
    [[nodiscard]] const controls::xaml::Controls::MenuFlyout& menu() const noexcept { return menu_; }  // open now, or the last one that was
    // The corner of the paper from which its places count, in the sheet.
    [[nodiscard]] Point paperCorner() const noexcept { return paperCorner_; }

private:
    void bindButtons();
    void bindNew();
    void bindTools();
    void bindZoom();
    void bindRoom();
    void hearLoaded();

    [[nodiscard]] bool isCropping() const;
    void useTool();  // the one that was just chosen
    void useFinger();
    void runHere(Command command);
    [[nodiscard]] bool press(winrt::Windows::System::VirtualKey key, bool ctrl, bool shift);
    [[nodiscard]] bool pressToZoom(winrt::Windows::System::VirtualKey key);
    void takeStrokes(const Strokes& strokes);
    void rub(Point at, bool isPress);
    void openMenu(InkPaper::Point at);

    void showPicture();
    void showSheet();
    void showGroups();
    void showCropFrame();
    void showZoom();
    [[nodiscard]] controls::xaml::Controls::InkToolbarStencilButton rulers() const;
    void placeRulers();
    void fitRows();
    // How large the snip shows, from the smallest that is offered: all of it is in view then.
    void fit();
    void showAt(double factor, std::optional<editing::Spot> middle);
    void coverRoom();
    [[nodiscard]] double realFactor() const;
    [[nodiscard]] editing::Spot middleOfView() const;

    DrawWindow& window_;
    controls::xaml::Controls::Grid content_;
    std::vector<controls::xaml::Controls::AppBarButton> buttons_;
    controls::xaml::Controls::InkCanvas ink_;
    controls::xaml::Controls::InkToolbar tools_;
    controls::xaml::Controls::Primitives::ToggleButton touch_;
    controls::xaml::Controls::ScrollViewer room_;
    controls::xaml::Controls::Slider slider_{nullptr};
    CropCorners corners_;
    EasyPens pens_;
    CopiedSign copied_;
    InkPaper paper_;
    controls::xaml::Media::Imaging::WriteableBitmap bitmap_{nullptr};
    marks::Marks onScreen_;
    int turns_ = 0;       // that it has
    editing::Area seen_;  // of the picture, in the room
    double border_ = 0;   // around that
    Point paperCorner_;
    bool wasCropping_ = false;
    controls::xaml::Controls::MenuFlyout menu_{nullptr};

    double best_ = 1;         // zoom factor at which all of it is in view
    bool isFitted_ = true;    // until the person zooms, and again once it is as small as it gets
    std::optional<editing::Zoom> wanted_;  // for when the room is there
    bool isShowingZoom_ = false;  // so what its slider says about it is no news
    std::shared_ptr<bool> isThere_ = std::make_shared<bool>(true);  // for what comes late, when the window may be gone
};

}  // namespace snip::draw

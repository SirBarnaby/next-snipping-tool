#pragma once

#include "controls/CropFrameView.h"
#include "core/CropFrame.h"
#include "draw/DrawModel.h"
#include "draw/Face.h"
#include "draw/InkPaper.h"

#include <winrt/Windows.UI.Input.Inking.h>
#include <winrt/Windows.UI.Xaml.Media.Imaging.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace snip::draw {

class DrawWindow;

// Easy mode: like Windows' own app for screenshots, with Windows' own pens, eraser and ruler. This adds undo, cropping
// and what the app does with the result.
//
// One unit in its sheet is one pixel of the snip, whatever the zoom and the scaling.
class EasyFace final : public Face {
public:
    // The window has to stay for as long as this.
    explicit EasyFace(DrawWindow& window);
    ~EasyFace() override;

    [[nodiscard]] const controls::xaml::Controls::Grid& content() const override { return content_; }
    void comes() override;
    void goes() override { savePen(); }
    void refresh() override;
    void showButtons() override;
    void showProblem(const std::wstring& words) override;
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
    [[nodiscard]] const controls::xaml::Controls::MenuFlyout& menu() const noexcept { return menu_; }

private:
    void bind();
    void bindCropFrame();
    void bindRoom();
    [[nodiscard]] bool isCropping() const;
    void openMore();
    void showPicture();
    void showSheet();
    void showCropFrame();
    void fit();
    void fitBars(int textPercent);
    void fitRow();
    void useTool();  // the one that was just chosen
    void runHere(Command command);
    [[nodiscard]] bool press(winrt::Windows::System::VirtualKey key, bool ctrl, bool shift);
    void takeStrokes(const Strokes& strokes);
    void rub(Point at, bool isPress);

    void hearLoaded();
    void findPens();
    void bindPen(std::size_t pen);
    void loadPen();
    void savePen() const;
    void colorChanged(std::size_t pen);

    DrawWindow& window_;
    controls::xaml::Controls::Grid content_;
    controls::xaml::Controls::MenuFlyout menu_{nullptr};
    controls::xaml::Controls::InkCanvas ink_;
    controls::xaml::Controls::InkToolbar tools_;
    controls::xaml::Controls::ScrollViewer room_;
    controls::CropFrameView cropFrame_;
    InkPaper paper_;
    controls::xaml::Media::Imaging::WriteableBitmap bitmap_{nullptr};
    marks::Marks onScreen_;
    int turns_ = 0;       // that it has
    editing::Area seen_;  // of the picture, in the room

    struct Drag {
        editing::Area from;
        CropGrip grip{};
        Point start;
    };
    std::optional<Drag> drag_;
    bool isFitted_ = true;  // until the person zooms

    // Each with a menu for its color and width. The color is the one that the person has chosen, since
    // Windows chooses others by itself in high contrast.
    struct Pen {
        controls::xaml::Controls::InkToolbarPenButton button;
        std::wstring name;  // as it is stored
        std::uint32_t color = 0;
        int width = 0;       // as it was when the window opened
        bool isNew = false;  // chosen since then
        bool isMenuOpen = false;
    };
    std::vector<Pen> pens_;  // once its tools are there
    bool wasInHighContrast_ = false;
    std::shared_ptr<bool> isThere_ = std::make_shared<bool>(true);  // for what comes late, when the window may be gone
};

}  // namespace snip::draw

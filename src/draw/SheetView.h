#pragma once

#include "draw/DrawModel.h"
#include "draw/InkPaper.h"
#include "draw/SheetPainter.h"
#include "editing/window/PictureRoom.h"

#include <winrt/Windows.UI.Input.Inking.h>

#include <cstdint>
#include <functional>
#include <optional>
#include <string>

namespace snip::draw {

// The snip with all that is on it, in Pro mode, and what is done in it with the tools that only a snip has. While a
// pen is in hand Windows' own ink draws over the picture. A line becomes a mark as soon as it is done.
class SheetView final : public editing::PictureRoom {
public:
    struct Paper {
        std::function<void()> couldNotDraw;  // the picture stays as it was
        std::function<void()> begun;         // a line, of which nobody else hears
    };

    SheetView(const editing::xaml::FrameworkElement& window, DrawModel& model, SheetPainter& painter, Doors doors, Paper paper);

    // Shift may have gone down or up. A line gets straight with it, which Windows' ink can't do.
    void fitPaper();

    // For tests.
    [[nodiscard]] InkPaper& paper() noexcept { return paper_; }
    [[nodiscard]] const winrt::Windows::UI::Input::Inking::InkPresenterRuler& ruler() const noexcept { return ruler_; }

private:
    void makePicture() override;
    [[nodiscard]] bool hasAllMarks() override;
    [[nodiscard]] bool isOutdated() const override;
    [[nodiscard]] bool isInPicture(const marks::Mark& mark) const override { return DrawModel::isPainted(mark); }
    [[nodiscard]] std::wstring pictureName() const override;
    bool useTool(Point at, const PointerEvent& pointer) override;
    [[nodiscard]] bool isUsingTool() const override { return isRubbing_ || paper_.isDrawing(); }
    void moveTool(Point at, const PointerEvent& pointer) override;
    void endTool(bool /*counts*/) override { isRubbing_ = false; }
    [[nodiscard]] bool isForTool(const PointerEvent& pointer) const override;
    void showTool() override;
    [[nodiscard]] double brushSize() const override;

    [[nodiscard]] InkPaper::Doors paperDoors();
    [[nodiscard]] Point inRoom(Point onPaper) const;
    void showBorder();
    void showRuler();
    void takeStrokes(const Strokes& strokes);
    void rub(Point at, bool isPress);

    DrawModel& model_;
    SheetPainter& painter_;
    Paper own_;
    editing::xaml::Controls::Border border_;
    editing::xaml::Controls::InkCanvas canvas_;
    InkPaper paper_;
    winrt::Windows::UI::Input::Inking::InkPresenterRuler ruler_{nullptr};  // once it has been asked for
    bool isRubbing_ = false;

    // What Windows' ink draws with.
    struct Tip {
        marks::Tool tool{};
        marks::Style style;
        double scale = 1;

        friend bool operator==(const Tip&, const Tip&) = default;
    };
    std::optional<Tip> tip_;

    // What the picture has.
    struct Made {
        int turns = 0;
        marks::Marks marks;
        Area crop;
        Extent size;

        friend bool operator==(const Made&, const Made&) = default;
    };
    std::optional<Made> made_;
};

}  // namespace snip::draw

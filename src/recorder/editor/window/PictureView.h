#pragma once

#include "editing/window/PictureRoom.h"
#include "recorder/editor/EditorModel.h"
#include "recorder/editor/FinishedGif.h"
#include "recorder/editor/PictureMaker.h"
#include "recorder/editor/window/Xaml.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace snip::recorder::editor {

// The frame that shows, and what is done in it with the tools that only a GIF has.
class PictureView final : public editing::PictureRoom {
public:
    using Written = std::function<std::shared_ptr<const FinishedGif::Known>()>;  // the GIF as it was written last

    PictureView(const xaml::FrameworkElement& window, EditorModel& model, Doors doors, Written written);

private:
    void makePicture() override;
    [[nodiscard]] bool hasAllMarks() override;
    [[nodiscard]] bool isOutdated() const override { return isOutdated_; }
    [[nodiscard]] bool showsChosen() const override { return !model_.isPlaying(); }
    [[nodiscard]] std::wstring pictureName() const override;
    bool useTool(Point at, const PointerEvent& pointer) override;
    [[nodiscard]] bool isUsingTool() const override { return model_.isDragging(); }
    void moveTool(Point at, const PointerEvent& pointer) override;
    void endTool(bool counts) override;
    void showTool() override;
    [[nodiscard]] double brushSize() const override;

    [[nodiscard]] std::shared_ptr<const gif::Palette> palette();
    void showLatest();
    void showHiding();

    EditorModel& model_;
    Written written_;
    xaml::Shapes::Polyline stroke_;
    xaml::Controls::Canvas hiding_;

    Area crop_;                // of what is wanted
    bool isOutdated_ = false;  // until the first picture of another crop, since the old one has another shape
    PictureMaker::Wanted wanted_;
    std::shared_ptr<const gif::Palette> palette_;  // see palette()
    ColorChoice paletteOf_;

    PictureMaker maker_;  // last, so that nothing comes from it any more when the rest goes
};

}  // namespace snip::recorder::editor

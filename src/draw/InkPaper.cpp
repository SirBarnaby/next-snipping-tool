#include "draw/InkPaper.h"

#include <winrt/Windows.Devices.Input.h>
#include <winrt/Windows.UI.Input.h>

#include <utility>

namespace snip::draw {
namespace {

using winrt::Windows::UI::Core::CoreDispatcherPriority;
using winrt::Windows::UI::Core::PointerEventArgs;
using winrt::Windows::UI::Input::Inking::InkInputProcessingMode;

// So many redraws later the picture is sure to be on the screen.
constexpr int RedrawsToDry = 3;

}  // namespace

InkPaper::InkPaper(const controls::xaml::Controls::InkCanvas& canvas, Doors doors) : canvas_(canvas), doors_(std::move(doors)) {
    const auto presenter = canvas_.InkPresenter();
    // As they will be in the file, also in high contrast.
    presenter.HighContrastAdjustment(winrt::Windows::UI::Input::Inking::InkHighContrastAdjustment::UseOriginalColors);
    presenter.StrokesCollected([this](const auto&, const auto& what) { take(what.Strokes()); });
    const auto input = presenter.StrokeInput();
    input.StrokeStarted([this](const auto&, const auto&) {
        isDrawing_ = true;
        if (doors_.begun) {
            doors_.begun();
        }
    });
    input.StrokeEnded([this](const auto&, const auto&) { isDrawing_ = false; });
    input.StrokeCanceled([this](const auto&, const auto&) { isDrawing_ = false; });
    if (doors_.menu) {
        presenter.InputProcessingConfiguration().RightDragAction(winrt::Windows::UI::Input::Inking::InkInputRightDragAction::LeaveUnprocessed);
        presenter.UnprocessedInput().PointerReleased([this](const auto&, const PointerEventArgs& pointer) {
            const auto point = pointer.CurrentPoint();
            if (point.Properties().PointerUpdateKind() == winrt::Windows::UI::Input::PointerUpdateKind::RightButtonReleased) {
                doors_.menu(point.Position());
            }
        });
    }
    bindPointer();
}

InkPaper::~InkPaper() {
    shared_->isErasing = false;
    shared_->isThere = false;
}

void InkPaper::bindPointer() {
    using winrt::Windows::UI::Input::Inking::Core::CoreInkIndependentInputSource;
    input_ = CoreInkIndependentInputSource::Create(canvas_.InkPresenter());
    const auto here = canvas_.Dispatcher();
    const auto rub = [this, shared = shared_, here](bool isPress) {
        return [this, shared, here, isPress](const auto&, const PointerEventArgs& pointer) {
            const auto point = pointer.CurrentPoint();
            const bool isOtherEnd = point.Properties().IsEraser();  // of a pen
            if ((shared->isErasing || isOtherEnd) && point.IsInContact()) {
                here.RunAsync(CoreDispatcherPriority::Normal, [this, shared, isOtherEnd, at = point.Position(), isPress] {
                    if (shared->isThere && (shared->isErasing || isOtherEnd)) {
                        doors_.rubbed(at, isPress);
                    }
                });
            }
        };
    };
    input_.PointerPressing(rub(true));
    input_.PointerMoving(rub(false));
    if (!doors_.pointed) {
        return;
    }
    const auto point = [this, shared = shared_, here](const auto&, const PointerEventArgs& pointer) {
        if (!shared->isPointing.exchange(true)) {  // no more of them than can be shown
            here.RunAsync(CoreDispatcherPriority::Low, [this, shared, at = pointer.CurrentPoint().Position()] {
                shared->isPointing = false;
                if (shared->isThere) {
                    doors_.pointed(at);
                }
            });
        }
    };
    input_.PointerHovering(point);
    input_.PointerMoving(point);
    input_.PointerExiting([this, shared = shared_, here](const auto&, const auto&) {
        here.RunAsync(CoreDispatcherPriority::Low, [this, shared] {
            if (shared->isThere) {
                doors_.pointed(std::nullopt);
            }
        });
    });
}

void InkPaper::use(Use use) {
    if (use == use_) {
        return;
    }
    use_ = use;
    shared_->isErasing = use == Use::Erasing;
    canvas_.InkPresenter().InputProcessingConfiguration().Mode(use == Use::Drawing   ? InkInputProcessingMode::Inking
                                                               : use == Use::Erasing ? InkInputProcessingMode::Erasing
                                                                                     : InkInputProcessingMode::None);
    // Windows' ink takes the mouse by itself, whatever the controls say.
    canvas_.InkPresenter().IsInputEnabled(use != Use::Nothing);
    canvas_.IsHitTestVisible(use != Use::Nothing);
}

// Windows shows a new line for as long as the picture doesn't have it yet, or it would be gone for a moment.
void InkPaper::take(const Strokes& strokes) {
    doors_.drawn(strokes);
    redrawsToDry_ = RedrawsToDry;
    if (!drying_) {
        drying_ = controls::xaml::Media::CompositionTarget::Rendering(winrt::auto_revoke, [this](const auto&, const auto&) { letGo(); });
    }
}

void InkPaper::letGo() {
    if (--redrawsToDry_ <= 0) {
        drying_.revoke();
        canvas_.InkPresenter().StrokeContainer().Clear();
    }
}

}  // namespace snip::draw

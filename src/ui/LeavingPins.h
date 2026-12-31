#pragma once

#include "graphics/Composition.h"
#include "ui/PinFace.h"
#include "ui/PinWindow.h"
#include "win/Handle.h"
#include "win/Redraws.h"

#include <windows.h>

#include <memory>
#include <vector>

namespace snip::ui {

// Pins that were closed go from the screen as Windows 10 closes its own windows: a little smaller, and faded. Their
// shadows go along. All of this is only a picture. The pin itself is no more, clicks go to whatever lies there, and
// the next snip doesn't have it.
class LeavingPins {
public:
    // The painter has to outlive it. `unseen` for tests: none of it reaches the screen.
    LeavingPins(PinPainter& painter, bool unseen);

    // Throws std::system_error if there is no graphics chip for it. Then the pin has gone at once.
    void add(std::unique_ptr<PinWindow> pin);
    void clear();  // at once

    [[nodiscard]] std::size_t count() const noexcept { return leaving_.size(); }
    [[nodiscard]] HWND window(std::size_t index) const noexcept { return leaving_[index]->window.get(); }

private:
    struct Leaving {
        Leaving(std::unique_ptr<PinWindow> closed, const graphics::Device& device, bool unseen);
        void place();  // where the pin is
        void go();

        std::unique_ptr<PinWindow> pin;  // until the picture is on the screen for certain
        PinWindow::Seen seen;            // without the pictures, which are on the graphics chip then
        int margin;                      // around the pin's picture
        Owned<HWND, DestroyWindow> window;
        graphics::Composition all;
        graphics::Composition::Group group;
        graphics::Composition::Layer shadow;
        PinLayers layers;
        int redraws = 0;
    };
    void redrawn();

    PinPainter& painter_;
    bool isUnseen_;
    std::shared_ptr<graphics::DeviceAhead> chip_;  // while any of them is there
    std::vector<std::unique_ptr<Leaving>> leaving_;
    Redraws eachRedraw_;
};

}  // namespace snip::ui

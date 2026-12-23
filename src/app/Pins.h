#pragma once

#include "core/PreviewMenu.h"
#include "core/Saving.h"
#include "ui/PinWindow.h"
#include "win/WindowsLook.h"

#include <windows.h>

#include <functional>
#include <map>
#include <memory>
#include <string>

namespace snip::app {

// The snips that are pinned, each once.
class Pins {
public:
    struct Doors {
        // Shows the menu of a pin and returns when it is closed.
        std::function<void(SnipNumber snip, POINT at)> openMenu;
        std::function<void(SnipNumber snip)> copy;
        // Does something once the present message is over. A pin can't go in the middle of one.
        std::function<void(std::function<void()>)> later;
    };

    Pins(Doors doors, bool isUnseen) : doors_(std::move(doors)), isUnseen_(isUnseen) {}

    // `where` is where it was snipped. One that is pinned already comes to the front.
    void add(SnipNumber snip, std::shared_ptr<const Image> picture, const Rect& where, const std::wstring& name);
    void close(SnipNumber snip);
    void closeAll();
    void toRealSize(SnipNumber snip);
    void focus(SnipNumber snip) const;  // for the keys. Never by itself, since the person goes on elsewhere
    // The snip was drawn on.
    void setPicture(SnipNumber snip, std::shared_ptr<const Image> picture);

    void setLook(const WindowsLook& look);
    void setOnEveryDesktop(bool onEveryDesktop);

    [[nodiscard]] std::size_t count() const noexcept { return pins_.size(); }
    [[nodiscard]] const ui::PinWindow* find(SnipNumber snip) const noexcept;

private:
    Doors doors_;
    bool isUnseen_;
    ui::PinPainter painter_;
    WindowsLook look_;
    bool onEveryDesktop_ = true;
    std::map<SnipNumber, std::unique_ptr<ui::PinWindow>> pins_;
};

}  // namespace snip::app

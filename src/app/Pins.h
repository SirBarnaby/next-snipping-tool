#pragma once

#include "app/ShownGif.h"
#include "core/PinShape.h"
#include "core/Saving.h"
#include "ui/LeavingPins.h"
#include "ui/PinHint.h"
#include "ui/PinWindow.h"
#include "win/WindowsLook.h"

#include <windows.h>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>

namespace snip::app {

// The snips and GIFs that are pinned, each once.
class Pins {
public:
    struct Doors {
        // Shows the menu of a pin and returns when it is closed.
        std::function<void(SnipNumber snip, POINT at)> openMenu;
        // What Ctrl and a key do on it. False if that is nothing.
        std::function<bool(SnipNumber snip, std::uint8_t key, bool isShift)> press;
        // Does something once the present message is over. A pin can't go in the middle of one.
        std::function<void(std::function<void()>)> later;
        std::function<void()> closed;  // by itself, with Esc or a double click
    };

    Pins(Doors doors, bool isUnseen) : doors_(std::move(doors)), isUnseen_(isUnseen), leaving_(painter_, isUnseen) {}

    // `where` is where it was snipped. One that is pinned already comes to the front. Of a GIF the
    // picture shows until play().
    enum class Kind { Snip, Gif };
    void add(SnipNumber snip, Kind kind, std::shared_ptr<const Image> picture, const Rect& where, const std::wstring& name);
    // Says below it what the mouse does with it, until somebody uses a pin or a while is over.
    void explain(SnipNumber snip);
    // It is gone at once for everybody who asks, and only a picture of it still leaves the screen.
    void close(SnipNumber snip);
    void closeAll();
    void end();  // without that, because the program ends
    void toRealSize(SnipNumber snip);
    void focus(SnipNumber snip) const;  // for the keys. Never by itself, since the person goes on elsewhere
    // The snip was drawn on.
    void setPicture(SnipNumber snip, std::shared_ptr<const Image> picture);
    // The file of a GIF is there, or another version of it. Does nothing if it isn't pinned.
    void play(SnipNumber snip, const std::filesystem::path& file);
    void playOrPause(SnipNumber snip);
    // Nothing for one that doesn't play at all.
    [[nodiscard]] std::optional<bool> isPlaying(SnipNumber snip) const;
    // No GIF moves as long as there is one reason for it.
    enum class Rest : unsigned { Choosing = 1, Away = 2, ScreenIsOff = 4 };
    void rest(Rest reason, bool on);
    [[nodiscard]] bool isResting() const noexcept { return rests_ != 0; }

    void setLook(const WindowsLook& look);
    void setOnEveryDesktop(bool onEveryDesktop);
    void setFrame(const PinFrame& frame);

    [[nodiscard]] std::size_t count() const noexcept { return pins_.size(); }
    [[nodiscard]] const ui::PinWindow* find(SnipNumber snip) const noexcept;
    [[nodiscard]] const ui::LeavingPins& leaving() const noexcept { return leaving_; }
    [[nodiscard]] const ui::PinHint* hint() const noexcept { return hint_.get(); }  // null without one

private:
    struct Pin {
        std::unique_ptr<ui::PinWindow> window;
        std::unique_ptr<ShownGif> gif;  // only for one, and it goes first
    };

    bool letLeave(Pin pin);  // false if nothing can move it, and then it is simply gone

    Doors doors_;
    bool isUnseen_;
    ui::PinPainter painter_;
    ui::LeavingPins leaving_;
    WindowsLook look_;
    bool onEveryDesktop_ = true;
    PinFrame frame_;
    unsigned rests_ = 0;
    std::map<SnipNumber, Pin> pins_;
    std::unique_ptr<ui::PinHint> hint_;
};

}  // namespace snip::app

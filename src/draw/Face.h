#pragma once

#include "controls/Xaml.h"
#include "editing/Places.h"
#include "win/WindowsLook.h"

#include <cstdint>
#include <string>

namespace snip::draw {

// How much there is in the window for drawing on a snip.
enum class Mode : std::uint8_t {
    Easy,  // as in the snipping tool that comes with Windows
    Pro,   // all tools and options
};

// All that is in the window in one mode, and what a person does with it. It knows nothing that the other one would
// have to know: what is on the snip, and what becomes of it, belongs to the window. So one can take the place of the
// other at any time.
class Face {
public:
    Face() = default;
    virtual ~Face() = default;
    Face(const Face&) = delete;
    Face& operator=(const Face&) = delete;

    [[nodiscard]] virtual const controls::xaml::Controls::Grid& content() const = 0;
    // It is about to show, and the other one may have had other tools.
    virtual void comes() = 0;
    // What the other one, or the next window, needs of its tools is stored.
    virtual void goes() = 0;

    // How large the snip shows, and which part of it. It can be asked for before the window is there.
    [[nodiscard]] virtual editing::Zoom zoom() const = 0;
    virtual void zoomTo(const editing::Zoom& zoom) = 0;

    // Shows what is so now.
    virtual void refresh() = 0;
    virtual void showButtons() = 0;
    virtual void showProblem(const std::wstring& words) = 0;  // nothing if there is none
    virtual void showCopied() = 0;                             // it is on the clipboard now
    virtual void fitLook(const WindowsLook& look) = 0;

    // What was begun but not finished counts before anything else is done.
    virtual void settle() = 0;
    // Whether something would change then.
    [[nodiscard]] virtual bool isBegun() const = 0;

    // A key that no control has a use for.
    virtual void hearKey(const controls::xaml::Input::KeyRoutedEventArgs& key) = 0;
};

}  // namespace snip::draw

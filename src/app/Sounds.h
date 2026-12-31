#pragma once

#include "win/Worker.h"

namespace snip::app {

// Plays what is heard with a notification of Windows, as after a snip with Windows' own tool. It is the sound that
// is set in Windows, and follows Windows' switch for the sounds of notifications.
//
// Windows' own tool brings a shutter too, but nothing in it ever plays that (ScreenClipping.dll of build 19045).
class Sounds {
public:
    // Ends the one before. Never keeps anybody waiting.
    void play();

private:
    Worker worker_;
};

}  // namespace snip::app

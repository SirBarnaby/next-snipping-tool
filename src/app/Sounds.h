#pragma once

#include "win/Worker.h"

namespace snip::app {

enum class Sound {
    Shutter,       // for a snip of the whole screen, as in Windows' own tool
    Notification,  // as with every notification of Windows
};

// Plays the sounds of Windows' own snipping tool from the files that Windows has. None of them is ours.
// They follow the sounds that are set in Windows, and its switch for those of notifications.
class Sounds {
public:
    // One after the other, but a new notification doesn't wait for the one before. Never keeps anybody waiting.
    void play(Sound sound);

private:
    Worker worker_;
};

}  // namespace snip::app

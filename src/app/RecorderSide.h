#pragma once

#include "app/App.h"
#include "recorder/Recordings.h"
#include "win/Handle.h"

#include <cstdint>
#include <functional>
#include <string>

namespace snip::app {

// The recorder and the app, each in the words of the other. Neither knows the other one.

// What the app hears of a recording.
[[nodiscard]] recorder::Recordings::Events recorderEvents(std::function<App&()> app);

// What the app can ask of the recorder. `recordings` may still be null while the app is made, and
// `opened` gets the process of an editor. `startSelf` starts this program with such words, and `apart`
// is for tests.
[[nodiscard]] App::Doors::Recorder recorderDoors(std::function<recorder::Recordings*()> recordings,
                                                 std::function<void(std::uint64_t recording, Handle editor)> opened,
                                                 std::function<Handle(const std::wstring& words)> startSelf, std::wstring apart = {});

}  // namespace snip::app

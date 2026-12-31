#pragma once

#include "app/App.h"

#include <optional>
#include <string>

namespace snip::app {

// Where a snip or a GIF goes that a person saves from the window for changing it.

// Whether everything is saved into a folder of theirs, so that nobody has to choose a place.
[[nodiscard]] bool hasFolder(const App::Places& places);
// What a snip can be saved as there. Whoever offers all of them has to write the one that the ending says.
enum class Offers { OnlyPng, AllFormats };
// Windows' own window for files. It begins where the file is, or else where something was saved last, with this
// name. Nothing if it was closed. In a test it says what it offers, since nobody is there who could choose.
[[nodiscard]] std::optional<std::wstring> choosePlace(const App::Places& places, HWND owner, FileKind kind, const std::wstring& place,
                                                      const std::wstring& stem, Offers offers = Offers::OnlyPng);

}  // namespace snip::app

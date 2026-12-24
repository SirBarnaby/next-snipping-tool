#pragma once

#include <string_view>

// What an editor leaves in the app's own folder until the app takes it. The app takes nothing else from
// anybody, so everyone has to use these.
namespace snip {

// GIFs, in this folder inside of our own: {a new name}.unfinished.gif
inline constexpr std::wstring_view RecordingsFolder = L"Recordings";
inline constexpr std::wstring_view UnfinishedGif = L".unfinished.gif";
// Snips that were drawn on, directly in our own: "Drawing 1234.png"
inline constexpr std::wstring_view DrawingName = L"Drawing ";
inline constexpr std::wstring_view DrawingEnding = L".png";

}  // namespace snip

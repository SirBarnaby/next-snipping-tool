#include "win/OutOfPictures.h"

// For SnippingInPictures, which is only there to look at. It is Snipping.exe with this in the place
// of src/win/OutOfPictures.cpp: its windows are in every picture of the screen, so that a probe can
// keep pictures of them. It is no part of the app and must never be given to anyone.
namespace snip {

void keepOutOfPictures(HWND) {}
void markOutOfPictures(HWND) {}
bool isOutOfPictures(HWND) noexcept { return false; }

}  // namespace snip

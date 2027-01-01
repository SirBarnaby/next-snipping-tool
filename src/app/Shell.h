#pragma once

#include "core/FileNames.h"
#include "core/Image.h"
#include "core/Saving.h"
#include "win/Handle.h"

#include <windows.h>

#include <functional>
#include <optional>
#include <span>
#include <string>
#include <utility>

namespace snip::app {

// What the program asks of Windows around it.

// The owner of Windows' own windows for files, for whoever has none. So they come to the front and above every pin, on the
// screen with the pointer. Afterwards the program that had the keys before has them again.
class DialogOwner {
public:
    DialogOwner();
    ~DialogOwner();
    DialogOwner(const DialogOwner&) = delete;
    DialogOwner& operator=(const DialogOwner&) = delete;
    [[nodiscard]] HWND window() const noexcept { return window_; }

private:
    HWND before_;
    HWND window_ = nullptr;
};
// Whether this process has the window that gets the keys.
[[nodiscard]] bool isInFront() noexcept;

// Windows' own window for choosing a folder. Nothing if it was closed. COM must be initialized.
[[nodiscard]] std::optional<std::wstring> pickFolder(HWND owner);
// The one for saving a picture under a name. It begins in this folder with this name, whose ending says the format, and
// asks before a file that is there is written over. The same goes for it. What it returns is one of `formats`, or
// with `alsoVideo` an MP4.
[[nodiscard]] std::optional<std::wstring> pickPlace(HWND owner, std::span<const PictureFormat> formats, const std::wstring& folder,
                                                    const std::wstring& name, bool alsoVideo = false);
// The one for opening a picture or a GIF. Windows remembers the folder, and begins in this one the first time.
[[nodiscard]] std::optional<std::wstring> pickPicture(HWND owner, const std::wstring& folder);
// Brings a window of ours to the front, also after a key, when Windows alone wouldn't let it.
void takeForeground(HWND window) noexcept;
// Closes those that this process has open, on whatever thread, as Cancel does. Until then nothing that
// comes after them goes on, such as the end of the program.
void cancelDialogs() noexcept;
void openFolder(const std::wstring& path);
// The folder in the topmost window of File Explorer. Nothing if there is none, or if it shows
// something that isn't a folder on a disk. COM must be initialized.
[[nodiscard]] std::optional<std::wstring> folderInExplorer();
// Into the Recycle Bin. Where there is none, as on a network drive, Windows asks first. False if
// the file is still there.
[[nodiscard]] bool recycle(const std::wstring& path);
// The button of the mouse is held down. Whatever it is dropped on gets a copy of the file, and `shown` hangs on
// the pointer until then, if there is one.
void dragOut(const std::wstring& path, const Image& shown);

// Where copied snips are kept for a day, and what isn't saved yet.
[[nodiscard]] std::wstring ownFolder();
// Where Windows puts its own screenshots. It may not be there yet.
[[nodiscard]] Folder screenshotsFolder();

[[nodiscard]] std::wstring ownPath();  // of this program
// Starts this program once more with these words. Null if Windows can't.
[[nodiscard]] Handle startSelf(const std::wstring& words);

// Whether this runs with the rights of an administrator while the person's other programs don't.
[[nodiscard]] bool isElevated() noexcept;
// Starts this program once more as File Explorer would, without such rights. False if it can't.
[[nodiscard]] bool startSelfByExplorer(const std::wstring& words) noexcept;

// "Start when I sign in" is the same thing here, in Task Manager and in Windows' settings.
class SignIn {
public:
    // Without a usual place, so that a test can't change the real one by a slip.
    explicit SignIn(std::wstring place);

    [[nodiscard]] bool isOn() const;
    void set(bool on) const;
    void forget() const;  // before the program is removed

private:
    std::wstring run_;
    std::wstring approved_;
};

// "Save snips here" in the menu that File Explorer opens on a folder.
class ExplorerMenu {
public:
    explicit ExplorerMenu(std::wstring place) : place_(std::move(place)) {}

    // Also tells File Explorer where the program is now, so call it at each start.
    void show(bool shown) const;

private:
    std::wstring place_;
};

// Holds the place of the only one of its kind. Whoever comes second finds it taken.
class OnlyOne {
public:
    // Tries until the place is free, or until `hasTold` says that whoever has it knows what this one
    // was started for. A process that has ended keeps its place for a moment, and one that is only
    // just starting can't be told anything yet. It gives up only after half a minute,
    // because whoever pressed Edit gets nothing at all then. Without `hasTold` it tries once.
    explicit OnlyOne(const std::wstring& name, const std::function<bool()>& hasTold = {});
    [[nodiscard]] bool isFirst() const noexcept { return isFirst_; }
    void letGo() noexcept { mutex_.reset(); }  // for the next one, while this process still runs

private:
    Handle mutex_;
    bool isFirst_ = false;
};

}  // namespace snip::app

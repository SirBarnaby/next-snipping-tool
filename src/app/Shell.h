#pragma once

#include "core/Saving.h"
#include "win/Handle.h"

#include <windows.h>

#include <optional>
#include <string>

namespace snip::app {

// What the program asks of Windows around it.

// Windows' own window for choosing a folder. Nothing if it was closed. COM must be initialized.
[[nodiscard]] std::optional<std::wstring> pickFolder(HWND owner);
void openFolder(const std::wstring& path);

// Where copied snips are kept for a day, and what isn't saved yet.
[[nodiscard]] std::wstring ownFolder();
// Where Windows puts its own screenshots. It may not be there yet.
[[nodiscard]] Folder screenshotsFolder();

// Starts this program once more with these words. Null if Windows can't.
[[nodiscard]] Handle startSelf(const std::wstring& words);

// "Start when I sign in" is the same thing here, in Task Manager and in Windows' settings.
class SignIn {
public:
    explicit SignIn(std::wstring place = L"Software\\Microsoft\\Windows\\CurrentVersion");

    [[nodiscard]] bool isOn() const;
    void set(bool on) const;

private:
    std::wstring run_;
    std::wstring approved_;
};

// Holds the place of the only one of its kind. Whoever comes second finds it taken.
class OnlyOne {
public:
    explicit OnlyOne(const std::wstring& name);
    [[nodiscard]] bool isFirst() const noexcept { return isFirst_; }

private:
    Handle mutex_;
    bool isFirst_ = false;
};

}  // namespace snip::app

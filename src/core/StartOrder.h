#pragma once

#include <cstdint>
#include <span>
#include <string>

namespace snip {

// The app, its settings window and the GIF editor are one program that is started in different
// ways.
struct StartOrder {
    enum class As {
        App,       // stays, and shows nothing by itself
        Settings,  // the settings window
        Editor,    // the editor for one recording
    };
    As as = As::App;
    // For the editor: which recording it is, and two handles by which it gets that
    std::uint64_t recording = 0;
    std::wstring pictures;
    std::wstring list;
    // Signing in and starting again after a fault are nobody's wish to see something. Anyone who
    // starts the app by hand, as from Start, wants its settings.
    bool isQuiet = false;
    // "Save snips here" in File Explorer. Snips go there from now on.
    std::wstring folder;

    friend bool operator==(const StartOrder&, const StartOrder&) = default;
};

inline constexpr wchar_t QuietWord[] = L"--quiet";
inline constexpr wchar_t SettingsWord[] = L"--settings";
inline constexpr wchar_t EditorWord[] = L"--edit";
inline constexpr wchar_t FolderWord[] = L"--save-here";

// `words` are those after the program's name. What isn't understood is left out, since a wrong
// word must never keep the app from starting.
[[nodiscard]] StartOrder readStartOrder(std::span<const std::wstring> words);

}  // namespace snip

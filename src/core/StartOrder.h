#pragma once

#include "core/Saving.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace snip {

// The app, its settings window and the GIF editor are one program that is started in different
// ways.
struct StartOrder {
    enum class As {
        App,       // stays, and shows nothing by itself
        Settings,  // the settings window
        Editor,    // the editor for one recording
        Drawing,   // the window for drawing on one snip
        Give,      // Windows' own window for sharing one picture, printing it or opening it in another app
        // By setup, before it puts another version in place or removes the program
        End,       // ends all others
        SaveRest,  // what still waits for a folder
        CleanUp,   // takes back what the program has told Windows
    };
    As as = As::App;
    // For the editor: which recording it is, and the handles by which it gets that, as numbers
    std::uint64_t recording = 0;
    std::vector<std::uint64_t> handles;
    // Or the GIF itself if the recorded pictures are gone, and where it was saved, if it was
    struct Gif {
        std::wstring file;
        SavedFile saved;

        friend bool operator==(const Gif&, const Gif&) = default;
    } gif;
    // For drawing: the picture, and where the snip was saved, if it was.
    struct Snip {
        std::uint64_t taken = 0;
        std::wstring file;
        SavedFile saved;
        // The picture shows more than the saved file does, since it was drawn on and only copied.
        bool isChanged = false;

        friend bool operator==(const Snip&, const Snip&) = default;
    } snip;
    // For giving: a finished picture in a file that stays as it is, and the window it is about, as a number. Windows'
    // own window opens there, above it if it is always on top.
    struct Give {
        enum class To { Share, Print, OpenWith };
        To to = To::Share;
        std::wstring file;
        std::uint64_t window = 0;

        friend bool operator==(const Give&, const Give&) = default;
    } give;
    // Signing in and starting again after a fault are nobody's wish to see something. Anyone who
    // starts the app by hand, as from Start, wants its settings.
    bool isQuiet = false;
    // By setup, right after the first installation. Taking snips has to work after the next restart
    // too, so it starts at sign-in until someone turns that off.
    bool isNew = false;
    bool isFromSetup = false;  // also after another version was put in place
    // "Save snips here" in File Explorer. Snips go there from now on.
    std::wstring folder;

    friend bool operator==(const StartOrder&, const StartOrder&) = default;
};

inline constexpr wchar_t QuietWord[] = L"--quiet";
inline constexpr wchar_t SettingsWord[] = L"--settings";
inline constexpr wchar_t EditorWord[] = L"--edit";
inline constexpr wchar_t FolderWord[] = L"--save-here";
inline constexpr wchar_t DrawWord[] = L"--draw";
inline constexpr wchar_t ChangedWord[] = L"--changed";
inline constexpr wchar_t ShareWord[] = L"--share";
inline constexpr wchar_t PrintWord[] = L"--print";
inline constexpr wchar_t OpenWithWord[] = L"--open-with";
// Said by setup, see setup/MakeSetup.cpp.
inline constexpr wchar_t NewWord[] = L"--installed";
inline constexpr wchar_t UpdatedWord[] = L"--updated";
inline constexpr wchar_t EndWord[] = L"--end";
inline constexpr wchar_t SaveRestWord[] = L"--save-rest";
inline constexpr wchar_t CleanUpWord[] = L"--clean-up";
// The words that start drawing on this snip, giving this picture, or editing this GIF.
[[nodiscard]] std::wstring wordsFor(const StartOrder::Snip& snip);
[[nodiscard]] std::wstring wordsFor(const StartOrder::Give& give);
[[nodiscard]] std::wstring wordsFor(std::uint64_t recording, const StartOrder::Gif& gif);

// `words` are those after the program's name. What isn't understood is left out, since a wrong
// word must never keep the app from starting.
[[nodiscard]] StartOrder readStartOrder(std::span<const std::wstring> words);

}  // namespace snip

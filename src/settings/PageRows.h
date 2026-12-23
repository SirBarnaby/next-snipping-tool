#pragma once

#include "core/Settings.h"
#include "text/Text.h"

#include <optional>
#include <span>

namespace snip {

// One row of a page in the settings window, from top to bottom. The window builds its pages from
// these, so that nothing is forgotten and nothing is there twice.
struct PageRow {
    enum class Kind {
        Heading,
        Help,         // a line by itself
        Switch,       // `value`
        TwoChoices,   // `value`: off is `label`, on is `other`
        Look,
        GifRate,
        StartAtSignIn,
        Shortcut,  // `keys`
        Folders,
        LivePanel,    // drawn as it will look
        LivePreview,
        About,
    };
    Kind kind;
    Text label{};
    bool Settings::* value = nullptr;
    std::optional<Text> help;
    Text other{};
    Shortcut Settings::* keys = nullptr;
};

[[nodiscard]] std::span<const PageRow> rowsOf(SettingsPage page) noexcept;
[[nodiscard]] Text titleOf(SettingsPage page) noexcept;

}  // namespace snip

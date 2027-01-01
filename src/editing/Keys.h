#pragma once

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <optional>
#include <string>

// Which keys do what. The tooltips and the menus say the same.
namespace snip::editing {

struct KeyPress {
    int key = 0;  // as Windows counts them
    bool ctrl = false;
    bool shift = false;

    friend bool operator==(const KeyPress&, const KeyPress&) = default;
};

inline constexpr int Backspace = 0x08;  // Windows' own number, as the others in core/Keys.h

// The first one of something is the one that is told, and of a key the one that it means.
template <typename What>
struct Keys {
    What what;
    KeyPress press;
};

template <typename What, std::size_t Count>
[[nodiscard]] std::optional<What> find(const Keys<What> (&all)[Count], const KeyPress& press) noexcept {
    const auto found = std::ranges::find(all, press, &Keys<What>::press);
    return found == std::end(all) ? std::nullopt : std::optional(found->what);
}

// Such as Ctrl+Z.
[[nodiscard]] std::wstring wordsOf(const KeyPress& press);

// Empty if there is none.
template <typename What, std::size_t Count>
[[nodiscard]] std::wstring wordsFor(const Keys<What> (&all)[Count], What what) {
    const auto found = std::ranges::find(all, what, &Keys<What>::what);
    return found == std::end(all) ? std::wstring{} : wordsOf(found->press);
}

// What it is, and its keys if it has any.
[[nodiscard]] std::wstring tipWords(const std::wstring& name, const std::wstring& keys);

}  // namespace snip::editing

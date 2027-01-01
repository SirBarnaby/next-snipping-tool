#pragma once

#include "controls/ControlsWindow.h"
#include "controls/Xaml.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace snip::draw {

// Windows' own pens in Easy mode, and what each of them draws with. That is stored, so the next window has it too.
class EasyPens {
public:
    // Both have to stay for as long as this.
    EasyPens(const controls::xaml::Controls::InkToolbar& tools, const controls::ControlsWindow& window, std::wstring registry);
    ~EasyPens();
    EasyPens(const EasyPens&) = delete;
    EasyPens& operator=(const EasyPens&) = delete;

    // As it was stored last, which can have been in Pro mode. The tools have no pens before they are in the window.
    void load();
    void save() const;
    [[nodiscard]] bool areThere() const noexcept { return !pens_.empty(); }

private:
    // Each with a menu for its color and width. The color is the one that the person has chosen, since Windows
    // chooses others by itself in high contrast.
    struct Pen {
        controls::xaml::Controls::InkToolbarPenButton button;
        std::wstring name;        // as it is stored
        std::uint32_t color = 0;  // the first time, and then the one that was chosen
        int width = 0;            // as it was when the window opened
        bool isNew = false;       // chosen since then
        bool isMenuOpen = false;
    };
    void find();
    void bind(std::size_t pen);
    // Gives back the color, also one that isn't in Windows' list right now.
    std::uint32_t loadLook(const Pen& pen) const;
    void colorChanged(std::size_t pen);
    [[nodiscard]] std::optional<std::uint32_t> read(const std::wstring& name) const noexcept;

    controls::xaml::Controls::InkToolbar tools_;
    const controls::ControlsWindow& window_;
    std::wstring registry_;
    std::vector<Pen> pens_;
    bool wasInHighContrast_ = false;
    std::shared_ptr<bool> isThere_ = std::make_shared<bool>(true);  // for what comes late, when the window may be gone
};

}  // namespace snip::draw

#pragma once

#include "core/Choosing.h"
#include "core/Rect.h"
#include "core/Settings.h"
#include "core/SnipKeys.h"
#include "ui/HelpLayout.h"
#include "ui/PanelLayout.h"
#include "ui/TipLayout.h"
#include "ui/ToolbarLayout.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace snip::view {

// Everything that shows while an area is chosen, and what the mouse and the keys do to it. It
// knows no windows and draws nothing: the view tells it what happens, asks what there is to see
// and does what it wishes for.
class SnipScene {
public:
    struct Screen {
        Rect area;
        unsigned dpi = 96;
    };
    struct Facts {
        std::vector<Screen> screens;
        std::vector<SnipWindow> windows;  // from the front to the back
        Point pointer;
        Settings settings;
        std::optional<std::wstring> folder;  // the name of the one in use
        int textPercent = 100;
        ui::ToolbarStyle style;
        ui::MeasureWords measure;
        bool isRecording = false;
        std::optional<TakenArea> last;
    };
    // What only the program can do.
    struct Wish {
        enum class Do {
            ChooseNumber,    // `number` is 0 to 9
            ExplorerFolder,  // the folder that is open in File Explorer
            FolderMenu,
            DelayMenu,    // `number` is 1 for a GIF, and otherwise 0
            ToolbarMenu,  // a click with the right button
            KeepPanel,    // it was turned on or off, and `number` is 1 or 0
            CopyColor,    // `number` is the color, as look::rgb() takes it
            SayNoLastArea,
            OpenSettings,
            ChooseFolder,  // with the button on the hint about them
        };
        Do what{};
        int number = 0;
        Rect below{};  // on the desktop, for a menu

        friend bool operator==(const Wish&, const Wish&) = default;
    };

    explicit SnipScene(Facts facts);

    // ---- what happens
    void moveTo(Point at);
    void press();
    [[nodiscard]] std::optional<Wish> release();
    [[nodiscard]] std::optional<Wish> pressRight();
    // The pointer may have to follow to pointer().
    [[nodiscard]] std::optional<Wish> act(const KeyAction& action);
    // As if it had been clicked, for Narrator.
    [[nodiscard]] std::optional<Wish> pressButton(std::size_t button) {
        return button < toolbar_.buttons.size() ? choose(button) : std::nullopt;
    }
    void setFolder(std::optional<std::wstring> name);
    // The hint about folders, below their button. It goes with the next key or press, and a drag that begins on it
    // is one like any other. Does nothing if that button isn't there, or if something else is going on.
    void offerFolder();
    // On the hint, as if it had been clicked.
    [[nodiscard]] std::optional<Wish> pressTip(ui::TipLayout::Part part);

    // ---- what comes of it
    [[nodiscard]] Choosing::State state() const noexcept { return choosing_.state(); }
    [[nodiscard]] SnipKind kind() const noexcept { return choosing_.kind(); }
    // The area is for a GIF. Then a click without dragging takes the window under it.
    [[nodiscard]] bool isRecording() const noexcept { return facts_.isRecording; }
    [[nodiscard]] Point pointer() const noexcept { return choosing_.pointer(); }
    [[nodiscard]] const Settings& settings() const noexcept { return facts_.settings; }

    // ---- what there is to see
    // The part that isn't dimmed, with a line around it. Once done, this is the snip.
    [[nodiscard]] std::optional<Rect> area() const noexcept;
    [[nodiscard]] std::span<const Point> line() const noexcept { return choosing_.line(); }
    // The crossing of the guide lines.
    [[nodiscard]] std::optional<Point> guides() const noexcept;
    // Our own cross goes with the guide lines, on which Windows' own is hard to see.
    enum class Pointer { Arrow, WindowsCross, OwnCross };
    [[nodiscard]] Pointer pointerShape() const noexcept {
        return isOnToolbar() || isOnTip() ? Pointer::Arrow : facts_.settings.guideLines ? Pointer::OwnCross : Pointer::WindowsCross;
    }

    // It is out of the way while an area is drawn.
    [[nodiscard]] bool showsToolbar() const noexcept { return !choosing_.isDrawing(); }
    [[nodiscard]] const ui::ToolbarLayout& toolbar() const noexcept { return toolbar_; }
    [[nodiscard]] Rect toolbarPlace() const noexcept;
    [[nodiscard]] std::optional<std::size_t> hoveredButton() const noexcept;
    [[nodiscard]] bool isButtonPressed() const noexcept { return pressed_ && pressed_ == hoveredButton(); }
    [[nodiscard]] std::optional<std::size_t> focusedButton() const noexcept { return focused_; }

    // Words just below the toolbar, wherever that is, also while it is out of the way.
    struct Note {
        Rect place;
        ui::NoteLayout layout;
    };
    [[nodiscard]] Note note(std::wstring words) const;

    // What F1 has brought up, until the next key or press.
    [[nodiscard]] const std::optional<ui::HelpLayout>& help() const noexcept { return help_; }
    [[nodiscard]] std::vector<ui::KeyMeaning> helpKeys() const;  // those without a button
    [[nodiscard]] const std::optional<ui::TipLayout>& tip() const noexcept { return tip_; }
    [[nodiscard]] std::optional<ui::TipLayout::Part> hoveredPart() const noexcept { return tip_ ? tip_->partAt(pointer()) : std::nullopt; }
    [[nodiscard]] bool isPartPressed() const noexcept { return pressedPart_ && pressedPart_ == hoveredPart(); }

    struct Panel {
        Rect place;
        ui::PanelLayout layout;
    };
    // As many as the magnifier shows, row by row, with the pointer in the middle.
    using Colors = std::array<std::uint32_t, ui::PanelFacts::Side * ui::PanelFacts::Side>;
    // `colorsAround` reads the frozen picture. Without it there is no panel, because it would say
    // something that isn't true.
    using ColorsAround = std::function<void(Point at, Colors& colors)>;
    [[nodiscard]] std::optional<Panel> panel(const ColorsAround& colorsAround) const;
    // Wishes for the color under the pointer, and is closed then. Nothing if the panel doesn't show it.
    [[nodiscard]] std::optional<Wish> copyColor(const ColorsAround& colorsAround);

private:
    // Whether the panel says which color it is.
    [[nodiscard]] bool hasColor() const noexcept { return facts_.settings.panelColor && !facts_.settings.panelMinimal; }
    // Whether what lies there is seen as it is, and is rather light.
    [[nodiscard]] bool isBright(const Rect& place, const ColorsAround& colorsAround) const;
    [[nodiscard]] const Screen& screenAt(Point at) const noexcept;
    void layOutToolbar();
    [[nodiscard]] ui::HelpLayout layOutHelp() const;
    [[nodiscard]] Point belowEdge(Point at) const noexcept;
    [[nodiscard]] bool isOnToolbar() const noexcept;
    [[nodiscard]] bool isOnTip() const noexcept { return tip_ && tip_->isOnBox(pointer()); }
    [[nodiscard]] std::optional<Wish> choose(std::size_t button);
    [[nodiscard]] std::optional<Wish> actInToolbar(KeyAction::Kind action);
    void moveFocus(int by) noexcept;

    Facts facts_;
    Choosing choosing_;
    Screen home_;  // where the toolbar is
    ui::ToolbarLayout toolbar_;
    std::optional<Point> pressedAt_;
    std::optional<std::size_t> pressed_;
    std::optional<std::size_t> focused_;  // the keys are for the toolbar as long as there is one
    std::optional<ui::HelpLayout> help_;
    std::optional<ui::TipLayout> tip_;
    std::optional<Point> pressedOnTip_;  // where, until it is let go or becomes a drag
    std::optional<ui::TipLayout::Part> pressedPart_;
};

}  // namespace snip::view

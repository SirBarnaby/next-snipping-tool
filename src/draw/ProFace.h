#pragma once

#include "draw/DrawCommands.h"
#include "draw/Face.h"
#include "draw/ProOptions.h"
#include "draw/SheetView.h"
#include "editing/window/CommandButtons.h"
#include "editing/window/Rows.h"
#include "editing/window/SettingBoxes.h"
#include "text/Text.h"

#include <cstddef>
#include <functional>
#include <string>

namespace snip::draw {

class DrawWindow;

// Pro mode: all tools in the header, below them what belongs to the one in hand, and then only the picture. It works
// as the GIF editor does.
class ProFace final : public Face {
public:
    // The window has to stay for as long as this.
    explicit ProFace(DrawWindow& window);

    [[nodiscard]] const controls::xaml::Controls::Grid& content() const override { return content_; }
    void comes() override;
    void goes() override;
    [[nodiscard]] editing::Zoom zoom() const override { return picture_.zoom(); }
    void zoomTo(const editing::Zoom& zoom) override;
    void refresh() override;
    void showButtons() override;
    void showProblem(const std::wstring& words) override;
    void showCopied() override { picture_.say(text(Text::Copied)); }
    void fitLook(const WindowsLook& look) override;
    void settle() override;
    [[nodiscard]] bool isBegun() const override { return picture_.hasWords(); }
    void hearKey(const controls::xaml::Input::KeyRoutedEventArgs& key) override;

    // A key, if the control that has the focus has no use for it. Says whether it was used.
    bool press(winrt::Windows::System::VirtualKey key, bool ctrl, bool shift);

    // For tests.
    [[nodiscard]] SheetView& picture() noexcept { return picture_; }
    [[nodiscard]] editing::SettingBoxes& boxes() noexcept { return boxes_; }
    [[nodiscard]] ProOptions& toolOptions() noexcept { return options_; }
    [[nodiscard]] const controls::xaml::Controls::MenuFlyout& menu() const noexcept { return menu_; }  // open now, or the last one that was

private:
    [[nodiscard]] SheetView::Doors pictureDoors();
    void bindKeys();
    void bindRows();
    void bindZoom();
    void run(Command command);
    void openMenu(winrt::Windows::Foundation::Point at);  // on the picture
    void openMore();                                      // that of the header
    void add(Command command);
    void addLine() const;
    bool endWhatIsBegun(bool counts);
    bool pressArrow(winrt::Windows::System::VirtualKey key, bool shift);

    void showStatus();
    void showZoom();
    void sayWhereItIs();
    void openOptions(bool isOpen);
    void fitRows();

    DrawWindow& window_;
    controls::xaml::Controls::Grid content_;
    editing::Rows rows_;
    SheetView picture_;
    editing::SettingBoxes boxes_;
    ProOptions options_;
    editing::CommandButtons<Command> buttons_;
    controls::xaml::Controls::MenuFlyout menu_{nullptr};
    std::wstring said_;               // what Narrator heard last about where it is
    std::size_t lettersInRows_ = 0;   // of what can get longer there
    bool isOpen_ = false;             // the rest of the second row, for which there is too little room
    bool isShowingZoom_ = false;      // so what its slider says about it is no news
};

}  // namespace snip::draw

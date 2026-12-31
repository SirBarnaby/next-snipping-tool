#pragma once

#include "editing/window/PictureRoom.h"
#include "editing/window/ToolOptions.h"
#include "editing/window/Xaml.h"

#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace snip::editing {

// The rows of an editor's window: what they say, what they leave out when there is little room, and the way from
// one to the next. By the names that their parts have in Markup.h.
class Rows {
public:
    explicit Rows(const xaml::Controls::Grid& content);

    void setWords(const wchar_t* name, const std::wstring& words) const;
    // The place and the color under the pointer.
    void showPointed(const std::optional<PictureRoom::Pointed>& at) const;
    // Nothing if there is none. Narrator says a new one.
    void showProblem(const std::wstring& words, const PictureRoom& picture) const;

    void leaveOut(const wchar_t* row, std::span<const wchar_t* const> leastFirst) const;
    void fitOptions(ToolOptions& options);
    // The same where a button follows them, MoreOptions, that is only there if there is too little room. With `isOpen`
    // the rest stands below them, over the picture, and else it is left out. Whether there is too little room.
    bool foldOptions(ToolOptions& options, bool isOpen);
    // Another size of the text, so what the options needed until now says nothing.
    void forgetHeight() noexcept { optionsFitIn_ = 0; }

    [[nodiscard]] xaml::DependencyObject focused() const;
    // `enter` says whether it has given the focus to something in that part. Else the first control there gets it.
    void moveOn(std::span<const wchar_t* const> parts, bool back, const std::function<bool(std::wstring_view part)>& enter = {}) const;

private:
    void keepHeightOfOptions();

    xaml::Controls::Grid content_;
    double optionsFitIn_ = 0;  // the width of the window for which their row has kept its height
};

}  // namespace snip::editing

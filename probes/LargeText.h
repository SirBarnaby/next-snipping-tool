#pragma once

#include "controls/Parts.h"

// What Windows' own text size makes of a window with controls, without changing that setting: every text
// gets the size it would have then. Lists behind buttons have a tree of their own and stay as they are.
namespace probe {

namespace xaml = snip::controls::xaml;

class LargeText {
public:
    explicit LargeText(int percent) : percent_(percent) {}

    // Again after something new has come into the window. No text grows twice.
    void enlarge(const xaml::DependencyObject& part) const {
        if (percent_ == 100 || !part) {
            return;  // a part can go while the text beside it grows
        }
        if (const auto words = part.try_as<xaml::Controls::TextBlock>()) {
            grow(words);
        } else if (const auto box = part.try_as<xaml::Controls::TextBox>()) {
            grow(box);
        }
        for (int i = 0; i < xaml::Media::VisualTreeHelper::GetChildrenCount(part); ++i) {
            enlarge(xaml::Media::VisualTreeHelper::GetChild(part, i));
        }
    }

private:
    template <typename Words>
    void grow(const Words& words) const {
        if (words.IsTextScaleFactorEnabled() && !words.Tag()) {
            words.Tag(winrt::box_value(words.FontSize()));
            words.FontSize(snip::controls::enlarged(words.FontSize(), percent_));
        }
    }

    int percent_;
};

}  // namespace probe

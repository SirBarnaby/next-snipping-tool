#include "draw/CopiedSign.h"

#include "theme/Motion.h"

#include <initializer_list>

namespace snip::draw {
namespace {

namespace xaml = controls::xaml;
using namespace xaml::Media::Animation;
using motion::Length;

constexpr wchar_t CheckMark[] = L"\uE73E";

xaml::Media::Animation::KeyTime after(Length length) { return KeyTimeHelper::FromTimeSpan(length); }

struct Key {
    Length at{};
    double value = 0;
    bool jumps = false;  // instead of going there from the last one
};

void add(const Storyboard& all, const xaml::DependencyObject& what, const wchar_t* property, std::initializer_list<Key> keys) {
    const DoubleAnimationUsingKeyFrames path;
    for (const Key& key : keys) {
        const DoubleKeyFrame frame = key.jumps ? DoubleKeyFrame(DiscreteDoubleKeyFrame()) : DoubleKeyFrame(LinearDoubleKeyFrame());
        frame.KeyTime(after(key.at));
        frame.Value(key.value);
        path.KeyFrames().Append(frame);
    }
    Storyboard::SetTarget(path, what);
    Storyboard::SetTargetProperty(path, property);
    all.Children().Append(path);
}

// Another letter from the one moment to the other.
void addLetter(const Storyboard& all, const xaml::Controls::FontIcon& icon, Length from, Length to) {
    const ObjectAnimationUsingKeyFrames letters;
    letters.EnableDependentAnimation(true);
    for (const auto& [at, letter] : {std::pair(from, winrt::hstring(CheckMark)), std::pair(to, icon.Glyph())}) {
        const DiscreteObjectKeyFrame frame;
        frame.KeyTime(after(at));
        frame.Value(winrt::box_value(letter));
        letters.KeyFrames().Append(frame);
    }
    Storyboard::SetTarget(letters, icon);
    Storyboard::SetTargetProperty(letters, L"Glyph");
    all.Children().Append(letters);
}

}  // namespace

CopiedSign::CopiedSign(const xaml::Controls::FontIcon& icon, const xaml::UIElement& veil) : icon_(icon), veil_(veil) {
    icon_.RenderTransformOrigin({0.5, 0.5});
    icon_.RenderTransform(size_);
}

void CopiedSign::show(bool moves) {
    using namespace motion::copied;
    if (now_) {
        now_.Stop();  // with the icon back in its place
    }
    now_ = Storyboard();
    now_.FillBehavior(FillBehavior::Stop);
    add(now_, veil_, L"Opacity", {{Length{}, 1, true}, {VeilGoes, 1, true}, {VeilIsGone, 0, !moves}});
    if (moves) {
        addLetter(now_, icon_, IconIsGone, CheckIsGone);
        add(now_, icon_, L"Opacity",
            {{Length{}, 1, true}, {IconIsGone, 0}, {CheckIsLargest, 1}, {CheckGoes, 1}, {CheckIsGone, 0}, {IconIsBack, 1}});
        for (const wchar_t* const direction : {L"ScaleX", L"ScaleY"}) {
            add(now_, size_, direction,
                {{Length{}, 1, true}, {IconIsGone, IconShrinks}, {IconIsGone, CheckBegins, true}, {CheckIsLargest, CheckLargest}, {CheckIsThere, 1}});
        }
    } else {
        addLetter(now_, icon_, Length{}, CheckGoes);
    }
    now_.Begin();
}

}  // namespace snip::draw

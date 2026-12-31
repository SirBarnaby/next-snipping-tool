#include "controls/SaveQuestion.h"

#include "text/Text.h"

#include <utility>

namespace snip::controls {

SaveQuestion::SaveQuestion(const ControlsWindow& window, std::wstring words, std::function<void(Answer)> answered, std::wstring title)
    : window_(window), title_(std::move(title)), words_(std::move(words)), answered_(std::move(answered)) {}

void SaveQuestion::ask() {
    if (open_ && open_->dialog) {  // the last one is still fading out, and Windows shows only one
        answered_(Answer::Cancel);
        return;
    }
    const xaml::Controls::ContentDialog dialog;
    open_ = std::make_shared<Open>(Open{.dialog = dialog, .answered = answered_});
    dialog.XamlRoot(window_.root().XamlRoot());
    dialog.RequestedTheme(window_.root().RequestedTheme());
    dialog.Content(winrt::box_value(winrt::hstring(words_)));
    if (!title_.empty()) {
        dialog.Title(winrt::box_value(winrt::hstring(title_)));
    }
    // Or Narrator only reads the first button.
    xaml::Automation::AutomationProperties::SetName(dialog, winrt::hstring(title_.empty() ? words_ : title_ + L" " + words_));
    dialog.PrimaryButtonText(winrt::hstring(text(Text::Save)));
    dialog.SecondaryButtonText(winrt::hstring(text(Text::DontSave)));
    dialog.CloseButtonText(winrt::hstring(text(Text::Cancel)));
    dialog.DefaultButton(xaml::Controls::ContentDialogButton::Primary);

    // ShowAsync() only tells the answer once the question has faded out. And it never does if a
    // button was pressed before the question was quite open, as with a quick Enter: then the click
    // comes, but the question stays.
    dialog.PrimaryButtonClick([open = open_](const auto&, const auto&) { open->answer(Answer::Save); });
    dialog.SecondaryButtonClick([open = open_](const auto&, const auto&) { open->answer(Answer::DontSave); });
    dialog.CloseButtonClick([open = open_](const auto&, const auto&) { open->answer(Answer::Cancel); });
    dialog.Closing([open = open_](const auto&, const auto&) { open->answer(Answer::Cancel); });  // with Esc
    dialog.Opened([open = open_](const auto& opened, const auto&) {
        if (!open->answered) {
            opened.Hide();
        }
    });
    dialog.Closed([open = open_](const auto&, const auto&) { open->dialog = nullptr; });
    dialog.ShowAsync();
}

void SaveQuestion::Open::answer(Answer answer) {
    if (const auto tell = std::exchange(answered, nullptr)) {
        tell(answer);
    }
}

}  // namespace snip::controls

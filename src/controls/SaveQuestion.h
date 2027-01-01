#pragma once

#include "controls/ControlsWindow.h"
#include "core/Saving.h"

#include <functional>
#include <memory>
#include <string>

namespace snip::controls {

// Windows' own question before a window with changes closes: Save, Don't save or Cancel.
class SaveQuestion {
public:
    using Answer = SaveAnswer;

    // `answered` is called once for each question, from inside the click, so it may only note what
    // to do. The window must stay as long as this. `title` is the question itself if `words` only says why.
    SaveQuestion(const ControlsWindow& window, std::wstring words, std::function<void(Answer)> answered, std::wstring title = {});

    void ask();

private:
    struct Open {
        xaml::Controls::ContentDialog dialog;
        std::function<void(Answer)> answered;

        void answer(Answer answer);
    };

    const ControlsWindow& window_;
    std::wstring title_;
    std::wstring words_;
    std::function<void(Answer)> answered_;
    std::shared_ptr<Open> open_;
};

}  // namespace snip::controls

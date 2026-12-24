#pragma once

#include "link/Link.h"
#include "recorder/RecordingFiles.h"
#include "recorder/editor/SaveDesk.h"
#include "recorder/editor/SharedRecording.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace snip::recorder::editor {

// A GIF that the editor writes into the app's own folder. One that is closed is to be saved, so if
// the editor is ended before the app has it, the next start of the app finds it, as after a crash.
// Before that it goes with the editor, however that ends.
class EditedGif final : public NewGif {
public:
    explicit EditedGif(const std::filesystem::path& folder);
    ~EditedGif() override;
    EditedGif(const EditedGif&) = delete;
    EditedGif& operator=(const EditedGif&) = delete;

    void append(std::span<const std::byte> bytes) override { file_->append(bytes); }
    void replaceStart(std::span<const std::byte> bytes) override { file_->replaceStart(bytes); }
    [[nodiscard]] std::wstring close() override;
    void giveAway() noexcept override;
    void takeBack() noexcept override { isGiven_ = false; }

private:
    std::filesystem::path path_;
    std::optional<GifFile> file_;
    Handle guard_;  // so that an app that starts meanwhile doesn't take it for a leftover
    bool isGiven_ = false;
};

// The app, through the link between our processes.
class AppLink final : public SaveDesk::App {
public:
    // `heard` gets what the app says to the editor of that recording, on this thread and while the
    // app waits for the answer. That can be in the middle of send(), so what it does about the GIF has
    // to come later. `apart` is for tests.
    AppLink(std::uint64_t recording, std::function<bool(const link::Message&)> heard, std::function<void()> startApp,
            const std::wstring& apart = {});

    [[nodiscard]] bool isThere() override;
    [[nodiscard]] bool send(const link::Message& message) override;
    void start() override { startApp_(); }

private:
    link::Link link_;
    std::function<void()> startApp_;
    std::wstring apart_;
};

// Each editor has a name of its own, by which the others find it.
[[nodiscard]] std::wstring editorName(std::uint64_t recording, const std::wstring& apart);

// Shows the editor of that recording and brings it to the front. False if none can be found, as while
// it is only just starting.
[[nodiscard]] bool showEditor(std::uint64_t recording, const std::wstring& apart = {});

// For the app: starts `program` with these words as the editor of the recording, and hands that
// over, with what an editor before it has made of it. Null if there is an editor for it already,
// which comes to the front then.
[[nodiscard]] Handle openEditor(const Recording& recording, const SharedRecording* edited, const std::filesystem::path& program,
                                const std::vector<std::wstring>& words, const std::wstring& apart = {});

}  // namespace snip::recorder::editor

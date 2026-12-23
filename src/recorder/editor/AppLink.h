#pragma once

#include "link/Link.h"
#include "recorder/RecordingFiles.h"
#include "recorder/editor/SaveDesk.h"
#include "recorder/editor/SharedRecording.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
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

private:
    std::filesystem::path path_;
    std::optional<GifFile> file_;
    Handle guard_;  // so that an app that starts meanwhile doesn't take it for a leftover
    bool isGiven_ = false;
};

// The app, through the link between our processes.
class AppLink final : public SaveDesk::App {
public:
    // What it takes to start the app. The first one is the program.
    using Command = std::vector<std::wstring>;

    // `heard` gets what the app says to the editor of that recording, on this thread and while
    // the app waits, so it may only note what to do. `apart` is for tests.
    AppLink(std::uint64_t recording, std::function<bool(const link::Message&)> heard, Command app,
            const std::wstring& apart = {});

    [[nodiscard]] bool isThere() override;
    [[nodiscard]] bool send(const link::Message& message) override;
    void start() override;

private:
    link::Link link_;
    Command app_;
    std::wstring apart_;
};

// For the app: the editors that are open, one for each recording.
class Editors {
public:
    // `program` is started with `arguments`, the folder for new files, and the recording.
    Editors(std::filesystem::path program, std::vector<std::wstring> arguments, std::filesystem::path folder,
            std::wstring apart = {});

    // Opens the editor, or brings the one forward that is open already.
    void open(const Recording& recording, const link::Link& app);
    [[nodiscard]] std::size_t count();

private:
    void forgetClosed();

    std::filesystem::path program_;
    std::vector<std::wstring> arguments_;
    std::wstring apart_;
    std::map<std::uint64_t, Handle> open_;  // their processes
};

}  // namespace snip::recorder::editor

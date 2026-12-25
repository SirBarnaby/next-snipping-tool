#pragma once

#include "recorder/PictureStore.h"
#include "recorder/gif/GifEncoder.h"
#include "win/Handle.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <vector>

// The files behind a recording. Everything here throws std::system_error with Windows' reason.
namespace snip::recorder {

// The same file or memory for another process, which can inherit this and do no more with it than
// `access` says.
[[nodiscard]] Handle copyForReading(HANDLE handle, DWORD access);

// Room for the pictures of a recording in a file. Windows keeps it in memory as long as there
// is enough, and a long recording doesn't push other programs out. The file is gone once this
// is destroyed, also after a crash of the app. Only a power cut leaves it, see leftBehindIn().
class FileBlocks final : public BlockSource {
public:
    explicit FileBlocks(const std::filesystem::path& folder);

    std::span<std::byte> newBlock() override;

    [[nodiscard]] std::uint64_t size() const noexcept { return size_; }
    // For another process. As long as it has this, the file stays.
    [[nodiscard]] Handle shareForReading() const { return copyForReading(file_.get(), GENERIC_READ); }
    // Where something in one of the blocks is in the file. Throws std::invalid_argument if it is
    // in none of them.
    [[nodiscard]] std::uint64_t placeOf(const std::byte* inBlock) const;

private:
    struct Unmapper {
        void operator()(void* view) const noexcept;
    };

    Handle file_;
    std::uint64_t size_ = 0;
    std::vector<std::unique_ptr<void, Unmapper>> views_;
};

// A new name for a GIF that is being made, such as {...}.unfinished.gif.
[[nodiscard]] std::filesystem::path unfinishedGifIn(const std::filesystem::path& folder);

// For the start of the app: the GIFs that a crash left in the folder, for gif::finishGif(). Those
// of a recording that is still running are left out. Pictures that a power cut left are deleted.
[[nodiscard]] std::vector<std::filesystem::path> leftBehindIn(const std::filesystem::path& folder);

// The GIF while it is being written. Windows has every frame as soon as it is written, so a
// crash of the app loses none of them.
class GifFile final : public gif::GifSink {
public:
    // Throws if there is a file with that name.
    explicit GifFile(const std::filesystem::path& path);

    void append(std::span<const std::byte> bytes) override;
    void replaceStart(std::span<const std::byte> bytes) override;

    // How large the file is so far. Any thread can ask.
    [[nodiscard]] std::uint64_t size() const noexcept { return size_; }

    // Lets Windows delete the file once this is gone, also after a crash, or takes that back.
    // Until then it can be written as before.
    void goWithTheApp(bool goes);

private:
    void write(std::uint64_t place, std::span<const std::byte> bytes);

    Handle file_;
    Handle eraser_;  // the same file, open for deleting while it is to go
    std::atomic<std::uint64_t> size_ = 0;
};

}  // namespace snip::recorder

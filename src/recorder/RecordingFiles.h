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

// Room for the pictures of a recording in a file. Windows keeps it in memory as long as there
// is enough, and a long recording doesn't push other programs out. The file is gone once this
// is destroyed, also after a crash.
class FileBlocks final : public BlockSource {
public:
    explicit FileBlocks(const std::filesystem::path& folder);

    std::span<std::byte> newBlock() override;

private:
    struct Unmapper {
        void operator()(void* view) const noexcept;
    };

    Handle file_;
    std::uint64_t size_ = 0;
    std::vector<std::unique_ptr<void, Unmapper>> views_;
};

// A new name for a GIF that is being made, such as {...}.unfinished.gif. One that is still there
// when the app starts was left behind by a crash, see gif::finishGif().
[[nodiscard]] std::filesystem::path unfinishedGifIn(const std::filesystem::path& folder);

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

private:
    void write(std::uint64_t place, std::span<const std::byte> bytes);

    Handle file_;
    std::atomic<std::uint64_t> size_ = 0;
};

}  // namespace snip::recorder

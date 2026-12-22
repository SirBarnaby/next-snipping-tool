#include "Check.h"
#include "recorder/RecordingFiles.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <system_error>
#include <vector>

using namespace snip::test;
using snip::recorder::FileBlocks;
using snip::recorder::GifFile;

namespace {

// An empty folder that is gone after the test.
class TestFolder {
public:
    TestFolder()
        : path_(std::filesystem::temp_directory_path() /
                ("RecordingFilesTests" + std::to_string(GetCurrentProcessId()))) {
        std::filesystem::create_directory(path_);
    }
    ~TestFolder() {
        std::error_code ignored;
        std::filesystem::remove_all(path_, ignored);
    }
    TestFolder(const TestFolder&) = delete;
    TestFolder& operator=(const TestFolder&) = delete;

    [[nodiscard]] const std::filesystem::path& path() const { return path_; }
    [[nodiscard]] bool empty() const { return std::filesystem::is_empty(path_); }

private:
    std::filesystem::path path_;
};

std::string contents(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

std::span<const std::byte> bytesOf(const std::string& text) { return std::as_bytes(std::span(text)); }

void keepsBlocksApart() {
    const TestFolder folder;
    {
        FileBlocks blocks(folder.path());
        std::vector<std::span<std::byte>> given;
        for (const std::size_t size : {100'000, 1, 65'536, 65'537, 16 << 20}) {
            given.push_back(blocks.newBlock(size));
            CHECK(given.back().size() == size);
            std::ranges::fill(given.back(), static_cast<std::byte>(given.size()));
        }
        for (std::size_t i = 0; i < given.size(); ++i) {
            CHECK(std::ranges::all_of(
                given[i], [&](std::byte value) { return value == static_cast<std::byte>(i + 1); }));
        }
        CHECK(!folder.empty());
    }
    CHECK(folder.empty());
}

void failsWithoutAFolder() {
    const TestFolder folder;
    CHECK(throws<std::system_error>([&] { FileBlocks blocks(folder.path() / "missing"); }));
    CHECK(throws<std::system_error>([&] { GifFile file(folder.path() / "missing" / "a.gif"); }));
}

void failsWhenTheDiskIsFull() {
    const TestFolder folder;
    FileBlocks blocks(folder.path());
    const std::span<std::byte> block = blocks.newBlock(1000);
    CHECK(throws<std::system_error>([&] { (void)blocks.newBlock(std::size_t{1} << 50); }));
    std::ranges::fill(block, std::byte{1});  // what was given stays usable
    CHECK(blocks.newBlock(1000).size() == 1000);
}

void writesTheGif() {
    const TestFolder folder;
    const std::filesystem::path path = folder.path() / L"Recording \u00f5.gif";
    {
        GifFile file(path);
        file.append(bytesOf("start"));
        file.append(bytesOf(" and more"));
        CHECK(contents(path) == "start and more");  // readable while it is being written
        file.replaceStart(bytesOf("START"));
        file.append(bytesOf("."));
        CHECK(throws<std::system_error>([&] { GifFile again(path); }));
    }
    CHECK(contents(path) == "START and more.");
}

}  // namespace

int main() {
    keepsBlocksApart();
    failsWithoutAFolder();
    failsWhenTheDiskIsFull();
    writesTheGif();
    return checkResult();
}

#include "recorder/RecordingFiles.h"

#include <objbase.h>

#include <array>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace snip::recorder {
namespace {

constexpr std::wstring_view Unfinished = L".unfinished.gif";

constexpr DWORD upperHalf(std::uint64_t value) { return static_cast<DWORD>(value >> 32); }
constexpr DWORD lowerHalf(std::uint64_t value) { return static_cast<DWORD>(value & 0xFFFFFFFF); }

Handle createFile(const std::filesystem::path& path, DWORD sharing, DWORD attributes) {
    Handle file(CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, sharing, nullptr, CREATE_NEW,
                            attributes, nullptr));
    if (file.get() == INVALID_HANDLE_VALUE) {
        throwLastError("CreateFile");
    }
    return file;
}

std::filesystem::path unusedName(const std::filesystem::path& folder) {
    GUID id{};
    if (const HRESULT result = CoCreateGuid(&id); FAILED(result)) {
        throw std::system_error(result, std::system_category(), "CoCreateGuid");
    }
    std::array<wchar_t, 39> text{};  // the length of {00000000-0000-0000-0000-000000000000}
    StringFromGUID2(id, text.data(), static_cast<int>(text.size()));
    return folder / text.data();
}

}  // namespace

Handle copyForReading(HANDLE handle, DWORD access) {
    HANDLE copy = nullptr;
    if (!DuplicateHandle(GetCurrentProcess(), handle, GetCurrentProcess(), &copy, access, TRUE, 0)) {
        throwLastError("DuplicateHandle");
    }
    return Handle(copy);
}

void FileBlocks::Unmapper::operator()(void* view) const noexcept { UnmapViewOfFile(view); }

FileBlocks::FileBlocks(const std::filesystem::path& folder)
    : file_(createFile(unusedName(folder), 0, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE)) {}

std::span<std::byte> FileBlocks::newBlock() {
    const std::uint64_t start = size_;
    const std::uint64_t end = start + BlockSize;
    // Makes the file longer, or fails if the disk is full.
    const Handle mapping(CreateFileMappingW(file_.get(), nullptr, PAGE_READWRITE, upperHalf(end),
                                            lowerHalf(end), nullptr));
    if (!mapping) {
        throwLastError("CreateFileMapping");
    }
    std::unique_ptr<void, Unmapper> view(
        MapViewOfFile(mapping.get(), FILE_MAP_WRITE, upperHalf(start), lowerHalf(start), BlockSize));
    if (!view) {
        throwLastError("MapViewOfFile");
    }
    const std::span<std::byte> block(static_cast<std::byte*>(view.get()), BlockSize);
    views_.push_back(std::move(view));
    size_ = end;
    return block;
}

std::uint64_t FileBlocks::placeOf(const std::byte* inBlock) const {
    for (std::size_t i = 0; i < views_.size(); ++i) {
        const auto* const block = static_cast<const std::byte*>(views_[i].get());
        if (inBlock >= block && inBlock < block + BlockSize) {
            return std::uint64_t{i} * BlockSize + static_cast<std::uint64_t>(inBlock - block);
        }
    }
    throw std::invalid_argument("Not a place in the file");
}

std::filesystem::path unfinishedGifIn(const std::filesystem::path& folder) {
    std::filesystem::path name = unusedName(folder);
    name += Unfinished;
    return name;
}

std::vector<std::filesystem::path> leftBehindIn(const std::filesystem::path& folder) {
    std::vector<std::filesystem::path> gifs;
    std::error_code noFolder;  // then nothing was ever recorded
    for (const auto& entry : std::filesystem::directory_iterator(folder, noFolder)) {
        const std::filesystem::path& path = entry.path();
        const std::wstring name = path.filename().wstring();
        if (!name.starts_with(L'{')) {
            continue;
        }
        if (name.ends_with(Unfinished)) {
            // Whoever still writes it doesn't let anybody else write.
            const Handle file(CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                          FILE_ATTRIBUTE_NORMAL, nullptr));
            if (file.get() != INVALID_HANDLE_VALUE) {
                gifs.push_back(path);
            }
        } else if (name.ends_with(L'}')) {
            DeleteFileW(path.c_str());  // fails while a recording uses it
        }
    }
    return gifs;
}

GifFile::GifFile(const std::filesystem::path& path)
    : file_(createFile(path, FILE_SHARE_READ | FILE_SHARE_DELETE, FILE_ATTRIBUTE_NORMAL)) {}

void GifFile::append(std::span<const std::byte> bytes) {
    write(size_, bytes);
    size_ += bytes.size();
}

void GifFile::replaceStart(std::span<const std::byte> bytes) { write(0, bytes); }

void GifFile::goWithTheApp(bool goes) {
    if (!eraser_) {
        eraser_.reset(ReOpenFile(file_.get(), DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, 0));
    }
    FILE_DISPOSITION_INFO disposition{.DeleteFile = static_cast<BOOLEAN>(goes)};
    if (!SetFileInformationByHandle(eraser_.get(), FileDispositionInfo, &disposition, sizeof disposition)) {
        throwLastError("SetFileInformationByHandle");
    }
    if (!goes) {
        eraser_.reset();
    }
}

void GifFile::write(std::uint64_t place, std::span<const std::byte> bytes) {
    OVERLAPPED at{};
    at.Offset = lowerHalf(place);
    at.OffsetHigh = upperHalf(place);
    DWORD written = 0;
    if (!WriteFile(file_.get(), bytes.data(), static_cast<DWORD>(bytes.size()), &written, &at)) {
        throwLastError("WriteFile");
    }
}

}  // namespace snip::recorder

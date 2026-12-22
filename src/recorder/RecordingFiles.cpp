#include "recorder/RecordingFiles.h"

#include <objbase.h>

#include <array>

namespace snip::recorder {
namespace {

// A part of a file can only be mapped from a multiple of this.
constexpr std::uint64_t MappingStep = std::uint64_t{64} << 10;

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

void FileBlocks::Unmapper::operator()(void* view) const noexcept { UnmapViewOfFile(view); }

FileBlocks::FileBlocks(const std::filesystem::path& folder)
    : file_(createFile(unusedName(folder), 0, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE)) {}

std::span<std::byte> FileBlocks::newBlock(std::size_t size) {
    const std::uint64_t start = size_;
    const std::uint64_t end = start + (size + MappingStep - 1) / MappingStep * MappingStep;
    // Makes the file longer, or fails if the disk is full.
    const Handle mapping(CreateFileMappingW(file_.get(), nullptr, PAGE_READWRITE, upperHalf(end),
                                            lowerHalf(end), nullptr));
    if (!mapping) {
        throwLastError("CreateFileMapping");
    }
    size_ = end;
    views_.emplace_back(
        MapViewOfFile(mapping.get(), FILE_MAP_WRITE, upperHalf(start), lowerHalf(start), size));
    if (!views_.back()) {
        throwLastError("MapViewOfFile");
    }
    return {static_cast<std::byte*>(views_.back().get()), size};
}

GifFile::GifFile(const std::filesystem::path& path)
    : file_(createFile(path, FILE_SHARE_READ, FILE_ATTRIBUTE_NORMAL)) {}

void GifFile::append(std::span<const std::byte> bytes) {
    write(size_, bytes);
    size_ += bytes.size();
}

void GifFile::replaceStart(std::span<const std::byte> bytes) { write(0, bytes); }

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

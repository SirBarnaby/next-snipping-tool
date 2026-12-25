#include "recorder/editor/SharedRecording.h"

#include "recorder/RecordingFiles.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <span>
#include <stdexcept>
#include <utility>

namespace snip::recorder::editor {
namespace {

struct Unmapper {
    void operator()(const void* view) const noexcept { UnmapViewOfFile(view); }
};
using View = std::unique_ptr<const void, Unmapper>;

View mapForReading(HANDLE mapping) {
    View view(MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0));
    if (!view) {
        throwLastError("MapViewOfFile");
    }
    return view;
}

// All of a file with pictures.
class MappedFile {
public:
    explicit MappedFile(HANDLE file) {
        LARGE_INTEGER size{};
        if (!GetFileSizeEx(file, &size)) {
            throwLastError("GetFileSizeEx");
        }
        if (size.QuadPart == 0) {
            return;  // an editor that has made no pictures. Windows can't map such a file
        }
        const Handle mapping(CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr));
        if (!mapping) {
            throwLastError("CreateFileMapping");
        }
        view_ = mapForReading(mapping.get());
        bytes_ = {static_cast<const std::byte*>(view_.get()), static_cast<std::size_t>(size.QuadPart)};
    }

    [[nodiscard]] std::span<const std::byte> bytes() const noexcept { return bytes_; }

private:
    View view_;
    std::span<const std::byte> bytes_;
};

// The pictures of the recording, which only this process can't change, and room for new ones.
class EditorBlocks final : public BlockSource {
public:
    EditorBlocks(MappedFile recorded, const std::filesystem::path& folder)
        : recorded_(std::move(recorded)), own_(folder) {}
    std::span<std::byte> newBlock() override { return own_.newBlock(); }

    [[nodiscard]] std::span<const std::byte> recorded() const noexcept { return recorded_.bytes(); }
    [[nodiscard]] const FileBlocks& own() const noexcept { return own_; }

    // As PlaceOf for packEdited().
    [[nodiscard]] std::uint64_t placeOf(const std::byte* tile) const {
        const std::span<const std::byte> recorded = recorded_.bytes();
        const bool isRecorded = tile >= recorded.data() && tile < recorded.data() + recorded.size();
        return isRecorded ? static_cast<std::uint64_t>(tile - recorded.data()) : own_.placeOf(tile) | InEditedFile;
    }

private:
    MappedFile recorded_;
    FileBlocks own_;
};

template <typename Blocks>
const Blocks& blocksOf(const Clip& clip) {
    const auto* const blocks = dynamic_cast<const Blocks*>(&clip.store->blocks());
    if (!blocks) {
        throw std::invalid_argument("The pictures of the recording aren't in such a file");
    }
    return *blocks;
}

// The memory starts with how many bytes of it are used, because Windows only tells whole pages.
Handle makeList(std::span<const std::byte> list) {
    const std::uint64_t used = list.size();
    const std::uint64_t size = sizeof used + used;
    const Handle memory(CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE,
                                           static_cast<DWORD>(size >> 32), static_cast<DWORD>(size & 0xFFFFFFFF),
                                           nullptr));
    if (!memory) {
        throwLastError("CreateFileMapping");
    }
    const std::unique_ptr<void, Unmapper> view(MapViewOfFile(memory.get(), FILE_MAP_WRITE, 0, 0, 0));
    if (!view) {
        throwLastError("MapViewOfFile");
    }
    auto* const bytes = static_cast<std::byte*>(view.get());
    std::memcpy(bytes, &used, sizeof used);
    std::memcpy(bytes + sizeof used, list.data(), list.size());
    return copyForReading(memory.get(), FILE_MAP_READ);
}

std::span<const std::byte> readList(const void* view) {
    MEMORY_BASIC_INFORMATION memory{};
    if (VirtualQuery(view, &memory, sizeof memory) == 0) {
        throwLastError("VirtualQuery");
    }
    std::uint64_t used = 0;
    if (memory.RegionSize < sizeof used) {
        throw ListError("The list is too short");
    }
    std::memcpy(&used, view, sizeof used);
    if (used > memory.RegionSize - sizeof used) {
        throw ListError("The list says it is longer than it is");
    }
    return {static_cast<const std::byte*>(view) + sizeof used, static_cast<std::size_t>(used)};
}

// Which handles a new process inherits.
class HandleList {
public:
    explicit HandleList(std::span<HANDLE> handles) {
        SIZE_T size = 0;
        InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
        memory_.resize(size);
        if (!InitializeProcThreadAttributeList(get(), 1, 0, &size)) {
            throwLastError("InitializeProcThreadAttributeList");
        }
        if (!UpdateProcThreadAttribute(get(), 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, handles.data(),
                                       handles.size_bytes(), nullptr, nullptr)) {
            const DWORD error = GetLastError();
            DeleteProcThreadAttributeList(get());
            SetLastError(error);
            throwLastError("UpdateProcThreadAttribute");
        }
    }
    ~HandleList() { DeleteProcThreadAttributeList(get()); }
    HandleList(const HandleList&) = delete;
    HandleList& operator=(const HandleList&) = delete;

    [[nodiscard]] LPPROC_THREAD_ATTRIBUTE_LIST get() noexcept {
        return reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(memory_.data());
    }

private:
    std::vector<std::byte> memory_;
};

// As CommandLineToArgvW takes it apart again.
std::wstring quoted(const std::wstring& argument) {
    std::wstring result = L"\"";
    std::size_t slashes = 0;
    for (const wchar_t letter : argument) {
        if (letter == L'"') {
            result.append(slashes + 1, L'\\');  // those before it count double, and it needs one
        }
        slashes = letter == L'\\' ? slashes + 1 : 0;
        result += letter;
    }
    return result.append(slashes, L'\\') + L'"';
}

// Not to be inherited by any program that is started while the app keeps it.
Handle copyFrom(HANDLE process, std::uint64_t number, DWORD access) {
    HANDLE copy = nullptr;
    if (!DuplicateHandle(process, reinterpret_cast<HANDLE>(static_cast<std::uintptr_t>(number)), GetCurrentProcess(), &copy,
                         access, FALSE, 0)) {
        throwLastError("DuplicateHandle");
    }
    return Handle(copy);
}

}  // namespace

SharedRecording share(const Recording& recording) {
    const auto& files = blocksOf<FileBlocks>(recording.clip);
    const std::vector<std::byte> list =
        packRecording(recording, [&files](const std::byte* tile) { return files.placeOf(tile); });
    return {.pictures = files.shareForReading(), .list = makeList(list)};
}

std::uint64_t bytesOnDisk(const Clip& recorded, const SharedRecording* edited) noexcept {
    const auto* const file = dynamic_cast<const FileBlocks*>(&recorded.store->blocks());
    LARGE_INTEGER more{};
    if (!edited || !GetFileSizeEx(edited->pictures.get(), &more)) {
        more.QuadPart = 0;
    }
    return (file ? file->size() : 0) + static_cast<std::uint64_t>(more.QuadPart);
}

Recording openShared(HANDLE pictures, HANDLE list, const std::filesystem::path& folder) {
    MappedFile file(pictures);
    const std::span<const std::byte> bytes = file.bytes();
    const View listView = mapForReading(list);
    return unpackRecording(readList(listView.get()), bytes, std::make_unique<EditorBlocks>(std::move(file), folder));
}

SharedRecording shareEdited(const Clip& recorded, const Clip& edited, std::uint64_t gifBytes) {
    const auto& blocks = blocksOf<EditorBlocks>(recorded);
    const std::vector<std::byte> list =
        packEdited(recorded, edited, gifBytes, [&blocks](const std::byte* tile) { return blocks.placeOf(tile); });
    return {.pictures = blocks.own().shareForReading(), .list = makeList(list)};
}

std::optional<SharedRecording> takeFrom(HANDLE editor, const link::Message::Edited& edited) {
    if (edited.pictures == 0 || edited.list == 0) {
        return std::nullopt;
    }
    return SharedRecording{.pictures = copyFrom(editor, edited.pictures, GENERIC_READ),
                           .list = copyFrom(editor, edited.list, FILE_MAP_READ)};
}

void openEdited(Recording& recording, HANDLE pictures, HANDLE list) {
    const MappedFile file(pictures);
    const View listView = mapForReading(list);
    unpackEdited(recording, readList(listView.get()), blocksOf<EditorBlocks>(recording.clip).recorded(), file.bytes());
}

std::wstring commandLine(const std::vector<std::wstring>& command) {
    std::wstring line;
    for (const std::wstring& each : command) {
        line += (line.empty() ? L"" : L" ") + quoted(each);
    }
    return line;
}

Handle startWith(const SharedRecording& recording, const SharedRecording* edited, const std::filesystem::path& program,
                 const std::vector<std::wstring>& arguments) {
    std::vector<std::wstring> all{program.wstring()};
    all.insert(all.end(), arguments.begin(), arguments.end());
    std::wstring command = commandLine(all);
    std::vector<HANDLE> handles = {recording.pictures.get(), recording.list.get()};
    SharedRecording copy;  // of what the app keeps, because only these can be inherited
    if (edited) {
        copy = {.pictures = copyForReading(edited->pictures.get(), GENERIC_READ),
                .list = copyForReading(edited->list.get(), FILE_MAP_READ)};
        handles.insert(handles.end(), {copy.pictures.get(), copy.list.get()});
    }
    for (const HANDLE handle : handles) {
        command += L' ' + std::to_wstring(numberOf(handle));
    }
    HandleList inherited(handles);
    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof startup;
    startup.lpAttributeList = inherited.get();
    PROCESS_INFORMATION started{};
    if (!CreateProcessW(program.c_str(), command.data(), nullptr, nullptr, TRUE, EXTENDED_STARTUPINFO_PRESENT, nullptr,
                        nullptr, &startup.StartupInfo, &started)) {
        throwLastError("CreateProcess");
    }
    const Handle thread(started.hThread);
    return Handle(started.hProcess);
}

Handle handleFrom(std::uint64_t number) noexcept {
    const auto value = static_cast<std::uintptr_t>(number);
    constexpr std::uintptr_t Largest = 0x7FFFFFFF;  // above are special ones, such as "this process"
    DWORD flags = 0;
    const HANDLE handle = reinterpret_cast<HANDLE>(value);
    return Handle(value != 0 && value <= Largest && GetHandleInformation(handle, &flags) ? handle : nullptr);
}

}  // namespace snip::recorder::editor

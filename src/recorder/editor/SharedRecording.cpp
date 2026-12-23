#include "recorder/editor/SharedRecording.h"

#include "recorder/RecordingFiles.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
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

// The pictures of the recording, which only this process can't change, and room for new ones.
class EditorBlocks final : public BlockSource {
public:
    EditorBlocks(View recorded, const std::filesystem::path& folder) : recorded_(std::move(recorded)), own_(folder) {}
    std::span<std::byte> newBlock() override { return own_.newBlock(); }

private:
    View recorded_;
    FileBlocks own_;
};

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

std::wstring numberOf(HANDLE handle) { return std::to_wstring(reinterpret_cast<std::uintptr_t>(handle)); }

}  // namespace

SharedRecording share(const Recording& recording) {
    const auto* const files = dynamic_cast<const FileBlocks*>(&recording.clip.store->blocks());
    if (!files) {
        throw std::invalid_argument("The pictures of the recording aren't in a file");
    }
    const std::vector<std::byte> list =
        packRecording(recording, [files](const std::byte* tile) { return files->placeOf(tile); });
    return {.pictures = files->shareForReading(), .list = makeList(list)};
}

Recording openShared(HANDLE pictures, HANDLE list, const std::filesystem::path& folder) {
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(pictures, &size)) {
        throwLastError("GetFileSizeEx");
    }
    const Handle mapping(CreateFileMappingW(pictures, nullptr, PAGE_READONLY, 0, 0, nullptr));
    if (!mapping) {
        throwLastError("CreateFileMapping");
    }
    View file = mapForReading(mapping.get());
    const std::span bytes(static_cast<const std::byte*>(file.get()), static_cast<std::size_t>(size.QuadPart));
    const View listView = mapForReading(list);
    return unpackRecording(readList(listView.get()), bytes, std::make_unique<EditorBlocks>(std::move(file), folder));
}

std::wstring commandLine(const std::vector<std::wstring>& command) {
    std::wstring line;
    for (const std::wstring& each : command) {
        line += (line.empty() ? L"" : L" ") + quoted(each);
    }
    return line;
}

Process startWith(const SharedRecording& recording, const std::filesystem::path& program,
                  const std::vector<std::wstring>& arguments) {
    std::vector<std::wstring> all{program.wstring()};
    all.insert(all.end(), arguments.begin(), arguments.end());
    std::wstring command = commandLine(all);
    std::array<HANDLE, 2> handles = {recording.pictures.get(), recording.list.get()};
    for (const HANDLE handle : handles) {
        command += L' ' + numberOf(handle);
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
    return {.handle = Handle(started.hProcess), .id = started.dwProcessId};
}

Handle handleFrom(const std::wstring& number) noexcept {
    const auto value = static_cast<std::uintptr_t>(std::wcstoull(number.c_str(), nullptr, 10));
    constexpr std::uintptr_t Largest = 0x7FFFFFFF;  // above are special ones, such as "this process"
    DWORD flags = 0;
    const HANDLE handle = reinterpret_cast<HANDLE>(value);
    return Handle(value != 0 && value <= Largest && GetHandleInformation(handle, &flags) ? handle : nullptr);
}

}  // namespace snip::recorder::editor

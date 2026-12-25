#pragma once

#include "win/Handle.h"

#include <windows.h>
#include <psapi.h>
#include <winternl.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// What this process holds on to, by Windows' own count.
namespace snip::test {

inline double privateMb() {
    PROCESS_MEMORY_COUNTERS_EX memory{};
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof memory);
    return static_cast<double>(memory.PrivateUsage) / (1024.0 * 1024.0);
}

// What is in use of the memory that C++ gives out, without what it has in reserve.
inline double heapMb() {
    HEAP_SUMMARY memory{};
    memory.cb = sizeof memory;
    HeapSummary(GetProcessHeap(), 0, &memory);
    return static_cast<double>(memory.cbAllocated) / (1024.0 * 1024.0);
}

// What this process still has open of the recordings it has made. All its handles together say little, because
// Windows opens and closes some for itself all the time.
struct OpenOfOurs {
    int files = 0;     // in the test's own folder
    int lists = 0;     // of the pictures that an editor has made, in memory that it has shared
    int programs = 0;  // that this process has started

    friend bool operator==(const OpenOfOurs&, const OpenOfOurs&) = default;
};

namespace details {

// Where it is now, whatever way its name was written when it was opened. Only a file has a place, and asking
// a pipe could take forever.
inline bool isIn(HANDLE file, std::wstring_view folder) {
    std::vector<wchar_t> path(32768);
    const DWORD length = GetFileType(file) == FILE_TYPE_DISK
                             ? GetFinalPathNameByHandleW(file, path.data(), static_cast<DWORD>(path.size()), FILE_NAME_OPENED | VOLUME_NAME_NONE)
                             : 0;
    const std::wstring_view place(path.data(), length < path.size() ? length : 0);
    return place.find(L"\\" + std::wstring(folder) + L"\\") != std::wstring_view::npos;
}

// The app can only read such a list. It begins with how many bytes follow, and takes no page more than that.
inline bool isList(HANDLE memory, ACCESS_MASK access) {
    if (access != FILE_MAP_READ) {
        return false;
    }
    const Owned<void*, UnmapViewOfFile> view(MapViewOfFile(memory, FILE_MAP_READ, 0, 0, 0));
    MEMORY_BASIC_INFORMATION about{};
    if (!view || VirtualQuery(view.get(), &about, sizeof about) == 0 || about.State != MEM_COMMIT) {
        return false;
    }
    constexpr std::uint64_t Page = 4096;
    std::uint64_t follow = 0;
    std::memcpy(&follow, view.get(), sizeof follow);
    return follow > 0 && follow < about.RegionSize && (follow + sizeof follow + Page - 1) / Page * Page == about.RegionSize;
}

}  // namespace details

// `folder` is the name of the test's own one. Nothing if Windows doesn't tell.
inline std::optional<OpenOfOurs> openOfOurs(std::wstring_view folder) {
    struct One {
        HANDLE handle;
        ULONG_PTR uses;
        ULONG_PTR pointers;
        ACCESS_MASK access;
        ULONG kind;
        ULONG attributes;
        ULONG unused;
    };
    struct Start {
        ULONG_PTR count;
        ULONG_PTR unused;
    };
    struct AboutProcess {
        LONG_PTR result;
        void* block;
        ULONG_PTR processors;
        LONG_PTR priority;
        ULONG_PTR number;
        ULONG_PTR startedBy;
    };
    constexpr auto HandlesOfAProcess = static_cast<PROCESSINFOCLASS>(51);
    constexpr auto NameOfAHandle = static_cast<OBJECT_INFORMATION_CLASS>(1);
    constexpr auto KindOfAHandle = static_cast<OBJECT_INFORMATION_CLASS>(2);
    const HMODULE windows = GetModuleHandleW(L"ntdll.dll");
    const auto askProcess = reinterpret_cast<decltype(&NtQueryInformationProcess)>(reinterpret_cast<void*>(GetProcAddress(windows, "NtQueryInformationProcess")));
    const auto askObject = reinterpret_cast<decltype(&NtQueryObject)>(reinterpret_cast<void*>(GetProcAddress(windows, "NtQueryObject")));
    std::vector<std::max_align_t> all(65536);
    if (!askProcess || !askObject || askProcess(GetCurrentProcess(), HandlesOfAProcess, all.data(), static_cast<ULONG>(all.size() * sizeof all[0]), nullptr) != 0) {
        return std::nullopt;
    }
    const auto* const start = reinterpret_cast<const Start*>(all.data());
    OpenOfOurs found;
    for (const One& each : std::span(reinterpret_cast<const One*>(start + 1), start->count)) {
        // Both answers begin with a text.
        const auto ask = [&](OBJECT_INFORMATION_CLASS what) -> std::optional<std::wstring> {
            std::vector<std::max_align_t> room(1024);
            if (askObject(each.handle, what, room.data(), static_cast<ULONG>(room.size() * sizeof room[0]), nullptr) != 0) {
                return std::nullopt;  // closed meanwhile
            }
            const auto* const text = reinterpret_cast<const UNICODE_STRING*>(room.data());
            return std::wstring(text->Buffer, text->Length / sizeof(wchar_t));
        };
        const auto kind = ask(KindOfAHandle);
        if (kind == L"File") {
            found.files += details::isIn(each.handle, folder) ? 1 : 0;
        } else if (kind == L"Section") {
            // What Windows shares with every program has a name, and can look like a list.
            found.lists += ask(NameOfAHandle) == L"" && details::isList(each.handle, each.access) ? 1 : 0;
        } else if (kind == L"Process") {
            AboutProcess about{};
            const bool isKnown = askProcess(each.handle, ProcessBasicInformation, &about, sizeof about, nullptr) == 0;
            found.programs += isKnown && about.startedBy == GetCurrentProcessId() ? 1 : 0;
        }
    }
    return found;
}

}  // namespace snip::test

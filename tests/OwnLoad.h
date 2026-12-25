#pragma once

#include <windows.h>
#include <psapi.h>
#include <winternl.h>

#include <algorithm>
#include <cstddef>
#include <initializer_list>
#include <span>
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

// Handles of these kinds, such as L"File". All of them together say little, because Windows' own threads and
// events come and go. -1 if Windows doesn't tell.
inline int openHandles(std::initializer_list<std::wstring_view> kinds) {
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
    constexpr auto HandlesOfAProcess = static_cast<PROCESSINFOCLASS>(51);
    constexpr auto KindOfAHandle = static_cast<OBJECT_INFORMATION_CLASS>(2);
    const HMODULE windows = GetModuleHandleW(L"ntdll.dll");
    const auto askProcess = reinterpret_cast<decltype(&NtQueryInformationProcess)>(reinterpret_cast<void*>(GetProcAddress(windows, "NtQueryInformationProcess")));
    const auto askObject = reinterpret_cast<decltype(&NtQueryObject)>(reinterpret_cast<void*>(GetProcAddress(windows, "NtQueryObject")));
    std::vector<std::max_align_t> all(65536);
    if (!askProcess || !askObject || askProcess(GetCurrentProcess(), HandlesOfAProcess, all.data(), static_cast<ULONG>(all.size() * sizeof all[0]), nullptr) != 0) {
        return -1;
    }
    const auto* const start = reinterpret_cast<const Start*>(all.data());
    const std::span handles(reinterpret_cast<const One*>(start + 1), start->count);
    return static_cast<int>(std::ranges::count_if(handles, [&](const One& each) {
        std::vector<std::max_align_t> room(256);
        if (askObject(each.handle, KindOfAHandle, room.data(), static_cast<ULONG>(room.size() * sizeof room[0]), nullptr) != 0) {
            return false;  // closed meanwhile
        }
        const auto* const name = reinterpret_cast<const UNICODE_STRING*>(room.data());
        return std::ranges::find(kinds, std::wstring_view(name->Buffer, name->Length / sizeof(wchar_t))) != kinds.end();
    }));
}

}  // namespace snip::test

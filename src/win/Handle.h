#pragma once

#include <windows.h>

#include <memory>
#include <system_error>
#include <type_traits>

namespace snip {

// Closes a Windows handle. Both null and INVALID_HANDLE_VALUE mean none, because Windows
// functions use either.
struct HandleCloser {
    void operator()(HANDLE handle) const noexcept {
        if (handle != INVALID_HANDLE_VALUE) {
            CloseHandle(handle);
        }
    }
};
using Handle = std::unique_ptr<std::remove_pointer_t<HANDLE>, HandleCloser>;

// The same for everything else that one function gives back: Owned<HMENU, DestroyMenu>.
template <auto Release>
struct ReleaseWith {
    template <typename T>
    void operator()(T* thing) const noexcept {
        (void)Release(thing);
    }
};
template <typename T, auto Release>
using Owned = std::unique_ptr<std::remove_pointer_t<T>, ReleaseWith<Release>>;

// Throws the reason why the last Windows function failed.
[[noreturn]] inline void throwLastError(const char* what) {
    const auto error = static_cast<int>(GetLastError());
    throw std::system_error(error, std::system_category(), what);
}

}  // namespace snip

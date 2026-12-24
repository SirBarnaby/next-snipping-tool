#pragma once

#include <windows.h>

#include <objbase.h>
#include <wrl/client.h>

#include <system_error>

namespace snip {

using Microsoft::WRL::ComPtr;

// Throws if a Windows call failed. `what` names the call, for the log.
inline void require(HRESULT result, const char* what) {
    if (FAILED(result)) {
        throw std::system_error(result, std::system_category(), what);
    }
}

// COM for many threads, on a thread of our own, for as long as this is there.
class ComHere {
public:
    ComHere() noexcept : worked_(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {}
    ~ComHere() {
        if (worked_) {
            CoUninitialize();
        }
    }
    ComHere(const ComHere&) = delete;
    ComHere& operator=(const ComHere&) = delete;

private:
    bool worked_;
};

}  // namespace snip

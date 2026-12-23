#pragma once

#include <windows.h>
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

}  // namespace snip

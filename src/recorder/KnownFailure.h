#pragma once

#include "core/Saving.h"

#include <exception>
#include <optional>
#include <system_error>

namespace snip::recorder {

// What a person can do something about. Nothing for any other failure, or without one.
[[nodiscard]] inline std::optional<SaveFailure> knownFailure(const std::exception_ptr& failure) {
    std::optional<SaveFailure> known;
    try {
        if (failure) {
            std::rethrow_exception(failure);
        }
    } catch (const std::system_error& error) {
        if (error.code() == std::errc::no_space_on_device) {
            known = SaveFailure::DiskFull;
        } else if (error.code() == std::errc::permission_denied) {
            known = SaveFailure::NoPermission;
        }
    } catch (...) {
        known.reset();
    }
    return known;
}

}  // namespace snip::recorder

#pragma once

#include <cstdarg>
#include <cstdio>
#include <optional>
#include <stdexcept>
#include <utility>

// What a journey says: a line for each check, on the console and in the file with its results.
namespace probe {

inline std::FILE* report = nullptr;
inline int failures = 0;

inline void say(const char* format, ...) {
    for (std::FILE* file : {stdout, report}) {
        if (file) {
            va_list arguments;
            va_start(arguments, format);
            std::vfprintf(file, format, arguments);
            va_end(arguments);
            std::fflush(file);
        }
    }
}
inline bool expect(bool passed, const char* what) {
    failures += passed ? 0 : 1;
    say("  %s  %s\n", passed ? "pass" : "FAIL", what);
    return passed;
}
struct Missing : std::runtime_error {
    using std::runtime_error::runtime_error;
};
template <typename Thing>
Thing needed(std::optional<Thing> thing, const char* what) {
    if (!thing) {
        throw Missing(what);
    }
    return *std::move(thing);
}

}  // namespace probe

#pragma once

#include <cstdio>

// Small test support: CHECK reports and counts, checkResult() is main's return value.
namespace snip::test {

inline int failures = 0;

inline void check(bool passed, const char* text, const char* file, int line) {
    if (!passed) {
        ++failures;
        std::fprintf(stderr, "%s(%d): failed: %s\n", file, line, text);
    }
}

template <typename Exception, typename Action>
bool throws(Action&& action) {
    try {
        action();
    } catch (const Exception&) {
        return true;
    }
    return false;
}

inline int checkResult() {
    if (failures == 0) {
        std::puts("all checks passed");
    }
    return failures == 0 ? 0 : 1;
}

}  // namespace snip::test

#define CHECK(condition) ::snip::test::check((condition), #condition, __FILE__, __LINE__)

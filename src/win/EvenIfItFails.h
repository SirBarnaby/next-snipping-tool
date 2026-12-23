#pragma once

namespace snip {

// For the last steps before something goes. Windows' controls throw when they can't do what they
// are asked for, and an exception that leaves a destructor ends the program at once, with
// everything that isn't saved yet.
template <typename Work>
void evenIfItFails(Work work) noexcept {
    try {
        work();
    } catch (...) {  // theirs aren't std::exceptions
        // Nothing is left to be done about it, and what comes next still has to happen.
    }
}

}  // namespace snip

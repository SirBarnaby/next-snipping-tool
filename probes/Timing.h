#pragma once

#include <windows.h>

#include <psapi.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

// Clock and statistics shared by the probes.
namespace probe {

inline std::int64_t ticks() {
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return now.QuadPart;
}

inline double toMs(std::int64_t tickCount) {
    static const double perMs = [] {
        LARGE_INTEGER frequency;
        QueryPerformanceFrequency(&frequency);
        return static_cast<double>(frequency.QuadPart) / 1000.0;
    }();
    return static_cast<double>(tickCount) / perMs;
}

// What only this program uses.
inline double privateMb() {
    PROCESS_MEMORY_COUNTERS_EX counters{};
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof counters);
    return static_cast<double>(counters.PrivateUsage) / (1024.0 * 1024.0);
}

class Samples {
public:
    explicit Samples(const char* name) : name_(name) {}

    void add(double ms) { values_.push_back(ms); }
    [[nodiscard]] bool empty() const { return values_.empty(); }

    // Nearest-rank percentile, so every number printed is one that was measured.
    [[nodiscard]] double percentile(double p) const {
        auto sorted = values_;
        std::ranges::sort(sorted);
        const auto rank = static_cast<std::size_t>(std::ceil(p / 100.0 * static_cast<double>(sorted.size())));
        return sorted[std::clamp<std::size_t>(rank, 1, sorted.size()) - 1];
    }

    void print() const {
        if (values_.empty()) {
            std::printf("%-44s no samples\n", name_);
            return;
        }
        std::printf("%-44s n=%-4zu min %7.2f  p50 %7.2f  p95 %7.2f  p99 %7.2f  max %7.2f ms\n", name_,
                    values_.size(), percentile(0), percentile(50), percentile(95), percentile(99),
                    percentile(100));
    }

private:
    const char* name_;
    std::vector<double> values_;
};

}  // namespace probe

#include "core/KeptRecordings.h"

#include <algorithm>
#include <functional>
#include <utility>

namespace snip {

std::vector<SnipNumber> toLetGo(std::vector<KeptRecording> all, std::uint64_t freeBytes) {
    std::ranges::sort(all, std::greater{}, [](const KeptRecording& each) { return std::pair(each.moment, each.snip); });
    std::uint64_t left = freeBytes < LeastFree ? 0 : MostKept;
    std::vector<SnipNumber> gone;
    for (const KeptRecording& each : all) {
        if (gone.empty() && each.bytes <= left && left > 0) {
            left -= each.bytes;
        } else {
            gone.push_back(each.snip);  // and with it all that are older
        }
    }
    return gone;
}

}  // namespace snip

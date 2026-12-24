#include "Check.h"
#include "core/KeptRecordings.h"

#include <cstdint>
#include <vector>

using snip::LeastFree;
using snip::MostKept;
using snip::toLetGo;
using Numbers = std::vector<snip::SnipNumber>;

namespace {

constexpr std::uint64_t Plenty = LeastFree;

void keepsTheNewest() {
    CHECK(toLetGo({}, Plenty).empty());
    CHECK(toLetGo({{.snip = 1, .moment = 10, .bytes = MostKept}}, Plenty).empty());
    CHECK(toLetGo({{.snip = 1, .moment = 10, .bytes = MostKept + 1}}, Plenty) == Numbers{1});

    // In whatever order they come. The number decides between two of the same moment.
    const std::uint64_t third = MostKept / 3;
    CHECK((toLetGo({{1, 10, third}, {4, 40, third}, {2, 20, third}, {3, 20, third}, {5, 5, 0}}, Plenty) == Numbers{1, 5}));
    CHECK((toLetGo({{1, 10, 1}, {2, 20, MostKept}, {3, 30, 1}}, Plenty) == Numbers{2, 1}));  // no gap between those that stay
}

void letsAllGoOnAFullDisk() {
    CHECK((toLetGo({{1, 10, 1}, {2, 20, 0}}, LeastFree - 1) == Numbers{2, 1}));
    CHECK(toLetGo({{1, 10, 1}, {2, 20, 0}}, LeastFree).empty());
}

}  // namespace

int main() {
    keepsTheNewest();
    letsAllGoOnAFullDisk();
    return snip::test::checkResult();
}

#include "Check.h"
#include "settings/PageRows.h"

#include <algorithm>
#include <set>
#include <string>

using namespace snip;
using Kind = PageRow::Kind;

namespace {

void hasEachSettingOnce() {
    for (const SettingSwitch& each : settingSwitches()) {
        int found = 0;
        for (std::size_t i = 0; i < SettingsPages; ++i) {
            const auto page = static_cast<SettingsPage>(i);
            const auto count = std::ranges::count(rowsOf(page), each.value, &PageRow::value);
            found += static_cast<int>(count);
            CHECK(count == 0 || page == each.page);  // or "Reset this page" would miss it
        }
        if (found != 1) {
            std::fprintf(stderr, "%ls is there %d times\n", each.name, found);
        }
        CHECK(found == 1);
    }
    int looks = 0;
    int rates = 0;
    int borders = 0;
    for (std::size_t i = 0; i < SettingsPages; ++i) {
        const auto rows = rowsOf(static_cast<SettingsPage>(i));
        looks += static_cast<int>(std::ranges::count(rows, Kind::Look, &PageRow::kind));
        rates += static_cast<int>(std::ranges::count(rows, Kind::GifRate, &PageRow::kind) + std::ranges::count(rows, Kind::GifUpdateRate, &PageRow::kind));
        borders += static_cast<int>(std::ranges::count(rows, Kind::PinBorder, &PageRow::kind) + std::ranges::count(rows, Kind::PinBorderColor, &PageRow::kind));
    }
    CHECK(looks == 1 && rates == 2 && borders == 2);
}

void readsWell() {
    std::set<std::wstring_view> titles;
    for (std::size_t i = 0; i < SettingsPages; ++i) {
        const auto page = static_cast<SettingsPage>(i);
        titles.insert(text(titleOf(page)));
        std::set<std::wstring_view> labels;
        for (const PageRow& row : rowsOf(page)) {
            if (row.kind == Kind::Switch) {
                CHECK(labels.insert(text(row.label)).second);  // no two on a page read the same
                CHECK(!row.help || text(*row.help) != text(row.label));
            }
        }
        CHECK(!rowsOf(page).empty() && rowsOf(page).back().kind != Kind::Heading);
    }
    CHECK(titles.size() == SettingsPages);
}

}  // namespace

int main() {
    hasEachSettingOnce();
    readsWell();
    return snip::test::checkResult();
}

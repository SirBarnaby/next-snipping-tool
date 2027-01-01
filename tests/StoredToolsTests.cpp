// What the window for drawing on a snip remembers of its tools for the next one.

#include "Check.h"
#include "draw/StoredTools.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>

using namespace snip;
using namespace snip::draw;

namespace {

using Values = std::map<std::wstring, std::uint32_t>;

DrawModel fresh() {
    return DrawModel({.width = 400, .height = 300}, false, {.measured = [](marks::Mark mark) { return mark; }, .chance = [] { return std::uint64_t{1}; }});
}

void load(DrawModel& model, const Values& values) {
    loadTools(model, [&](const wchar_t* name) -> std::optional<std::uint32_t> {
        const auto found = values.find(name);
        return found == values.end() ? std::nullopt : std::optional(found->second);
    });
}

Values saved(const DrawModel& model) {
    Values values;
    saveTools(model, [&](const wchar_t* name, std::uint32_t value) { CHECK(values.emplace(name, value).second); });
    return values;
}

void startsWithThePen() {
    DrawModel model = fresh();
    const marks::Style box = model.hand().style(marks::Tool::Box);
    load(model, {});
    CHECK(model.tool() == Tool::Pen && model.hand().style(marks::Tool::Box) == box);
}

void keepsHowEachToolLooks() {
    DrawModel model = fresh();
    model.choose(Tool::Box);
    model.set(Setting::Color, 0x123456);
    model.set(Setting::Thickness, 7);
    model.set(Setting::Corner, 11);
    model.set(Setting::Opacity, 60);
    model.set(Setting::Ground, 0xABCDEF);
    model.choose(Tool::Words);
    model.set(Setting::TextSize, 48);
    model.choose(Tool::Arrow);
    model.choose(Tool::Blur);  // has no color, so the next snip doesn't begin with it
    const Values values = saved(model);

    DrawModel next = fresh();
    load(next, values);
    CHECK(next.tool() == Tool::Arrow);
    for (const marks::Tool tool : {marks::Tool::Pen, marks::Tool::Highlighter, marks::Tool::Box, marks::Tool::Words, marks::Tool::Arrow, marks::Tool::Step}) {
        CHECK(next.hand().style(tool) == model.hand().style(tool));
    }
    CHECK(next.hand().style(marks::Tool::Box).fill == 0xABCDEFu && next.hand().style(marks::Tool::Words).width == 48);
    CHECK(saved(next) == values);
}

void readsNoNonsense() {
    DrawModel model = fresh();
    const Values usual = saved(model);
    Values wrong;
    for (const auto& [name, value] : usual) {
        wrong[name] = 0xFFFFFFFE;
    }
    load(model, wrong);
    CHECK(saved(model) == usual && model.tool() == Tool::Pen);
    load(model, {{L"BoxWidth", 0}, {L"LastTool", 0}, {L"TextWidth", 1}});
    CHECK(saved(model) == usual);
}

}  // namespace

int main() {
    startsWithThePen();
    keepsHowEachToolLooks();
    readsNoNonsense();
    return snip::test::checkResult();
}

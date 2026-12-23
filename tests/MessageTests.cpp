#include "Check.h"
#include "link/Message.h"

#include <string>

using namespace snip::link;
using What = Message::What;

namespace {

void comesOutAsItWentIn() {
    const Message all{.what = What::GifNotSaved,
                      .recording = 0xFFFFFFFFFFull,
                      .why = snip::SaveFailure::NetworkGone,
                      .file = std::wstring(L"D:\\Client work\\") + wchar_t{0x00D5} + L" 1.gif"};
    CHECK(unpack(pack(all)) == all);
    CHECK(unpack(pack({})) == Message{});
    const Message longest{.what = What::SaveGif, .file = std::wstring(32000, L'x')};
    CHECK(unpack(pack(longest)) == longest);
}

void refusesWhatIsNotOurs() {
    CHECK(!unpack({}));
    const auto good = pack({.what = What::SaveGif, .recording = 1, .file = L"a.gif"});
    for (std::size_t size = 0; size < good.size(); ++size) {
        CHECK(!unpack(std::span(good).first(size)));  // cut off anywhere
    }
    auto longer = good;
    longer.push_back({});
    CHECK(!unpack(longer));
    for (const std::size_t place : {0, 4, 16, 20}) {  // version, what, why and length
        auto wrong = good;
        wrong[place] = std::byte{0xEE};
        CHECK(!unpack(wrong));
    }
}

}  // namespace

int main() {
    comesOutAsItWentIn();
    refusesWhatIsNotOurs();
    return snip::test::checkResult();
}

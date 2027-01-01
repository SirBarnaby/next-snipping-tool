#include "Check.h"
#include "link/Message.h"

#include <string>

using namespace snip::link;
using What = Message::What;

namespace {

void comesOutAsItWentIn() {
    const Message all{.what = What::GifNotSaved,
                      .recording = 0xFFFFFFFFFFull,
                      .why = snip::SaveFailure::FileInUse,
                      .file = L"C:\\Own\\finished.gif",
                      .saved = {.place = std::wstring(L"D:\\Client work\\") + wchar_t{0x00D5} + L" 1.gif",
                                .stamp = 0x01DC730000000001ull}};
    CHECK(unpack(pack(all)) == all);
    CHECK(unpack(pack({})) == Message{});
    const Message drawn{.what = What::SaveGif, .recording = 7, .isSnip = true, .file = L"a.png"};
    CHECK(unpack(pack(drawn)) == drawn);
    const Message chosen{.what = What::SaveGif, .recording = 7, .isSnip = true, .target = L"D:\\Work\\b.png", .file = L"a.png", .saved = {.place = L"D:\\a.png", .stamp = 5}};
    CHECK(unpack(pack(chosen)) == chosen);
    const Message edited{.what = What::SaveGif, .recording = 7, .hides = true, .file = L"a.gif", .edited = {.pictures = 0x1234, .list = 0x5678}};
    CHECK(unpack(pack(edited)) == edited);
    const Message part{.what = What::SaveGif, .recording = 7, .isPart = true, .file = L"a.gif"};
    CHECK(unpack(pack(part)) == part);
    const Message lost{.what = What::GifNotSaved, .recording = 7, .isCopy = true, .isLost = true};
    CHECK(unpack(pack(lost)) == lost);
    for (const What what : {What::UseFolder, What::ShowEditor, What::EndEditor, What::PinSnip, What::SnipPinned, What::SnipNotPinned, What::RenewCopy, What::TakeSnip, What::OpenPicture, What::OpenGif,
                            What::SnipTaken, What::NoSnipTaken}) {
        const Message toEditor{.what = what, .recording = 42};
        CHECK(unpack(pack(toEditor)) == toEditor);
    }
    const Message onlyPlace{.what = What::GifSaved, .saved = {.place = L"D:\\a.gif", .stamp = 5}};
    CHECK(unpack(pack(onlyPlace)) == onlyPlace);
    const Message longest{.what = What::SaveGif, .file = std::wstring(32000, L'x'), .saved = {.place = std::wstring(32000, L'y')}};
    CHECK(unpack(pack(longest)) == longest);
}

void refusesWhatIsNotOurs() {
    CHECK(!unpack({}));
    const auto good = pack({.what = What::SaveGif, .recording = 1, .file = L"a.gif", .saved = {.place = L"b.gif"}});
    for (std::size_t size = 0; size < good.size(); ++size) {
        CHECK(!unpack(std::span(good).first(size)));  // cut off anywhere
    }
    auto longer = good;
    longer.push_back({});
    CHECK(!unpack(longer));
    auto unknown = good;
    unknown[4] = static_cast<std::byte>(static_cast<std::uint32_t>(Message::LastWhat) + 1);
    CHECK(!unpack(unknown));
    for (const unsigned place : {0U, 4U, 40U, 44U, 48U, 52U, 53U, 54U, 55U, 56U, 57U, 58U, 59U, 60U, 63U}) {  // version, what, why, the three lengths, and yes or no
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

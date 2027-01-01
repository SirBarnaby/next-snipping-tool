#include "Check.h"
#include "core/FileNames.h"
#include "core/RecentSnips.h"
#include "core/WaitingNote.h"

#include <algorithm>
#include <string>
#include <vector>

using namespace snip;

namespace {

void namesKeepTheirOrder() {
    FileNames names;
    const WallTime time{2026, 12, 22, 21, 15, 29};
    std::vector<std::wstring> all;
    for (int i = 0; i < 20; ++i) {
        all.push_back(names.next(FileKind::Snip, time));
    }
    CHECK(all[0] == L"Screenshot 2026-12-22 211529");
    CHECK(all[1] == L"Screenshot 2026-12-22 211529_2" && all[19] == L"Screenshot 2026-12-22 211529_20");
    CHECK(names.next(FileKind::Gif, time) == L"Recording 2026-12-22 211529");
    CHECK(names.next(FileKind::Snip, {2026, 1, 2, 3, 4, 5}) == L"Screenshot 2026-01-02 030405");

    CHECK(nextName(L"Screenshot 2026-12-22 211529") == L"Screenshot 2026-12-22 211529_2");
    CHECK(nextName(L"Screenshot 2026-12-22 211529_9") == L"Screenshot 2026-12-22 211529_10");
    CHECK(nextName(L"my_file") == L"my_file_2");
    CHECK(nextName(L"a_") == L"a__2" && nextName(L"a_007") == L"a_007_2" && nextName(L"") == L"_2");
    CHECK(nextName(L"a_99999999999999999999") == L"a_99999999999999999999_2");
}

void knowsTheFolderOfAFile() {
    CHECK(folderOf(L"D:\\Client work\\a.png") == L"D:\\Client work" && folderOf(L"D:\\a.png") == L"D:\\");
    CHECK(folderOf(L"\\\\server\\share\\a.png") == L"\\\\server\\share" && folderOf(L"a.png").empty());
}

void knowsTheEndingOfAFile() {
    CHECK(endingOf(L"D:\\a.b\\one.two.PNG") == L".PNG" && stemOf(L"D:\\a.b\\one.two.PNG") == L"one.two");
    CHECK(endingOf(L"D:\\a.b\\one").empty() && stemOf(L"D:\\a.b\\one") == L"one" && endingOf(L"").empty() && stemOf(L"one.gif") == L"one");
    CHECK(formatOf(L"D:\\one.PNG") == PictureFormat::Png && formatOf(L"one.jpeg") == PictureFormat::Jpg && formatOf(L"one.Jpg") == PictureFormat::Jpg);
    CHECK(isVideo(L"D:\\one.Mp4") && !isVideo(L"D:\\one.mp4\\two.gif") && !formatOf(L"one.mp4"));
    CHECK(formatOf(L"one.gif") == PictureFormat::Gif && !formatOf(L"one.png.waiting") && !formatOf(L"png") && !formatOf(L"D:\\one.gif\\two"));
}

void notesComeBack() {
    const WaitingNote note{.folder = {.path = std::wstring(L"D:\\") + wchar_t{0x00D5} + L"ue", .name = L"R&D"},
                           .stem = L"Screenshot 2026-12-22 211529_2",
                           .fileTime = 134'000'000'000'000'000ull,
                           .recording = 7};
    const auto back = readNote(write(note));
    CHECK(back == note && back->folder.name == note.folder.name);
    WaitingNote asJpg = note;
    asJpg.ending = L".jpg";
    CHECK(readNote(write(asJpg)) == asJpg);
    CHECK(write(note).starts_with(L"to be saved, 2\n"));  // an earlier version of the app knows only these
    for (const std::wstring& whole : {write(note), write(asJpg)}) {
        for (std::size_t length = 0; length < whole.size(); ++length) {
            CHECK(!readNote(whole.substr(0, length)));  // cut off anywhere
        }
        CHECK(!readNote(whole + L"\nmore"));
    }
    CHECK(!readNote(std::wstring(200, L'\0')));
}

void theRecentOnesComeBack() {
    const std::vector<RecentSnip> all{{.taken = 134'000'000'000'000'000ull,
                                       .stem = L"Screenshot 2026-12-22 211529_2",
                                       .ownFile = L"Screenshot 2026-12-22 211529_2.png",
                                       .versions = {L"Screenshot 2026-12-22 211529_2.png", L"Screenshot 2026-12-22 211529_3.png"},
                                       .place = {-1920, -40, -1000, 300}},
                                      {.recording = 7,
                                       .taken = 5,
                                       .stem = L"Recording 2026-12-22 211529",
                                       .saved = {.place = std::wstring(L"D:\\") + wchar_t{0x00D5} + L"ue\\a.gif", .stamp = 9},
                                       .place = {0, 0, 10, 10}}};
    CHECK(readRecent(write(all)) == all && readRecent(write(std::vector<RecentSnip>{})).empty());
    const std::wstring whole = write(all);
    for (std::size_t length = 0; length < whole.size(); ++length) {
        CHECK(readRecent(whole.substr(0, length)).empty());  // cut off anywhere
    }
    // Only the names of our own copies are kept, and nobody can lead us out of our own folder.
    auto elsewhere = all;
    elsewhere[0].ownFile = L"C:\\Users\\me\\a.png";
    CHECK(readRecent(write(elsewhere))[0].ownFile == L"a.png");
    elsewhere[0].versions = {L"C:\\Users\\me\\a.png", L"b.png"};
    CHECK((readRecent(write(elsewhere))[0].versions == std::vector<std::wstring>{L"a.png", L"b.png"}));
    std::wstring changed = whole;
    changed.replace(changed.find(L"211529_2.png"), 12, L"..\\..\\a.png");
    CHECK(readRecent(changed).size() == 1);
    CHECK(readRecent(L"").empty() && readRecent(std::wstring(200, L'\0')).empty() && readRecent(L"recent snips, 2\n\n\n\n\n\n\n\n\n\n\n\nend").empty());

    CHECK(recentWords(false, false, L"9:15 PM") == L"9:15 PM" && recentWords(true, false, L"9:15 PM") == L"GIF, 9:15 PM");
    CHECK(recentWords(false, true, L"9:15 PM") == L"Yesterday, 9:15 PM" && recentWords(true, true, L"9:15 PM") == L"GIF, yesterday, 9:15 PM");
}

}  // namespace

int main() {
    namesKeepTheirOrder();
    knowsTheFolderOfAFile();
    knowsTheEndingOfAFile();
    notesComeBack();
    theRecentOnesComeBack();
    return snip::test::checkResult();
}

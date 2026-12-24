// A series of snips into a folder, and everything that can come between: leaving it with a click on
// the preview, a folder that somebody moves away in the middle, and a program that crashes meanwhile.
// With real keys, a real mouse and the real program on a real screen.
//
//   SeriesJourney <folder> <Snipping.exe>
//
// It presses keys, moves the mouse and uses the clipboard, so it runs only in Windows Sandbox or on a
// machine of GitHub's that is thrown away afterwards. Anywhere else it refuses to start.
//
// What it leaves in the folder stands in Journey.h.

#include "Journey.h"

#include "files/Png.h"
#include "win/Handle.h"

#include <string>
#include <vector>

using namespace probe;

namespace {

// Each a little further to the right and larger than the one before, so that none can be taken for
// another. The preview lies elsewhere.
Rect nextArea() {
    static int number = 0;
    const int i = number++;
    return {200 + 20 * i, 200 + 9 * i, 420 + 23 * i, 340 + 11 * i};
}
std::vector<Rect> takeSome(const Journey& journey, int count) {
    std::vector<Rect> areas;
    for (int i = 0; i < count; ++i) {
        areas.push_back(nextArea());
        journey.take(areas.back(), 100);
    }
    return areas;
}

// As from the menu of File Explorer.
void saveInto(const Journey& journey, const fs::path& folder) {
    journey.start(std::wstring(snip::FolderWord) + L" \"" + folder.wstring() + L"\"");
    sleepFor(1000);
}

std::wstring wordsOnTheCard(const Journey& journey) {
    std::wstring words;
    for (const Reader::Part& line : journey.reader.all(seenWindow(L"SnippingPreview"), UIA_TextControlTypeId)) {
        words += (words.empty() ? L"" : L" / ") + line.name;
    }
    return words;
}
bool expectCard(const Journey& journey, const std::wstring& wanted, const char* what, int longestMs = 8000) {
    std::wstring words;
    const bool isThere = waitUntil([&] { return (words = wordsOnTheCard(journey)) == wanted; }, longestMs);
    if (!isThere) {
        say("        the card says \"%ls\"\n", words.c_str());
    }
    return expect(isThere, what);
}
void clickOnTheCard(const Journey& journey, const wchar_t* button) {
    journey.click(journey.window(L"SnippingPreview", "the preview isn't there"), button);
}

// The newest files in a folder are these snips, in this order.
bool endsWith(const Journey& journey, const fs::path& folder, const std::vector<Rect>& areas) {
    const auto files = journey.filesIn(folder);
    if (files.size() < areas.size()) {
        return false;
    }
    bool isRight = true;
    for (std::size_t i = 0; i < areas.size(); ++i) {
        const auto picture = journey.pictureIn(files[files.size() - areas.size() + i]);
        isRight = picture && isCutFrom(*picture, areas[i]) && isRight;
    }
    return isRight;
}

void keepPicture(const Journey& journey, const std::wstring& name) {
    static int number = 0;
    (void)snip::files::writeNew((journey.results / (std::to_wstring(++number) + L" " + name + L".png")).wstring(), snip::files::toPng(pictureOfTheScreen()));
}

// The paper is always on top, so it would lie over a window of Windows'. It is away as long as this lives.
class WithoutPaper {
public:
    WithoutPaper() { ShowWindow(paper_, SW_HIDE); }
    ~WithoutPaper() {
        ShowWindow(paper_, SW_SHOWNA);
        sleepFor(500);
    }
    WithoutPaper(const WithoutPaper&) = delete;
    WithoutPaper& operator=(const WithoutPaper&) = delete;

private:
    HWND paper_ = FindWindowW(L"ProbePaper", nullptr);
};

// In Windows' own window for that. Other programs may have a window of the same kind open.
void chooseThere(const Journey& journey, const fs::path& folder) {
    const WithoutPaper withoutPaper;
    DWORD ours = 0;
    GetWindowThreadProcessId(Link::find(Role::App), &ours);
    HWND window = nullptr;
    HWND button = nullptr;
    const bool isOpen = waitUntil([&] {
        for (HWND next = nullptr; (next = FindWindowExW(nullptr, next, L"#32770", nullptr)) != nullptr;) {
            DWORD process = 0;
            GetWindowThreadProcessId(next, &process);
            if (process == ours && IsWindowVisible(next) && (button = GetDlgItem(next, IDOK)) != nullptr) {
                window = next;
                return true;
            }
        }
        return false;
    }, 15000);
    if (!isOpen) {
        throw Missing("the window for choosing a folder doesn't open");
    }
    sleepFor(1500);
    write(folder.wstring());  // the keyboard is there already
    sleepFor(1000);
    keepPicture(journey, L"a folder is written");
    // With the Enter key it often only opens the folder, or stays as it is when that is open already.
    clickAt(middleOf(placeOf(button)));
    if (!waitUntil([&] { return !IsWindow(window) || !IsWindowVisible(window); }, 10000)) {
        keepPicture(journey, L"it doesn't take the folder");
        tap(VK_ESCAPE, 3);
        throw Missing("the window for choosing a folder doesn't take it");
    }
}

// Windows says no as long as anyone has a file in there open.
void moveFolder(const fs::path& from, const fs::path& to) {
    std::error_code error;
    if (!waitUntil([&] { fs::rename(from, to, error); return !error; })) {
        throw Missing("the folder can't be moved");
    }
}

void leavesWithAClick(const Journey& journey) {
    saveInto(journey, journey.saved);
    (void)takeSome(journey, 3);
    expectCard(journey, L"3 saved to Client work", "three snips are saved, and the card says so");
    clickOnTheCard(journey, L"Stop saving");
    expectCard(journey, L"Saving stopped", "Stop saving stops it");
    clickOnTheCard(journey, L"Undo");
    sleepFor(500);
    (void)takeSome(journey, 1);
    expect(journey.waitForFiles(4, journey.saved) == 4, "Undo turns it back on");

    clickOnTheCard(journey, L"Stop saving");
    expectCard(journey, L"Saving stopped", "it can be stopped again");
    const auto after = takeSome(journey, 3);
    expectCard(journey, L"Copied. Saving is off.", "the card of a snip after that says that saving is off");
    sleepFor(1500);
    expect(journey.filesIn(journey.saved).size() == 4, "and none of them is in the folder");
    clickOnTheCard(journey, L"Save these 3 too");
    expect(journey.waitForFiles(7, journey.saved) == 7, "until Save these 3 too");
    expect(endsWith(journey, journey.saved, after), "which are exactly those three, in order");

    const auto last = takeSome(journey, 1);
    expectCard(journey, L"Copied", "saving stays off after that");
    sleepFor(1500);
    expect(journey.filesIn(journey.saved).size() == 7, "and the next one is in no folder");
    clickOnTheCard(journey, L"Save to Client work");
    expect(journey.waitForFiles(8, journey.saved) == 8 && endsWith(journey, journey.saved, last), "Save puts that one there");
    expectCard(journey, L"Saved to Client work", "and the card says so");
    clickOnTheCard(journey, L"Move");
    chooseThere(journey, journey.elsewhere);
    expect(journey.waitForFiles(1, journey.elsewhere) == 1 && endsWith(journey, journey.elsewhere, last), "Move takes it to another folder");
    expect(journey.filesIn(journey.saved).size() == 7, "and out of the one before");
    expectCard(journey, L"Saved to Elsewhere", "and the card says where it is now");
}

void losesItsFolder(const Journey& journey) {
    const fs::path away = journey.results / L"Moved away";
    const auto before = journey.filesIn(journey.saved).size();
    saveInto(journey, journey.saved);
    (void)takeSome(journey, 2);
    expect(journey.waitForFiles(before + 2, journey.saved) == before + 2, "two are saved");
    moveFolder(journey.saved, away);
    const auto waiting = takeSome(journey, 3);
    expectCard(journey, L"Couldn't save to Client work. / The folder was moved or deleted. / 3 not saved yet",
               "the folder is gone, and the card says so");
    const auto pasted = pictureOnTheClipboard();
    expect(pasted && isCutFrom(*pasted, waiting.back()), "the last one is on the clipboard all the same");
    clickOnTheCard(journey, L"Close");
    expect(waitUntil([] { return seenWindow(L"SnippingPreview") == nullptr; }), "the card can be closed");
    moveFolder(away, journey.saved);
    expect(journey.waitForFiles(before + 5, journey.saved, 30000) == before + 5, "once the folder is back, they go there by themselves");
    expect(endsWith(journey, journey.saved, waiting), "all three, in order");
    expectCard(journey, L"3 saved to Client work", "and the card says so");
}

void goesElsewhere(const Journey& journey) {
    const fs::path away = journey.results / L"Moved away";
    const auto before = journey.filesIn(journey.saved).size();
    const auto there = journey.filesIn(journey.elsewhere).size();
    saveInto(journey, journey.saved);
    moveFolder(journey.saved, away);
    auto areas = takeSome(journey, 2);
    expectCard(journey, L"Couldn't save to Client work. / The folder was moved or deleted. / 2 not saved yet", "the folder is gone again");
    clickOnTheCard(journey, L"Choose a folder");
    chooseThere(journey, journey.elsewhere);
    expect(journey.waitForFiles(there + 2, journey.elsewhere) == there + 2, "both go into the folder that is chosen on the card");
    areas.push_back(takeSome(journey, 1).front());
    expect(journey.waitForFiles(there + 3, journey.elsewhere) == there + 3, "and so does the next one");
    expect(endsWith(journey, journey.elsewhere, areas), "all three, in order");
    moveFolder(away, journey.saved);
    sleepFor(13000);  // longer than it takes to notice that a folder is back
    expect(journey.filesIn(journey.saved).size() == before && journey.filesIn(journey.elsewhere).size() == there + 3,
           "nothing is saved a second time when the first folder is back");
}

void crashesMeanwhile(const Journey& journey) {
    const fs::path away = journey.results / L"Moved away";
    const auto before = journey.filesIn(journey.saved).size();
    saveInto(journey, journey.saved);
    moveFolder(journey.saved, away);
    const auto waiting = takeSome(journey, 2);
    expectCard(journey, L"Couldn't save to Client work. / The folder was moved or deleted. / 2 not saved yet", "two have nowhere to go");
    DWORD process = 0;
    GetWindowThreadProcessId(Link::find(Role::App), &process);
    const snip::Handle program(OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, process));
    if (!program || !TerminateProcess(program.get(), 1) || WaitForSingleObject(program.get(), 5000) != WAIT_OBJECT_0) {
        throw Missing("the program can't be ended");
    }
    moveFolder(away, journey.saved);
    journey.start();
    expect(waitUntil([] { return Link::find(Role::App) != nullptr; }, 20000), "the program ends without a warning, and starts again");
    expect(journey.waitForFiles(before + 2, journey.saved, 30000) == before + 2 && endsWith(journey, journey.saved, waiting),
           "and both are saved now, in order");
    (void)takeSome(journey, 1);
    expect(journey.waitForFiles(before + 3, journey.saved) == before + 3, "the series goes on where it was");
}

// Only with the program whose windows are in pictures.
void saysWhyNot(const Journey& journey) {
    tapWith({VK_LWIN, VK_LSHIFT}, 'S');
    (void)journey.window(L"SnippingView", "the view doesn't come");
    glideTo({500, 500});
    sleepFor(1000);
    for (const auto& [code, name] : {std::pair<WORD, const wchar_t*>{WORD{'R'}, L"R"}, {WORD{'E'}, L"E"}, {WORD{'7'}, L"7"}}) {
        tap(code);
        sleepFor(700);
        keepPicture(journey, std::wstring(L"short line after ") + name);
        sleepFor(3500);
    }
    keepPicture(journey, L"without a short line");
    tap(VK_ESCAPE);
    sleepFor(500);
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc == 3 && std::wstring_view(argv[2]).find(L"InPictures") != std::wstring_view::npos) {
        return play(argc, argv, {{"Why a key did nothing", saysWhyNot}}, 0);
    }
    return play(argc, argv,
                {{"Leaving a series", leavesWithAClick},
                 {"The folder is moved away and comes back", losesItsFolder},
                 {"The folder is gone, and another is chosen", goesElsewhere},
                 {"The program crashes while snips wait", crashesMeanwhile}},
                15);
}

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

#include "win/Handle.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace probe;

#pragma warning(disable : 4505)
namespace {

// Each a little further to the right and larger than the one before, so that none can be taken for
// another. The preview lies elsewhere.
Rect nextArea() {
    static int number = 0;
    const int i = number++ % 40;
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

// Windows' own window for that. Other programs may have a window of the same kind open.
HWND windowForAFolder() {
    DWORD ours = 0;
    GetWindowThreadProcessId(Link::find(Role::App), &ours);
    for (HWND next = nullptr; (next = FindWindowExW(nullptr, next, L"#32770", nullptr)) != nullptr;) {
        DWORD process = 0;
        GetWindowThreadProcessId(next, &process);
        if (process == ours && IsWindowVisible(next) && GetDlgItem(next, IDOK)) {
            return next;
        }
    }
    return nullptr;
}

// The list of the person's folders comes first, if there are any. Its last line leads to Windows' own window.
void goPastTheList(const Journey& journey) {
    waitUntil([] { return windowForAFolder() || seenWindow(L"#32768"); }, 15000);
    if (!windowForAFolder() && seenWindow(L"#32768")) {
        clickAt(middleOf(lineIn(journey, L"Choose a folder").place));
    }
}

void chooseThere(const Journey& journey, const fs::path& folder) {
    goPastTheList(journey);
    const WithoutPaper withoutPaper;
    HWND window = nullptr;
    if (!waitUntil([&] { return (window = windowForAFolder()) != nullptr; }, 15000)) {
        throw Missing("the window for choosing a folder doesn't open");
    }
    sleepFor(1500);
    write(folder.wstring());  // the keyboard is there already
    sleepFor(1000);
    // With the Enter key it often only opens the folder, or stays as it is when that is open already.
    clickAt(middleOf(placeOf(GetDlgItem(window, IDOK))));
    if (!waitUntil([&] { return !IsWindow(window) || !IsWindowVisible(window); }, 10000)) {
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
    journey.saveInto(journey.saved);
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
    clickOnTheCard(journey, L"Move to another folder");
    chooseThere(journey, journey.elsewhere);
    expect(journey.waitForFiles(1, journey.elsewhere) == 1 && endsWith(journey, journey.elsewhere, last), "Move takes it to another folder");
    expect(journey.filesIn(journey.saved).size() == 7, "and out of the one before");
    expectCard(journey, L"Saved to Elsewhere", "and the card says where it is now");

    const auto another = takeSome(journey, 1);
    clickOnTheCard(journey, L"Save to another folder");
    const Rect line = lineIn(journey, L"Elsewhere").place;  // since it was chosen before
    const Rect list = placeOf(seenWindow(L"#32768"));
    const Rect card = placeOf(seenWindow(L"SnippingPreview"));
    say("        the list: %d, %d to %d, %d, and the card: %d, %d to %d, %d\n", list.left, list.top, list.right, list.bottom, card.left, card.top, card.right, card.bottom);
    clickAt(middleOf(line));
    expect(journey.waitForFiles(2, journey.elsewhere) == 2 && endsWith(journey, journey.elsewhere, another), "the folder beside Save opens the list, and puts one where it is told");
    expect(journey.filesIn(journey.saved).size() == 7, "and nowhere else");
}

void losesItsFolder(const Journey& journey) {
    const fs::path away = journey.results / L"Moved away";
    const auto before = journey.filesIn(journey.saved).size();
    journey.saveInto(journey.saved);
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
    journey.saveInto(journey.saved);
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
    journey.saveInto(journey.saved);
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

// Somebody updates or removes the program while its window for choosing a folder is open.
void endsUnderAWindow(const Journey& journey) {
    const auto before = journey.filesIn(journey.saved).size();
    journey.saveInto(journey.saved);
    (void)takeSome(journey, 1);
    expect(journey.waitForFiles(before + 1, journey.saved) == before + 1, "one more is saved");
    clickOnTheCard(journey, L"Move to another folder");
    goPastTheList(journey);
    if (!expect(waitUntil([] { return windowForAFolder() != nullptr; }, 15000), "the window for choosing a folder opens")) {
        return;
    }
    sleepFor(1500);
    journey.start(snip::EndWord);
    expect(waitUntil([] { return Link::find(Role::App) == nullptr; }, 10000), "setup can end the program all the same");
    expect(journey.filesIn(journey.saved).size() == before + 1, "and the snip stays where it was");
    sleepFor(1000);
    journey.start();
    expect(waitUntil([] { return Link::find(Role::App) != nullptr; }, 20000), "it starts again");
    sleepFor(1000);
}

// The same many times, from the moment the window opens until long after. Says where every thread is if it hangs.
void endsManyTimes(const Journey& journey) {
    journey.saveInto(journey.saved);
    const snip::Time began = snip::now();
    int stuck = 0;
    int rounds = 0;
    for (; snip::now() - began < std::chrono::minutes(25); ++rounds) {
        constexpr int Waits[] = {0, 60, 150, 400, 1500, 1500, 2500};
        const int wait = Waits[rounds % 7];
        char part[32]{};
        GetEnvironmentVariableA("PART", part, 32);
        if (const std::string_view words(part); words.ends_with('3') || words.ends_with('4')) {
            crashesMeanwhile(journey);
            journey.saveInto(journey.saved);
        }
        (void)takeSome(journey, 1);
        sleepFor(600);
        clickOnTheCard(journey, L"Move to another folder");
        goPastTheList(journey);
        if (!waitUntil([] { return windowForAFolder() != nullptr; }, 15000)) {
            throw Missing("the window for choosing a folder doesn't open");
        }
        sleepFor(wait);
        DWORD process = 0;
        GetWindowThreadProcessId(Link::find(Role::App), &process);
        journey.start(snip::EndWord);
        const bool ended = waitUntil([] { return Link::find(Role::App) == nullptr; }, 10000);
        say("ROUND %d, %d ms: %s\n", rounds, wait, ended ? "ended" : "STUCK");
        if (!ended) {
            ++stuck;
            say("        the window is %s\n", windowForAFolder() ? "still there" : "gone");
            std::fflush(stdout);
            (void)std::system(("call stacks.cmd " + std::to_string(process)).c_str());
            const snip::Handle program(OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, process));
            TerminateProcess(program.get(), 1);
            WaitForSingleObject(program.get(), 5000);
            if (stuck == 3) {
                break;
            }
        }
        sleepFor(700);
        journey.start();
        if (!waitUntil([] { return Link::find(Role::App) != nullptr; }, 20000)) {
            throw Missing("it doesn't start again");
        }
        sleepFor(1000);
    }
    say("RESULT %d rounds, %d stuck\n", rounds, stuck);
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    return play(argc, argv, {{"Setup comes while a folder is being chosen, many times", endsManyTimes}}, 0);
}

#include "Check.h"
#include "draw/DrawLife.h"

#include <array>
#include <vector>

using namespace snip;
using namespace snip::draw;
using link::Message;
using What = Message::What;
using Answer = DrawLife::Answer;
using Trouble = DrawLife::Trouble;
using namespace std::chrono_literals;

namespace {

constexpr std::uint64_t Snip = 77;

struct Tested {
    explicit Tested(const std::wstring& place = L"D:\\Work\\a.png")
        : life(drawing, Snip, {.place = place, .stamp = place.empty() ? 0u : 5u},
               {.write = [this](const Sheet&) -> DrawLife::Written {
                    if (cannotWrite) {
                        return *cannotWrite;
                    }
                    return L"new " + std::to_wstring(++files) + L".png";
                },
                .writeAside = [this](const Sheet&) { ++aside; },
                .remove = [this](const std::wstring& file) { removed.push_back(file); },
                .isAppThere = [this] { return isThere; },
                .send =
                    [this](const Message& message) {
                        if (message.what == What::RenewCopy && message.file.empty()) {
                            ++lookedFor;
                        } else if (takes) {
                            sent.push_back(message);
                        }
                        return takes;
                    },
                .startApp = [this] { ++starts; },
                .choosePlace =
                    [this](const std::wstring& now) {
                        askedWith.push_back(now);
                        return chosen;
                    },
                .askToSave = [this] { ++questions; },
                .end = [this] { ++ends; },
                .hasFolder = [this] { return hasFolder; },
                .copied = [this] { ++copies; }}) {}

    void written() { life.hasWritten(cannotWrite ? DrawLife::Written(*cannotWrite) : L"new " + std::to_wstring(++files) + L".png", 0ms); }
    void stroke() { drawing.put({{.id = drawing.newId(), .what = marks::Shape{.to = {10, 10}}}}); }
    void answer(What what, SaveFailure why = {}, bool isCopy = false, bool isLost = false) {
        CHECK(life.hear({.what = what, .recording = Snip, .isSnip = true, .why = why, .isCopy = isCopy, .isLost = isLost,
                         .saved = {.place = L"D:\\Work\\b.png", .stamp = 6}}));
    }
    void copied(const std::wstring& place) {  // and where the snip is by now, if anywhere
        CHECK(life.hear({.what = What::GifCopied, .recording = Snip, .isSnip = true, .saved = {.place = place, .stamp = place.empty() ? 0u : 6u}}));
    }

    Drawing drawing{Extent{.width = 100, .height = 100}};
    std::optional<SaveFailure> cannotWrite;
    bool isThere = true;
    bool hasFolder = false;
    bool takes = true;
    int files = 0;
    int aside = 0;      // that are written while the person goes on
    int lookedFor = 0;  // how often it asked what is on the clipboard
    int starts = 0;
    int questions = 0;
    int ends = 0;
    int copies = 0;  // that it says something about
    std::vector<std::wstring> removed;
    std::vector<Message> sent;
    std::optional<std::wstring> chosen = L"D:\\Work\\b.png";  // in Windows' own window for saving
    std::vector<std::wstring> askedWith;                      // the place it had each time
    DrawLife life;
};

void savesOverTheSameFile() {
    Tested tested;
    tested.life.save(0ms);
    CHECK(tested.sent.empty());  // nothing has changed
    tested.stroke();
    tested.life.save(0ms);
    CHECK(tested.sent.size() == 1 && tested.life.isBusy());
    const Message& message = tested.sent[0];
    CHECK(message.what == What::SaveGif && message.isSnip && message.recording == Snip && message.file == L"new 1.png");
    CHECK(message.saved.place == L"D:\\Work\\a.png" && message.saved.stamp == 5);
    tested.stroke();  // before the answer
    tested.answer(What::GifSaved);
    CHECK(!tested.life.isBusy() && tested.drawing.isChanged() && tested.life.place() == L"D:\\Work\\b.png");
    tested.life.save(0ms);
    CHECK(tested.sent[1].saved.stamp == 6);  // what the app last said
    tested.answer(What::GifSaved);
    CHECK(!tested.drawing.isChanged());
    CHECK(!tested.life.hear({.what = What::GifSaved, .recording = Snip + 1, .isSnip = true}));
    CHECK(!tested.life.hear({.what = What::GifSaved, .recording = Snip}));  // that is a GIF
}

void asksWhereTheFirstTime() {
    Tested tested(L"");
    tested.chosen.reset();
    tested.stroke();
    tested.life.save(0ms);
    CHECK(tested.askedWith.size() == 1 && tested.sent.empty() && tested.files == 0 && tested.drawing.isChanged());
    tested.life.answered(Answer::Save, 0ms);
    CHECK(tested.askedWith.size() == 2 && tested.sent.empty() && tested.ends == 0 && tested.questions == 0);  // the window stays

    tested.chosen = L"D:\\Work\\b.png";
    tested.life.save(0ms);
    CHECK(tested.sent.size() == 1 && tested.sent[0].target == L"D:\\Work\\b.png");
    tested.stroke();
    tested.life.save(0ms);  // before the answer, and nobody is asked again
    CHECK(tested.askedWith.size() == 3 && tested.sent.size() == 2 && tested.sent[1].target == L"D:\\Work\\b.png");
    tested.answer(What::GifSaved);
    tested.answer(What::GifSaved);
    CHECK(!tested.drawing.isChanged());
    tested.stroke();
    tested.life.save(0ms);
    CHECK(tested.askedWith.size() == 3 && tested.sent[2].target.empty() && tested.sent[2].saved.place == L"D:\\Work\\b.png");
}

void savesUnderAnotherName() {
    Tested tested;
    tested.chosen = L"D:\\Work\\c.png";
    tested.life.saveAs(0ms);  // also without a change
    CHECK(tested.askedWith == std::vector<std::wstring>{L"D:\\Work\\a.png"});
    CHECK(tested.sent.size() == 1 && tested.sent[0].target == L"D:\\Work\\c.png");
    tested.life.copy(0ms);
    CHECK(tested.sent[1].what == What::CopyGif && tested.sent[1].target.empty());
    tested.answer(What::GifNotSaved, SaveFailure::NoPermission);
    tested.chosen.reset();
    tested.life.saveAs(0ms);
    CHECK(tested.sent.size() == 2 && tested.life.problem());  // thought better of it

    // A place that doesn't work isn't tried once more. Save asks for another one.
    Tested refused(L"");
    refused.chosen = L"C:\\Windows\\a.png";
    refused.stroke();
    refused.life.save(0ms);
    refused.answer(What::GifNotSaved, SaveFailure::NoPermission);
    refused.life.save(0ms);
    CHECK(refused.askedWith.size() == 2);

    // From the question before closing it goes on to the end.
    Tested closing(L"");
    closing.chosen = L"D:\\Work\\c.png";
    closing.stroke();
    closing.life.close();
    closing.life.answered(Answer::Save, 0ms);
    CHECK(closing.askedWith.size() == 1 && closing.sent.size() == 1 && closing.ends == 1);
}

void keepsTwoQuickSavesApart() {
    Tested tested;
    tested.stroke();
    tested.life.save(0ms);
    tested.stroke();
    tested.life.save(0ms);  // before the first answer
    CHECK(tested.sent.size() == 2);
    tested.answer(What::GifSaved);
    CHECK(tested.drawing.isChanged());  // the second one is still on its way
    tested.answer(What::GifSaved);
    CHECK(!tested.drawing.isChanged() && !tested.life.isBusy());

    tested.stroke();
    tested.life.copy(0ms);
    tested.stroke();
    tested.life.save(0ms);
    tested.answer(What::GifNotSaved, SaveFailure::DiskFull, true, true);
    CHECK(tested.life.problem()->what == Trouble::CouldNotCopy && tested.life.problem()->why == SaveFailure::DiskFull);
    tested.answer(What::GifSaved);
    CHECK(!tested.drawing.isChanged() && !tested.life.problem());

    // The app goes before it says what became of the drawing.
    tested.stroke();
    tested.life.save(0ms);
    tested.isThere = false;
    tested.life.close();
    CHECK(tested.ends == 0 && tested.questions == 1);
}

void asksBeforeItCloses() {
    Tested tested;
    tested.life.close();
    CHECK(tested.ends == 1 && tested.questions == 0);
    tested.stroke();
    tested.life.close();
    CHECK(tested.ends == 1 && tested.questions == 1);
    tested.life.answered(Answer::Cancel, 0ms);
    CHECK(tested.ends == 1 && tested.sent.empty());
    tested.life.answered(Answer::Save, 0ms);
    CHECK(tested.ends == 2 && tested.sent.size() == 1);  // the file is safe with the app

    Tested dropped;
    dropped.stroke();
    dropped.life.answered(Answer::DontSave, 0ms);
    CHECK(dropped.ends == 1 && dropped.files == 0);

    Tested quick;
    quick.stroke();
    quick.life.save(0ms);
    quick.life.close();  // before the answer, but the app has it
    CHECK(quick.ends == 1 && quick.questions == 0);
}

void keepsTheDrawingWhenSavingFails() {
    Tested tested;
    tested.stroke();
    tested.cannotWrite = SaveFailure::DiskFull;
    tested.life.answered(Answer::Save, 0ms);
    CHECK(tested.ends == 0 && tested.life.problem()->why == SaveFailure::DiskFull && tested.sent.empty());
    CHECK(!tested.life.isBusy());
    tested.cannotWrite.reset();
    tested.life.save(0ms);
    CHECK(!tested.life.problem());
    CHECK(tested.ends == 0);  // that wish to close is over
    tested.answer(What::GifNotSaved, SaveFailure::FileInUse);
    CHECK(tested.life.problem()->what == Trouble::CouldNotSave && tested.life.problem()->why == SaveFailure::FileInUse);
    CHECK(!tested.life.isBusy() && tested.drawing.isChanged());
    tested.answer(What::GifSaved);  // the app has tried again
    CHECK(!tested.life.problem() && !tested.drawing.isChanged());
}

void startsTheAppIfItIsGone() {
    Tested tested;
    tested.isThere = false;
    tested.stroke();
    tested.life.save(1000ms);
    CHECK(tested.starts == 1 && tested.life.isBusy());
    CHECK(tested.life.goOn(1100ms) == 1200ms && tested.starts == 1);
    tested.life.save(1150ms);  // an impatient second click
    CHECK(tested.files == 1);
    tested.isThere = true;
    CHECK(!tested.life.goOn(1200ms) && tested.sent.size() == 1 && tested.sent[0].file == L"new 1.png");

    Tested never;
    never.isThere = false;
    never.stroke();
    never.life.answered(Answer::Save, 0ms);
    for (auto now = 100ms; never.life.goOn(now); now += 100ms) {
        CHECK(now < 20s);
    }
    CHECK(never.life.problem()->what == Trouble::CouldNotSave && !never.life.problem()->why);
    CHECK(never.ends == 0 && never.removed == std::vector<std::wstring>{L"new 1.png"});
}

void forgetsNoWishWhileTheAppStarts() {
    Tested tested(L"");
    tested.stroke();
    tested.isThere = false;
    tested.life.copy(0ms);
    tested.life.close();
    CHECK(tested.questions == 1);
    tested.life.answered(Answer::Save, 10ms);  // the copy isn't taken yet
    CHECK(tested.ends == 0 && tested.sent.empty());
    tested.isThere = true;
    CHECK(!tested.life.goOn(200ms));
    CHECK(tested.sent.size() == 2 && tested.sent[0].what == What::CopyGif && tested.sent[1].what == What::SaveGif);
    CHECK(tested.ends == 1);

    // Thinking better of it means that the window stays, also after the next save.
    Tested stays;
    stays.stroke();
    stays.isThere = false;
    stays.life.copy(0ms);
    stays.life.answered(Answer::Save, 0ms);
    stays.life.close();
    stays.life.answered(Answer::Cancel, 0ms);
    stays.isThere = true;
    CHECK(!stays.life.goOn(100ms));
    stays.life.save(200ms);
    CHECK(stays.ends == 0);

    // "Don't save" takes back a save that nobody has taken yet, but not a copy.
    Tested dropped;
    dropped.stroke();
    dropped.isThere = false;
    dropped.life.save(0ms);
    dropped.life.answered(Answer::DontSave, 0ms);
    CHECK(dropped.ends == 1 && dropped.removed == std::vector<std::wstring>{L"new 1.png"});
    Tested copied;
    copied.stroke();
    copied.isThere = false;
    copied.life.copy(0ms);
    copied.life.answered(Answer::DontSave, 0ms);
    CHECK(copied.ends == 0);
    copied.isThere = true;
    CHECK(!copied.life.goOn(100ms) && copied.ends == 1 && copied.sent.size() == 1 && copied.questions == 0);

    // Drawn on while the window was waiting to close
    Tested more;
    more.stroke();
    more.isThere = false;
    more.life.answered(Answer::Save, 0ms);
    more.stroke();
    more.isThere = true;
    CHECK(!more.life.goOn(100ms) && more.ends == 0 && more.questions == 1);

    // The app can't be started. What wasn't saved matters more than what wasn't copied.
    Tested never;
    never.stroke();
    never.isThere = false;
    never.life.copy(0ms);
    never.life.save(0ms);
    for (auto now = 100ms; never.life.goOn(now); now += 100ms) {
        CHECK(now < 20s);
    }
    CHECK(never.life.problem()->what == Trouble::CouldNotSave && never.sent.empty());
}

void trustsTheAppWithWhatItHas() {
    // The folder is gone. The app has the drawing and says on its card that it waits, so closing
    // the window asks nothing that has been answered already.
    Tested tested;
    tested.stroke();
    tested.life.save(0ms);
    tested.answer(What::GifNotSaved, SaveFailure::FolderGone);
    CHECK(tested.life.problem() && !tested.life.hasUnsaved());
    tested.life.copy(0ms);
    tested.answer(What::GifCopied);  // which says nothing about the save that still waits
    tested.life.close();
    CHECK(tested.ends == 1 && tested.questions == 0);

    // Saved once more meanwhile, only the newer one counts.
    Tested again;
    again.stroke();
    again.life.save(0ms);
    again.answer(What::GifNotSaved, SaveFailure::FolderGone);
    again.stroke();
    again.life.save(0ms);
    again.answer(What::GifSaved);
    CHECK(!again.drawing.isChanged() && !again.life.isBusy());

    // But if it couldn't even keep the file, the drawing is only here.
    Tested lost;
    lost.stroke();
    lost.life.save(0ms);
    lost.answer(What::GifNotSaved, SaveFailure::DiskFull, false, true);
    CHECK(lost.life.hasUnsaved() && lost.life.problem()->why == SaveFailure::DiskFull);
    lost.life.close();
    CHECK(lost.ends == 0 && lost.questions == 1);

    // Another program had the clipboard.
    Tested busy(L"");
    busy.stroke();
    busy.life.copy(0ms);
    busy.answer(What::GifNotSaved, {}, true);
    CHECK(busy.life.problem()->what == Trouble::CouldNotCopy && !busy.life.problem()->why);
    busy.life.close();
    CHECK(busy.questions == 1);
}

void copies() {
    Tested tested(L"");  // a snip that was only copied
    tested.life.copy(0ms);
    CHECK(tested.sent[0].what == What::CopyGif && tested.sent[0].file == L"new 1.png");  // the app may have another version
    tested.copied(L"");
    tested.stroke();
    tested.life.copy(0ms);
    CHECK(tested.sent[1].file == L"new 2.png");
    tested.copied(L"");
    tested.life.close();
    CHECK(tested.ends == 1 && tested.questions == 0);  // it is where it was meant to be

    // The snip is still on its way into the chosen folder, or has just got there: without the drawing.
    for (const wchar_t* const place : {L"", L"D:\\Work\\a.png"}) {
        Tested late(L"");
        late.hasFolder = true;
        late.stroke();
        late.life.copy(0ms);
        late.copied(place);
        CHECK(late.drawing.isChanged() && late.life.place() == place);
        late.life.close();
        CHECK(late.ends == 0 && late.questions == 1);
    }

    Tested filed;
    filed.stroke();
    filed.life.copy(0ms);
    filed.answer(What::GifCopied);
    filed.life.close();
    CHECK(filed.questions == 1);  // the file is still without the stroke

    Tested never(L"");
    never.life.save(0ms);
    CHECK(never.sent.size() == 1);  // no changes, but no file either

    // It is still on its way into the chosen folder, so nobody is asked for a place.
    Tested onItsWay(L"");
    onItsWay.hasFolder = true;
    onItsWay.stroke();
    onItsWay.life.save(0ms);
    CHECK(onItsWay.askedWith.empty() && onItsWay.sent.size() == 1 && onItsWay.sent[0].target.empty());
    onItsWay.answer(What::GifSaved);
    onItsWay.life.saveAs(0ms);  // this one always asks
    CHECK(onItsWay.askedWith.size() == 1 && onItsWay.sent.size() == 2 && onItsWay.sent[1].target == L"D:\\Work\\b.png");

    // The folder can't be written to, so it isn't tried once more.
    Tested full(L"");
    full.hasFolder = true;
    full.stroke();
    full.life.save(0ms);
    full.answer(What::GifNotSaved, SaveFailure::NoPermission);
    full.life.save(0ms);
    CHECK(full.askedWith.size() == 1 && full.sent.size() == 2 && full.sent[1].target == L"D:\\Work\\b.png");
}

void pins() {
    Tested tested;
    tested.stroke();
    tested.life.pin(0ms);
    CHECK(tested.sent.size() == 1 && tested.sent[0].what == What::PinSnip && tested.sent[0].file == L"new 1.png" && tested.sent[0].target.empty());
    CHECK(tested.life.isBusy());
    tested.answer(What::SnipPinned);
    CHECK(!tested.life.isBusy() && !tested.life.problem() && tested.drawing.isChanged());
    tested.life.close();
    CHECK(tested.questions == 1 && tested.ends == 0);  // it goes with its pin, so it isn't saved

    Tested full;
    full.life.pin(0ms);
    full.answer(What::SnipNotPinned, SaveFailure::DiskFull, false, true);
    CHECK(full.life.problem()->what == Trouble::CouldNotPin && full.life.problem()->why == SaveFailure::DiskFull);
    full.life.pin(0ms);
    CHECK(!full.life.problem() && full.sent.size() == 2);
}

// After each change in Easy mode. Something else that is on the clipboard by then stays, and nobody has to hear of it.
void renewsACopy() {
    Tested tested(L"");
    tested.life.renewCopy();
    CHECK(tested.lookedFor == 0 && tested.aside == 0);  // nothing has changed
    tested.stroke();
    tested.takes = false;
    tested.life.renewCopy();
    CHECK(tested.lookedFor == 1 && tested.aside == 0);  // so it isn't even drawn
    tested.takes = true;
    tested.life.renewCopy();
    CHECK(tested.aside == 1 && tested.sent.empty());
    tested.written();
    CHECK(tested.sent.size() == 1 && tested.sent[0].what == What::RenewCopy && tested.sent[0].file == L"new 1.png");
    tested.copied(L"");
    CHECK(tested.copies == 0 && !tested.life.isBusy() && tested.drawing.isChanged());  // closing still asks
    tested.life.renewCopy();
    CHECK(tested.aside == 1);  // it is there already

    // Something else has got there while it was written.
    tested.stroke();
    tested.life.renewCopy();
    tested.takes = false;
    tested.written();
    CHECK(tested.sent.size() == 1 && tested.removed == std::vector<std::wstring>{L"new 2.png"});
    tested.takes = true;

    // With one that the person wants right after it, each answer is for its own.
    tested.life.renewCopy();
    tested.written();
    tested.life.copy(0ms);
    tested.copied(L"");
    CHECK(tested.copies == 0 && tested.life.isBusy());
    tested.copied(L"");
    CHECK(tested.copies == 1 && !tested.life.isBusy() && !tested.drawing.isChanged());  // the clipboard is all it was for

    tested.stroke();
    tested.life.renewCopy();
    tested.written();
    tested.answer(What::GifNotSaved, SaveFailure::DiskFull, true, true);
    CHECK(!tested.life.problem() && !tested.life.isBusy());
    tested.stroke();
    tested.life.renewCopy();
    tested.cannotWrite = SaveFailure::DiskFull;
    tested.written();
    CHECK(!tested.life.problem() && !tested.life.isBusy());
}

// Writing takes a moment, and the next line may be there first.
void renewsOnlyWithTheNewest() {
    Tested tested;
    tested.stroke();
    tested.life.renewCopy();
    tested.stroke();
    tested.life.renewCopy();
    tested.stroke();
    tested.life.renewCopy();
    CHECK(tested.aside == 1);  // one after the other
    tested.written();
    CHECK(tested.sent.empty() && tested.removed.size() == 1 && tested.aside == 2);
    tested.written();
    CHECK(tested.sent.size() == 1 && tested.aside == 2);

    // The person was faster with Ctrl+C.
    tested.stroke();
    tested.life.renewCopy();
    tested.life.copy(0ms);
    tested.written();
    CHECK(tested.sent.size() == 2 && tested.sent[1].what == What::CopyGif && tested.removed.size() == 2);

    // The window is there until the clipboard has it.
    Tested closed;
    closed.stroke();
    closed.life.renewCopy();
    closed.life.close();
    closed.life.answered(Answer::DontSave, 0ms);
    CHECK(closed.questions == 1 && closed.ends == 0);
    closed.written();
    CHECK(closed.sent.size() == 1 && closed.ends == 1);

    Tested undone;
    undone.stroke();
    undone.life.renewCopy();
    undone.written();
    undone.drawing.undo();
    undone.life.renewCopy();
    undone.life.close();
    CHECK(undone.questions == 0 && undone.ends == 0);
    undone.written();
    CHECK(undone.sent.size() == 2 && undone.ends == 1);
}

// It asks as before it closes, and does the other thing then.
void stepsAsideInsteadOfClosing() {
    Tested tested;
    int aside = 0;
    const auto then = [&] { ++aside; };
    tested.life.close(then);
    CHECK(aside == 1 && tested.questions == 0 && tested.ends == 0);
    tested.stroke();
    tested.life.close(then);
    CHECK(aside == 1 && tested.questions == 1);
    tested.life.answered(Answer::Cancel, 0ms);
    CHECK(aside == 1 && tested.ends == 0);
    tested.life.close(then);
    tested.life.answered(Answer::DontSave, 0ms);
    CHECK(aside == 2 && tested.ends == 0 && tested.drawing.isChanged());  // all of it is still here
    tested.life.close(then);
    tested.life.answered(Answer::Save, 0ms);
    CHECK(aside == 3 && tested.sent.size() == 1 && tested.ends == 0);

    tested.stroke();
    tested.life.close(then);
    tested.life.close();  // by its button, while the question is there
    tested.life.answered(Answer::DontSave, 0ms);
    CHECK(aside == 3 && tested.ends == 1);
}

}  // namespace

int main() {
    savesOverTheSameFile();
    asksWhereTheFirstTime();
    savesUnderAnotherName();
    keepsTwoQuickSavesApart();
    asksBeforeItCloses();
    keepsTheDrawingWhenSavingFails();
    startsTheAppIfItIsGone();
    forgetsNoWishWhileTheAppStarts();
    trustsTheAppWithWhatItHas();
    copies();
    pins();
    renewsACopy();
    renewsOnlyWithTheNewest();
    stepsAsideInsteadOfClosing();
    return snip::test::checkResult();
}

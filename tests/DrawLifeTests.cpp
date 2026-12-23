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
               {.write = [this](const Sheet&) -> std::variant<std::wstring, SaveFailure> {
                    if (cannotWrite) {
                        return *cannotWrite;
                    }
                    return L"new " + std::to_wstring(++files) + L".png";
                },
                .remove = [this](const std::wstring& file) { removed.push_back(file); },
                .isAppThere = [this] { return isThere; },
                .send =
                    [this](const Message& message) {
                        if (takes) {
                            sent.push_back(message);
                        }
                        return takes;
                    },
                .startApp = [this] { ++starts; },
                .askToSave = [this] { ++questions; },
                .end = [this] { ++ends; }}) {}

    void stroke() { drawing.add(std::array{++strokes}); }
    void answer(What what, SaveFailure why = {}) {
        CHECK(life.hear({.what = what, .recording = Snip, .isSnip = true, .why = why, .saved = {.place = L"D:\\Work\\b.png", .stamp = 6}}));
    }

    Drawing drawing{Rect{0, 0, 100, 100}};
    std::optional<SaveFailure> cannotWrite;
    bool isThere = true;
    bool takes = true;
    int files = 0;
    int starts = 0;
    int questions = 0;
    int ends = 0;
    StrokeNumber strokes = 0;
    std::vector<std::wstring> removed;
    std::vector<Message> sent;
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
    tested.answer(What::GifNotSaved, SaveFailure::DiskFull);  // that was the copy
    CHECK(tested.life.problem()->what == Trouble::CouldNotCopy);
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

void copies() {
    Tested tested(L"");  // a snip that was only copied
    tested.life.copy(0ms);
    CHECK(tested.sent[0].what == What::CopyGif && tested.sent[0].file == L"new 1.png");  // the app may have another version
    tested.answer(What::GifCopied);
    tested.stroke();
    tested.life.copy(0ms);
    CHECK(tested.sent[1].file == L"new 2.png");
    tested.answer(What::GifCopied);
    tested.life.close();
    CHECK(tested.ends == 1 && tested.questions == 0);  // it is where it was meant to be

    Tested filed;
    filed.stroke();
    filed.life.copy(0ms);
    filed.answer(What::GifCopied);
    filed.life.close();
    CHECK(filed.questions == 1);  // the file is still without the stroke

    Tested never(L"");
    never.life.save(0ms);
    CHECK(never.sent.size() == 1);  // no changes, but no file either
}

}  // namespace

int main() {
    savesOverTheSameFile();
    keepsTwoQuickSavesApart();
    asksBeforeItCloses();
    keepsTheDrawingWhenSavingFails();
    startsTheAppIfItIsGone();
    copies();
    return snip::test::checkResult();
}

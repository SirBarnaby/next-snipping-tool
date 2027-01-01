#include "Check.h"
#include "core/Saving.h"
#include "core/Settings.h"

#include <algorithm>
#include <string>

using snip::Card;
using snip::Folder;
using snip::SaveFailure;
using snip::SaveJob;
using snip::Saving;
using snip::SnipNumber;

namespace {

const Folder Screenshots{L"C:\\Users\\me\\Pictures\\Screenshots", L"Screenshots"};
const Folder ClientWork{L"D:\\Client work", L"Client work"};
const Folder Receipts{L"C:\\Receipts", L"Receipts"};

// "first line / second line | button, button", as a person would read it.
std::wstring shown(const Saving& saving, bool likeWindows = false) {
    auto card = saving.card();
    if (!card) {
        return L"nothing";
    }
    snip::Settings settings;
    snip::applyLook(settings, likeWindows ? snip::Look::LikeWindows : snip::Look::WithExtras);
    snip::keepWantedButtons(*card, settings);
    std::wstring result;
    for (const auto& line : card->lines) {
        result += (result.empty() ? L"" : L" / ") + line;
    }
    result += L" |";
    for (const auto& offer : card->offers) {
        // The folder beside Save is always there, and so it isn't in the words.
        CHECK((offer.button == Card::Button::SaveElsewhere) == (&offer != &card->offers.front() && (&offer - 1)->button == Card::Button::SaveTo));
        // Nor are the three dots, which are always last beside Pin and Draw.
        CHECK((offer.button == Card::Button::More) == (&offer == &card->offers.back() && card->offers.size() > 1 && (&offer - 1)->button == Card::Button::Draw));
        if (offer.button == Card::Button::SaveElsewhere || offer.button == Card::Button::More) {
            continue;
        }
        result += (&offer == &card->offers.front() ? L" " : L", ") + offer.words;
    }
    return result;
}

// Takes a snip whose file, if any, is written at once.
std::optional<SaveJob> take(Saving& saving, SnipNumber number) {
    auto job = saving.snipTaken(number);
    if (job) {
        saving.saved(job->snip);
    }
    return job;
}

void copiesOnlyAtFirst() {
    Saving saving(Screenshots);
    CHECK(shown(saving) == L"nothing");
    CHECK(!saving.snipTaken(1));
    CHECK(shown(saving) == L"Copied | Save to Screenshots, Pin, Draw");
    CHECK(shown(saving, true) == L"Copied |");
}

void theSeriesAndThePrivateSnip() {
    // The user's own case: a series into one folder, then something that must not land there.
    Saving saving(Screenshots);
    saving.choose(ClientWork);
    for (SnipNumber number = 1; number <= 14; ++number) {
        const auto job = take(saving, number);
        CHECK(job && job->folder == ClientWork && job->snip == number);
    }
    CHECK(shown(saving) == L"14 saved to Client work | Stop saving, Move to another folder, Pin, Draw");
    CHECK(shown(saving, true) == L"14 saved to Client work | Stop saving");

    saving.choose({});
    CHECK(shown(saving) == L"Saving stopped | Undo, Open folder");
    CHECK(shown(saving, true) == L"Saving stopped | Undo, Open folder");

    CHECK(!take(saving, 15));
    CHECK(shown(saving) == L"Copied. Saving is off. | Save this too, Pin, Draw");
    CHECK(shown(saving, true) == L"Copied. Saving is off. | Save this too");
    saving.cardClosed();
    CHECK(shown(saving) == L"nothing");
    CHECK(saving.saveTheseToo().empty());  // too late, and nobody was asked again

    CHECK(!take(saving, 16));
    CHECK(shown(saving) == L"Copied | Save to Client work, Pin, Draw");
    CHECK(!saving.chosen());
}

void savesTheOnesTakenSince() {
    Saving saving(Screenshots);
    saving.choose(ClientWork);
    (void)take(saving, 1);
    saving.choose({});
    for (SnipNumber number = 2; number <= 4; ++number) {
        (void)take(saving, number);
    }
    CHECK(shown(saving) == L"Copied. Saving is off. | Save these 3 too, Pin, Draw");
    const auto jobs = saving.saveTheseToo();
    CHECK((jobs == std::vector<SaveJob>{{2, ClientWork}, {3, ClientWork}, {4, ClientWork}}));
    CHECK(shown(saving) == L" | Move to another folder, Pin, Draw");  // no word before the files are there
    std::ranges::for_each(jobs, [&](const SaveJob& job) { saving.saved(job.snip); });
    CHECK(shown(saving) == L"3 saved to Client work | Move to another folder, Pin, Draw");
    CHECK(!saving.chosen());  // saving stays off
}

void undoTurnsSavingBackOn() {
    Saving saving(Screenshots);
    saving.choose(ClientWork);
    (void)take(saving, 1);
    saving.moved(1, Receipts);  // changes the last used folder, not the chosen one
    saving.choose({});
    saving.undoStop();
    CHECK(saving.chosen() == ClientWork);
    CHECK(shown(saving) == L"nothing");
    CHECK(take(saving, 2)->folder == ClientWork);
    CHECK(shown(saving) == L"Saved to Client work | Stop saving, Move to another folder, Pin, Draw");
}

void countsFromOneAgain() {
    Saving saving(Screenshots);
    saving.choose(ClientWork);
    (void)take(saving, 1);
    (void)take(saving, 2);
    saving.cardClosed();
    (void)take(saving, 3);
    CHECK(shown(saving) == L"Saved to Client work | Stop saving, Move to another folder, Pin, Draw");
    saving.choose(Receipts);
    (void)take(saving, 4);
    CHECK(shown(saving) == L"Saved to Receipts | Stop saving, Move to another folder, Pin, Draw");
}

void savesOneWithoutASeries() {
    Saving saving(Screenshots);
    CHECK(!saving.saveLast());  // no snip yet
    (void)take(saving, 1);
    const auto job = saving.saveLast();
    CHECK((job == SaveJob{1, Screenshots}));
    CHECK(!saving.saveLast());  // no second file
    saving.saved(1);
    CHECK(shown(saving) == L"Saved to Screenshots | Move to another folder, Pin, Draw");
    CHECK(!saving.chosen());
    saving.moved(1, Receipts);
    CHECK(shown(saving) == L"Saved to Receipts | Move to another folder, Pin, Draw");
    (void)take(saving, 2);
    CHECK(shown(saving) == L"Copied | Save to Receipts, Pin, Draw");
    saving.moved(1, ClientWork);  // chosen while the second one was taken
    CHECK(shown(saving) == L"Copied | Save to Client work, Pin, Draw");
}

void losesNothingWhenSavingFails() {
    Saving saving(Screenshots);
    saving.choose(ClientWork);
    (void)take(saving, 1);
    for (SnipNumber number = 2; number <= 6; ++number) {
        CHECK(saving.snipTaken(number).has_value());
        saving.failed(number, SaveFailure::DriveGone);
    }
    CHECK(saving.waiting() == 5);
    CHECK(shown(saving) == L"Couldn't save to Client work. / Drive D: isn't connected. / 5 not saved yet | Choose a folder");
    CHECK(shown(saving, true) == shown(saving));
    CHECK(saving.card()->staysOpen && !saving.card()->hasMark);  // the mark means that saving works

    // Neither another folder, stopping nor closing the card moves or drops what waits.
    saving.choose(Receipts);
    CHECK(take(saving, 7)->folder == Receipts);
    saving.choose({});
    CHECK(shown(saving).starts_with(L"Couldn't save"));
    saving.cardClosed();
    CHECK(shown(saving) == L"Saving stopped | Undo, Open folder");  // was covered until now
    saving.cardClosed();
    (void)take(saving, 8);
    CHECK(saving.waiting() == 5);

    CHECK(saving.waitedFor() == std::vector{ClientWork});
    CHECK((saving.tryAgain(ClientWork) == SaveJob{2, ClientWork}) && !saving.tryAgain(Receipts));
    CHECK(!saving.tryAgain(ClientWork) && saving.waitedFor().empty());  // never twice at once
    saving.failed(2, SaveFailure::DriveGone);  // not back after all; it was said before
    CHECK(shown(saving) == L"Copied | Save to Receipts, Pin, Draw");
    saving.cardClosed();
    CHECK((saving.waitedFor() == std::vector{ClientWork}) && (saving.tryAgain(ClientWork) == SaveJob{2, ClientWork}));
    saving.saved(2);
    const auto others = saving.tryOthers(2);
    CHECK(others.size() == 4 && saving.tryOthers(2).empty());
    std::ranges::for_each(others, [&](const SaveJob& job) { saving.saved(job.snip); });
    CHECK(saving.waiting() == 0);
    CHECK(shown(saving) == L"5 saved to Client work | Move to another folder, Pin, Draw");
}

void sendsWaitingSnipsElsewhereOnlyWhenAsked() {
    Saving saving(Screenshots);
    saving.choose(ClientWork);
    (void)saving.snipTaken(1);
    saving.failed(1, SaveFailure::FolderGone);
    CHECK(shown(saving) == L"Couldn't save to Client work. / The folder was moved or deleted. | Choose a folder");
    const auto jobs = saving.chooseForWaiting(Receipts);
    CHECK((jobs == std::vector<SaveJob>{{1, Receipts}}));
    CHECK(saving.chosen() == Receipts);  // or the next one would fail too
    saving.saved(1);
    CHECK(shown(saving) == L"Saved to Receipts | Stop saving, Move to another folder, Pin, Draw");
}

void aNewFolderForWaitingSnipsLeavesALaterChoiceAlone() {
    for (const bool stopped : {true, false}) {
        Saving saving(Screenshots);
        saving.choose(ClientWork);
        (void)saving.snipTaken(1);
        saving.failed(1, SaveFailure::FolderGone);
        const std::optional<Folder> later = stopped ? std::nullopt : std::optional(Screenshots);
        saving.choose(later);
        CHECK((saving.chooseForWaiting(Receipts) == std::vector<SaveJob>{{1, Receipts}}));
        CHECK(saving.chosen() == later);
    }
}

void saysWhenAnotherAppUsesTheFile() {
    Saving saving(Screenshots);
    saving.choose(ClientWork);
    (void)saving.snipTaken(1);
    saving.failed(1, SaveFailure::FileInUse);
    CHECK(shown(saving) == L"Couldn't save to Client work. / Another app is using this file. | Choose a folder");
    CHECK(saving.waiting() == 1);
}

void aFailureHidesNothingElse() {
    Saving saving(Screenshots);
    saving.choose(ClientWork);
    (void)saving.snipTaken(1);
    saving.failed(1, SaveFailure::DiskFull);
    CHECK(shown(saving) == L"Couldn't save to Client work. / The disk is full. | Choose a folder");
    saving.choose({});
    (void)take(saving, 2);
    (void)take(saving, 3);
    saving.cardClosed();
    CHECK(shown(saving) == L"Copied. Saving is off. | Save these 2 too, Pin, Draw");
    CHECK((saving.saveTheseToo() == std::vector<SaveJob>{{2, ClientWork}, {3, ClientWork}}));

    // Saving is on again by the time the failure card closes, so there is nothing to undo.
    saving.cardClosed();
    saving.choose(ClientWork);
    (void)saving.snipTaken(4);
    saving.failed(4, SaveFailure::DiskFull);
    saving.choose({});
    saving.choose(Receipts);
    saving.cardClosed();
    CHECK(shown(saving) == L"nothing");
}

void offersOnlySnipsTakenAfterStopping() {
    Saving saving(Screenshots);
    (void)take(saving, 1);  // copied only, before any folder was chosen
    saving.choose(ClientWork);
    saving.choose({});
    CHECK(shown(saving) == L"Saving stopped | Undo, Open folder");
    CHECK(saving.saveTheseToo().empty());
    CHECK((saving.saveLast() == SaveJob{1, ClientWork}));  // the shortcut still knows it, and the folder
}

void hidesOnlyWhatIsSwitchedOff() {
    Saving saving(Screenshots);
    saving.choose(ClientWork);
    (void)take(saving, 1);
    snip::Settings settings;
    settings.previewPin = settings.previewMove = false;
    auto card = saving.card().value();
    CHECK(card.hasMark);
    snip::keepWantedButtons(card, settings);
    CHECK(card.offers.size() == 3 && card.offers[0].button == Card::Button::StopSaving && card.offers[1].button == Card::Button::Draw &&
          card.offers[2].button == Card::Button::More);
    settings.previewMore = false;
    snip::keepWantedButtons(card, settings);
    CHECK(card.offers.size() == 2);
}

// What the menu of a pin can ask for at any time
void saysWhatBecomesOfAnother() {
    {
        // The card that was there comes again, with its Undo.
        Saving saving(Screenshots);
        saving.choose(ClientWork);
        (void)take(saving, 1);
        saving.choose({});
        saving.cameBack(1, false, true);
        saving.hasNoFile(1);
        CHECK(saving.saveTo(1, Receipts) && shown(saving).starts_with(L" |"));
        saving.saved(1);
        CHECK(shown(saving) == L"Saved to Receipts | Move to another folder, Pin, Draw");
        saving.cardClosed();
        CHECK(shown(saving) == L"Saving stopped | Undo, Open folder");
    }
    {
        // Moved on while it still waits for the folder before. The card names the one where it is.
        Saving saving(Screenshots);
        saving.choose(ClientWork);
        (void)saving.snipTaken(1);
        saving.failed(1, SaveFailure::DriveGone);
        saving.moved(1, Receipts);
        CHECK(saving.waiting() == 0 && !shown(saving).starts_with(L"Couldn't"));
        saving.saved(1);
        CHECK(shown(saving).starts_with(L"Saved to Receipts |"));
        // Deleted, it waits for nothing any more.
        saving.saveAgain(1, Receipts);
        saving.failed(1, SaveFailure::DriveGone);
        CHECK(saving.waiting() == 1);
        saving.deleted(1);
        CHECK(saving.waiting() == 0 && saving.waitedFor().empty() && !saving.saveLast() && !shown(saving).starts_with(L"Couldn't"));
    }
    {
        // A GIF with a card of its own is saved under a name. That card doesn't come again.
        Saving saving(Screenshots);
        (void)saving.gifFound(1, {});
        CHECK(shown(saving) == L"Recording found | Copy, Save to Screenshots, Pin, Draw");
        CHECK((saving.saveOnceTo(1, Receipts) == SaveJob{1, Receipts}));
        saving.saved(1);
        CHECK(shown(saving) == L"Saved to Receipts | Move to another folder, Pin, Draw");
        saving.cardClosed();
        CHECK(shown(saving) == L"nothing");
    }
    {
        // One that is still being finished, from its pin
        Saving saving(Screenshots);
        saving.gifStopped(1, {});
        (void)saving.snipTaken(2);
        saving.cameBack(1, false, true);
        CHECK(!saving.saveTo(1, Receipts) && shown(saving) == L"Finishing the GIF | Move to another folder, Pin, Draw");
        CHECK((saving.gifFinished(1, Saving::Clipboard::HasNewer) == SaveJob{1, Receipts}));
        saving.saved(1);
        CHECK(shown(saving) == L"Saved to Receipts | Move to another folder, Pin, Draw");
    }
}

void goesOnAfterARestart() {
    Saving saving(Screenshots);
    saving.goOn({1, ClientWork});
    saving.goOn({2, ClientWork});
    saving.goOn({3, Receipts});
    CHECK(shown(saving) == L"nothing");
    saving.saved(1);
    saving.saved(2);
    CHECK(shown(saving) == L"2 saved to Client work | Move to another folder, Pin, Draw");
    saving.failed(3, SaveFailure::FolderGone);
    CHECK(shown(saving).starts_with(L"Couldn't save to Receipts."));
    CHECK((saving.waitedFor() == std::vector{Receipts}));
    saving.cardClosed();
    saving.cardClosed();
    CHECK(shown(saving) == L"nothing");
    saving.showWaiting();  // from the notification area
    CHECK(shown(saving).starts_with(L"Couldn't save to Receipts."));
}

void savesOnceForTheEditor() {
    Saving saving(Screenshots);
    CHECK((saving.saveOnce(9) == SaveJob{9, Screenshots}));
    saving.saved(9);
    CHECK(shown(saving) == L"Saved to Screenshots | Move to another folder, Pin, Draw" && !saving.chosen());
}

void aFastSeriesNeverWaits() {
    Saving saving(Screenshots);
    saving.choose(ClientWork);
    for (SnipNumber number = 1; number <= 20; ++number) {
        CHECK((saving.snipTaken(number) == SaveJob{number, ClientWork}));
    }
    CHECK(shown(saving) == L" | Stop saving, Move to another folder, Pin, Draw");
    for (SnipNumber number = 1; number <= 20; ++number) {
        saving.saved(number);
    }
    CHECK(shown(saving) == L"20 saved to Client work | Stop saving, Move to another folder, Pin, Draw");
}

void drawnOnWhileTheFailureShows() {
    Saving saving(Screenshots);
    saving.choose(ClientWork);
    (void)saving.snipTaken(1);
    saving.failed(1, SaveFailure::FolderGone);
    CHECK(shown(saving).starts_with(L"Couldn't save to Client work."));
    (void)saving.saveOnce(1);  // it is on its way again, so nothing waits for a moment
    CHECK(!shown(saving).starts_with(L"Couldn't"));
    saving.failed(1, SaveFailure::FolderGone);
    CHECK(shown(saving).starts_with(L"Couldn't save to Client work."));
}

void tellsOfANewVersionOnlyIfItFails() {
    // A GIF was saved long ago, and other snips have come since. Now its editor saves it again.
    Saving saving(Screenshots);
    (void)take(saving, 3);
    (void)take(saving, 4);
    const std::wstring before = shown(saving);
    saving.saveAgain(1, ClientWork);
    saving.saved(1);
    CHECK(shown(saving) == before && saving.waiting() == 0);

    saving.saveAgain(1, ClientWork);
    saving.failed(1, SaveFailure::FileInUse);
    CHECK(shown(saving).starts_with(L"Couldn't save to Client work. / Another app is using this file."));
    CHECK(saving.waiting() == 1 && (saving.tryAgain(ClientWork) == SaveJob{1, ClientWork}));
    saving.saved(1);  // that was told, so its end is too
    CHECK(shown(saving).starts_with(L"Saved to Client work"));

    // The new version couldn't even be kept. So nothing waits, and there is nothing to tell.
    const std::wstring earlier = shown(saving);
    saving.saveAgain(1, ClientWork);
    saving.takenBack(1);
    CHECK(saving.waiting() == 0 && shown(saving) == earlier);
    Saving fresh(Screenshots);
    (void)take(fresh, 1);
    fresh.cardClosed();
    (void)fresh.saveOnce(1);
    fresh.takenBack(1);
    CHECK(shown(fresh) == L"nothing" && fresh.waiting() == 0 && fresh.saveLast());  // it can still be saved

    // The newest is still the newest, whatever comes back.
    (void)take(saving, 5);
    saving.saveAgain(2, Receipts);
    saving.saved(2);
    (void)saving.saveOnce(1);
    saving.saved(1);
    CHECK(saving.saveLast()->snip == 5);
}

void staysWithItsFolder() {
    // A snip waits for its folder, another one goes somewhere else, and then the first is drawn on.
    Saving saving(Screenshots);
    saving.choose(ClientWork);
    (void)saving.snipTaken(1);
    saving.failed(1, SaveFailure::DriveGone);
    saving.choose(Receipts);
    (void)take(saving, 2);
    CHECK((saving.saveOnce(1) == SaveJob{1, ClientWork}));
    saving.failed(1, SaveFailure::DriveGone);
    CHECK((saving.saveOnce(7) == SaveJob{7, ClientWork}));  // one that nobody knows goes where the last one went
}

void saysThatCopyingFailed() {
    const std::wstring failed = L"Couldn't copy. Another app is using the clipboard.";
    Saving saving(Screenshots);
    (void)take(saving, 1);
    saving.copied(false);
    CHECK(shown(saving) == failed + L" | Save to Screenshots, Pin, Draw");
    (void)saving.saveLast();
    saving.saved(1);
    CHECK(shown(saving) == L"Saved to Screenshots | Move to another folder, Pin, Draw");  // which is true, and safe
    (void)take(saving, 2);
    CHECK(shown(saving).starts_with(L"Copied |"));  // this one worked

    saving.choose(ClientWork);
    (void)saving.snipTaken(3);
    saving.failed(3, SaveFailure::DiskFull);
    saving.choose({});
    (void)saving.snipTaken(4);
    saving.copied(false);
    CHECK(shown(saving).starts_with(L"Couldn't save to Client work."));  // still says what it is about
    saving.cardClosed();
    CHECK(shown(saving) == failed + L" | Save this too, Pin, Draw");
    saving.copied(true);  // after another try
    CHECK(shown(saving) == L"Copied. Saving is off. | Save this too, Pin, Draw");
}

using Clip = Saving::Clipboard;
constexpr wchar_t Locked[] = L"Stopped when the PC was locked.";

void aGifTakesAWhile() {
    // Clipboard only. Nothing is said to be copied before it is.
    Saving saving(Screenshots);
    saving.gifStopped(1, {});
    CHECK(shown(saving) == L" | Save to Screenshots, Pin, Draw" && saving.card()->staysOpen && saving.isFinishing(1));
    saving.gifTakesLong();
    CHECK(shown(saving) == L"Finishing the GIF | Save to Screenshots, Pin, Draw");
    CHECK(!saving.gifFinished(1, Clip::Copied));
    CHECK(shown(saving) == L"Copied | Save to Screenshots, Pin, Draw" && !saving.card()->staysOpen && !saving.isFinishing(1));
    CHECK((saving.saveLast() == SaveJob{1, Screenshots}));

    // Save was pressed before the file was there.
    saving.gifStopped(2, Locked);
    CHECK(shown(saving) == std::wstring(Locked) + L" | Save to Screenshots, Pin, Draw");
    CHECK(!saving.saveShown());
    CHECK((saving.gifFinished(2, Clip::Copied) == SaveJob{2, Screenshots}));
    saving.saved(2);
    CHECK(shown(saving) == L"Saved to Screenshots / Stopped when the PC was locked. | Move to another folder, Pin, Draw");
    (void)take(saving, 3);
    CHECK(shown(saving) == L"Copied | Save to Screenshots, Pin, Draw");  // that was only about the GIF

    // Its card was closed while it was still being finished.
    saving.gifStopped(4, {});
    saving.cardClosed();
    CHECK(shown(saving) == L"nothing" && !saving.gifFinished(4, Clip::Copied));
    CHECK(shown(saving) == L"Copied | Save to Screenshots, Pin, Draw");
}

void aGifCountsInItsSeries() {
    Saving saving(Screenshots);
    saving.choose(ClientWork);
    (void)take(saving, 1);
    saving.gifStopped(2, {});
    CHECK(shown(saving) == L" | Stop saving, Move to another folder, Pin, Draw");
    saving.gifTakesLong();
    CHECK(shown(saving) == L"Finishing the GIF | Stop saving, Move to another folder, Pin, Draw");
    saving.choose({});  // what was chosen at Stop counts
    (void)take(saving, 3);
    CHECK((saving.gifFinished(2, Clip::HasNewer) == SaveJob{2, ClientWork}));
    saving.saved(2);
    CHECK(shown(saving) == L"Copied. Saving is off. | Save this too, Pin, Draw");
    CHECK(!saving.chosen());
}

void aLateGifHasACardOfItsOwn() {
    Saving saving(Screenshots);
    saving.gifStopped(1, {});
    (void)take(saving, 2);
    CHECK(!saving.gifFinished(1, Clip::HasNewer) && !saving.ownCard());
    CHECK(shown(saving) == L"Copied | Save to Screenshots, Pin, Draw");  // the newer one goes first
    saving.cardClosed();
    CHECK(saving.ownCard() == 1);
    CHECK(shown(saving) == L"GIF ready | Copy, Save to Screenshots, Pin, Draw");
    CHECK(shown(saving, true) == L"GIF ready | Copy, Save to Screenshots");
    saving.ownCardCopied();
    CHECK(shown(saving) == L"Copied | Save to Screenshots, Pin, Draw");
    CHECK((saving.saveShown() == SaveJob{1, Screenshots}));
    saving.saved(1);
    CHECK(shown(saving) == L"Saved to Screenshots | Move to another folder, Pin, Draw" && !saving.ownCard());
    saving.cardClosed();
    CHECK(shown(saving) == L"nothing");

    // Something was copied in another program since Stop, and no snip has come.
    saving.gifStopped(3, {});
    CHECK(!saving.gifFinished(3, Clip::HasNewer));
    CHECK(shown(saving) == L"GIF ready | Copy, Save to Screenshots, Pin, Draw");
    (void)take(saving, 4);  // it waits until that card is closed, and can still be saved
    saving.cardClosed();
    CHECK(saving.ownCard() == 3 && (saving.saveShown() == SaveJob{3, Screenshots}));
}

void savesWhereTheCardIsTold() {
    Saving saving(Screenshots);
    (void)take(saving, 1);
    CHECK((saving.saveTo(1, Receipts) == SaveJob{1, Receipts}) && !saving.chosen());
    saving.saved(1);
    CHECK(shown(saving) == L"Saved to Receipts | Move to another folder, Pin, Draw" && saving.lastUsed() == Receipts);
    CHECK(!saving.saveTo(1, ClientWork));  // it is saved by now

    // Another one was taken while the folder was chosen, and that one isn't meant.
    (void)take(saving, 2);
    (void)take(saving, 3);
    CHECK((saving.saveTo(2, ClientWork) == SaveJob{2, ClientWork}));
    saving.saved(2);
    CHECK(shown(saving) == L"Saved to Client work | Move to another folder, Pin, Draw" && (saving.saveLast() == SaveJob{3, ClientWork}));

    // A GIF whose file isn't there yet
    saving.gifStopped(4, {});
    CHECK(!saving.saveTo(4, Receipts) && (saving.gifFinished(4, Clip::Copied) == SaveJob{4, Receipts}));
    saving.cameBack(3, false);
    (void)take(saving, 5);
    saving.cameBack(5, false);
    CHECK((saving.saveTo(5, Receipts) == SaveJob{5, Receipts}));
    saving.saved(5);
    CHECK(shown(saving) == L"Saved to Receipts | Move to another folder, Pin, Draw");
}

void knowsWhatItsCardIsAbout() {
    Saving saving(Screenshots);
    CHECK(!saving.about());
    (void)take(saving, 1);
    (void)take(saving, 2);
    CHECK(saving.about() == 2);
    // An editor hands over an older one, and the card is about that.
    (void)saving.saveOnce(1);
    saving.saved(1);
    CHECK(saving.about() == 1 && shown(saving).starts_with(L"Saved to Screenshots |"));
    saving.moved(1, Receipts);
    saving.moved(1, ClientWork);
    CHECK(shown(saving).starts_with(L"Saved to Client work |"));
    saving.cameBack(2, false);
    CHECK(saving.about() == 2);
    saving.cardClosed();
    CHECK(!saving.about());
    // A card that comes up under one that was brought back
    saving.cameBack(2, false);
    (void)saving.saveOnce(1);
    CHECK(saving.about() == 2);
    saving.saved(1);
    saving.cardClosed();
    CHECK(saving.about() == 1 && shown(saving).starts_with(L"Saved to Client work |"));
}

void bringsAnOlderOneBack() {
    Saving saving(Screenshots);
    saving.choose(ClientWork);
    (void)take(saving, 1);
    (void)take(saving, 2);
    CHECK(shown(saving) == L"2 saved to Client work | Stop saving, Move to another folder, Pin, Draw");
    saving.cameBack(1, true);
    CHECK(shown(saving) == L"Copied | Move to another folder, Pin, Draw" && saving.ownCard() == 1);
    saving.copied(false);
    CHECK(shown(saving).starts_with(L"Couldn't copy."));
    saving.cardClosed();
    CHECK(shown(saving) == L"nothing" && saving.chosen() == ClientWork);  // the card from before isn't news any more

    saving.choose(std::nullopt);
    saving.cardClosed();
    (void)take(saving, 3);
    (void)take(saving, 4);
    saving.cameBack(3, false);  // it is only a copy so far
    CHECK(shown(saving) == L"Copied | Save to Client work, Pin, Draw");
    const auto job = saving.saveShown();
    CHECK((job == SaveJob{3, ClientWork}) && !saving.chosen());
    CHECK(shown(saving) == L" | Move to another folder, Pin, Draw");
    saving.saved(3);
    CHECK(shown(saving) == L"Saved to Client work | Move to another folder, Pin, Draw");
    saving.moved(3, Receipts);
    CHECK(shown(saving) == L"Saved to Receipts | Move to another folder, Pin, Draw");
    saving.moved(3, Screenshots);
    CHECK(shown(saving) == L"Saved to Screenshots | Move to another folder, Pin, Draw");
    saving.failed(3, SaveFailure::DiskFull);
    CHECK(shown(saving).starts_with(L"Couldn't save to Screenshots."));

    // It lies over that card, and gives way to a new snip.
    CHECK(saving.showsFailure() && saving.about() == 3);
    saving.cameBack(4, false);
    CHECK(shown(saving).starts_with(L"Copied |") && !saving.showsFailure() && saving.about() == 4);
    saving.cardClosed();
    CHECK(shown(saving).starts_with(L"Couldn't save to Screenshots.") && saving.about() == 3);
    saving.cardClosed();
    saving.cameBack(4, false);
    (void)take(saving, 5);
    CHECK(shown(saving) == L"Copied | Save to Screenshots, Pin, Draw" && !saving.ownCard());
    saving.cardClosed();
    CHECK(shown(saving) == L"nothing");
}

void aRecordingCanComeToNothing() {
    Saving saving(Screenshots);
    saving.gifStopped(1, {});
    saving.gifFailed(1);
    CHECK(shown(saving) == L"nothing" && !saving.isFinishing(1));
    saving.choose(ClientWork);
    (void)take(saving, 2);
    saving.gifStopped(3, {});
    saving.gifFailed(3);
    CHECK(shown(saving) == L"Saved to Client work | Stop saving, Move to another folder, Pin, Draw");

    // What a crash has left goes where a snip would go now, or has a card of its own.
    CHECK((saving.gifFound(4, Locked) == SaveJob{4, ClientWork}));
    saving.saved(4);
    CHECK(shown(saving) == L"2 saved to Client work / Stopped when the PC was locked. | Stop saving, Move to another folder, Pin, Draw");
    Saving off(Screenshots);
    CHECK(!off.gifFound(1, Locked));
    CHECK(shown(off) == L"Recording found / Stopped when the PC was locked. | Copy, Save to Screenshots, Pin, Draw");
}

}  // namespace

int main() {
    drawnOnWhileTheFailureShows();
    tellsOfANewVersionOnlyIfItFails();
    staysWithItsFolder();
    saysThatCopyingFailed();
    copiesOnlyAtFirst();
    theSeriesAndThePrivateSnip();
    savesTheOnesTakenSince();
    undoTurnsSavingBackOn();
    countsFromOneAgain();
    savesOneWithoutASeries();
    losesNothingWhenSavingFails();
    sendsWaitingSnipsElsewhereOnlyWhenAsked();
    aNewFolderForWaitingSnipsLeavesALaterChoiceAlone();
    saysWhenAnotherAppUsesTheFile();
    aFailureHidesNothingElse();
    offersOnlySnipsTakenAfterStopping();
    hidesOnlyWhatIsSwitchedOff();
    saysWhatBecomesOfAnother();
    goesOnAfterARestart();
    savesOnceForTheEditor();
    aFastSeriesNeverWaits();
    aGifTakesAWhile();
    aGifCountsInItsSeries();
    aLateGifHasACardOfItsOwn();
    aRecordingCanComeToNothing();
    savesWhereTheCardIsTold();
    knowsWhatItsCardIsAbout();
    bringsAnOlderOneBack();
    return snip::test::checkResult();
}

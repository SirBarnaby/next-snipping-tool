#include "draw/DrawWindow.h"

#include "core/FileNames.h"
#include "draw/EasyFace.h"
#include "draw/ProFace.h"
#include "text/Text.h"
#include "win/Clock.h"
#include "win/Com.h"
#include "win/EvenIfItFails.h"
#include "win/Registry.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <iterator>
#include <random>
#include <utility>

namespace snip::draw {
namespace {

namespace xaml = controls::xaml;

// What comes in quick steps, as when something is rubbed out, is one change for the clipboard.
constexpr DrawLife::Time CopiesAfter{60};

DrawLife::Time now() { return std::chrono::duration_cast<DrawLife::Time>(snip::now()); }

std::wstring wordsOf(const DrawLife::Problem& problem) {
    const auto what = [&] {
        switch (problem.what) {
            case DrawLife::Trouble::CouldNotCopy: return Text::CouldNotCopySnip;
            case DrawLife::Trouble::CouldNotPin: return Text::CouldNotPinSnip;
            default: return Text::ChangesNotSaved;
        }
    }();
    return std::wstring(text(what)) + L" " + (problem.why ? reasonOf(*problem.why, {}) : std::wstring(text(Text::TryAgain)));
}

std::uint64_t anyNumber() {
    std::random_device chance;
    return std::uint64_t{chance()} << 32 | chance();
}

// All of these with the part of the frame that nobody sees, 7 on three sides.
constexpr ui::Size leastFor(Mode mode) noexcept { return mode == Mode::Easy ? ui::Size{516, 329} : ui::Size{800, 420}; }

using Place = controls::ControlsWindow::Place;

constexpr const wchar_t* PlaceNames[] = {L"Left", L"Top", L"Width", L"Height", L"Maximized"};

void keepPlace(const std::wstring& registry, const Place& place) {
    const int numbers[] = {place.corner.x, place.corner.y, place.size.width, place.size.height, place.isMaximized ? 1 : 0};
    for (std::size_t i = 0; i < std::size(PlaceNames); ++i) {
        keepUserNumber(registry.c_str(), PlaceNames[i], static_cast<std::uint32_t>(numbers[i]));
    }
}

std::optional<Place> storedPlace(const std::wstring& registry) {
    std::array<int, std::size(PlaceNames)> numbers{};
    for (std::size_t i = 0; i < numbers.size(); ++i) {
        const std::optional<std::uint32_t> number = readUserNumber(registry.c_str(), PlaceNames[i]);
        if (!number) {
            return std::nullopt;
        }
        numbers[i] = static_cast<int>(*number);
    }
    return Place{.corner = {numbers[0], numbers[1]}, .size = {numbers[2], numbers[3]}, .isMaximized = numbers[4] != 0};
}

// The place of a window that makes room for another one. Only that one stands there.
std::wstring nextIn(const std::wstring& registry) { return registry + L"\\Next"; }

void forgetNext(const std::wstring& registry) { RegDeleteTreeW(HKEY_CURRENT_USER, nextIn(registry).c_str()); }

// Or else where the last one was, if the person has ever moved one or changed its size.
std::optional<Place> placeFrom(const std::wstring& registry) {
    if (registry.empty()) {
        return std::nullopt;
    }
    const std::optional<Place> next = storedPlace(nextIn(registry));
    forgetNext(registry);
    return next ? next : storedPlace(registry);
}

// The first time so large that the snip fits in at its real size, but no larger than a usual window.
controls::ControlsWindow::Options optionsFor(const DrawWindow::Setup& setup) {
    const auto scaled = [](std::uint32_t pixels) { return static_cast<int>(pixels * 96 / GetDpiForSystem()); };
    return {.title = {},
            .size = {std::clamp(scaled(setup.picture.width()) + 80, 960, 1280), std::clamp(scaled(setup.picture.height()) + 170, 480, 820)},
            .least = leastFor(setup.mode),
            .place = placeFrom(setup.registry),
            .unseen = setup.isUnseen};
}

}  // namespace

DrawWindow::DrawWindow(Setup setup)
    : setup_(std::move(setup)),
      window_(optionsFor(setup_)),
      painter_(setup_.picture),
      model_({.width = setup_.picture.width(), .height = setup_.picture.height()}, setup_.isChanged,
             {.measured = [this](marks::Mark mark) { return painter_.measured(std::move(mark)); }, .chance = anyNumber}),
      life_(model_.drawing(), setup_.snip, setup_.saved, lifeDoors()),
      new_(newDoors()),
      // From inside the click, and Windows' own window for files can open now.
      question_(window_, std::wstring(text(Text::UnsavedChanges)), [this](SaveAnswer given) { inbox_.add([this, given] { answer(given); }); },
                std::wstring(text(Text::SaveSnipQuestion))),
      mode_(setup_.mode) {
    timer_.Tick([this](const auto&, const auto&) {
        timer_.Stop();
        goOn();
    });
    bindWindow();
    use(mode_);
}

DrawWindow::~DrawWindow() {
    evenIfItFails([this] { timer_.Stop(); });
}

void DrawWindow::bindWindow() {
    window_.onClosing([this] {
        if (!isAsking_) {
            takeWhatShows();
            renewCopyNow();
            life_.close();
        }
        return false;  // it ends once nothing is needed any more
    });
    window_.onWindowsEnds([this] {
        return life_.hasUnsaved() || face().isBegun() || model_.hasCropToApply() ? std::wstring(text(Text::DrawingNotSaved)) : std::wstring{};
    });
    window_.onLookChanged([this](const WindowsLook& look) { face().fitLook(look); });
    window_.onKey([this](const auto& key) { face().hearKey(key); });
}

// ---- Easy and Pro ----

void DrawWindow::use(Mode mode) {
    mode_ = mode;
    std::unique_ptr<Face>& face = faces_[static_cast<std::size_t>(mode)];
    if (!face) {
        face = mode == Mode::Pro ? std::unique_ptr<Face>(std::make_unique<ProFace>(*this)) : std::make_unique<EasyFace>(*this);
    }
    window_.setTitleInContent(mode == Mode::Easy);
    window_.setLeast(leastFor(mode));
    window_.setContent(face->content());
    face->comes();
    face->fitLook(window_.look());
    show();
}

void DrawWindow::changeMode(Mode mode) {
    if (mode == mode_ || isEnding_) {
        return;
    }
    takeWhatShows();
    const editing::Zoom zoom = face().zoom();
    face().goes();
    use(mode);
    face().zoomTo(zoom);
    if (setup_.keepMode) {
        setup_.keepMode(mode);
    }
}

DrawLife::Doors DrawWindow::lifeDoors() {
    return {.write = [this](const Sheet& sheet) { return write(sheet); },
            .writeAside = [this](const Sheet& sheet) { writeAside(sheet); },
            .remove = setup_.remove,
            .isAppThere = setup_.isAppThere,
            .send = setup_.send,
            .startApp = setup_.startApp,
            .choosePlace = [this](const std::wstring& place) { return choosePlace(place); },
            .askToSave =
                [this] {
                    isAsking_ = true;
                    if (!setup_.isUnseen) {      // a test answers by itself
                        window_.bringForward();  // closed from the taskbar it may be minimized
                        question_.ask();
                    }
                },
            .end = [this] { end(); },
            .hasFolder = setup_.hasFolder,
            .copied = [this] { face().showCopied(); }};
}

NewSnip::Doors DrawWindow::newDoors() {
    return {.stepAside =
                [this](bool isHidden) {
                    leftAs_ = model_.sheet();
                    face().goes();
                    if (!setup_.registry.empty()) {
                        keepPlace(nextIn(setup_.registry), window_.placeNow());
                    }
                    window_.giveUpPlace(true);
                    if (isHidden) {
                        window_.hide();
                    }
                },
            .comeBack =
                [this](const NewSnip::Wanted& wanted) {
                    if (!setup_.registry.empty()) {
                        forgetNext(setup_.registry);
                    }
                    bringForward();
                    if (!wanted.isNew()) {
                        trouble_ = Text::CouldNotOpenFile;
                    }
                    tellProblem();
                },
            .end =
                [this] {
                    if (model_.sheet() == leftAs_) {
                        end();
                    } else {
                        window_.giveUpPlace(false);  // somebody has gone on drawing while the file was opened
                    }
                },
            .isAppThere = setup_.isAppThere,
            .ask =
                [this](const NewSnip::Wanted& wanted) {
                    return setup_.send({.what = wanted.what, .recording = setup_.snip, .isSnip = true, .saved = wanted.file});
                },
            .startApp = setup_.startApp};
}

// Not at once, because this may come from inside a click in the window.
void DrawWindow::end() {
    isEnding_ = true;
    PostMessageW(window_.window(), WM_NULL, 0, 0);
}

bool DrawWindow::bringForward() {
    new_.forget();
    window_.giveUpPlace(false);
    return !isEnding_ && window_.bringForward();
}

void DrawWindow::run() {
    window_.show();
    while (!isEnding_ && window_.step(INFINITE)) {
    }
    face().goes();
    if (window_.place()) {
        keepPlace(setup_.registry, *window_.place());
    }
}

void DrawWindow::change(const std::function<void()>& how) {
    trouble_.reset();
    try {
        how();
    } catch (const std::exception&) {  // Windows has to paint for some of these
        trouble_ = Text::CouldNotDraw;
    }
    if (mode_ == Mode::Easy) {  // the clipboard always has the snip as it is now there, as in Windows' own window
        copyAlarm_.set(CopiesAfter);
    }
    show();
}

void DrawWindow::sayCouldNotDraw() {
    trouble_ = Text::CouldNotDraw;
    tellProblem();
}

void DrawWindow::show() {
    face().refresh();
    tellProblem();
}

// ---- What the person does ----

void DrawWindow::run(Command command) {
    face().settle();
    if (!isOn(command)) {
        return;
    }
    const auto act = [this, command] {
        switch (command) {
            case Command::Pin: life_.pin(now()); break;
            case Command::Copy: life_.copy(now()); break;
            case Command::SaveAs: life_.saveAs(now()); break;
            default: life_.save(now()); break;
        }
        goOn();
    };
    switch (command) {
        case Command::Pin:
        case Command::Copy: takeWhatShows(); act(); break;
        case Command::SaveAs:
        case Command::Save:
            takeWhatShows();
            if (setup_.isUnseen) {
                act();
            } else {
                inbox_.add(act);  // not from inside the click or the key, since Windows' own window can open now
            }
            break;
        case Command::New: takeNew(0); break;
        case Command::OpenFile: inbox_.add([this] { openFile(); }); break;  // Windows' own window can open now
        case Command::AddPicture: inbox_.add([this] { addPicture(); }); break;
        case Command::OpenWith: giveTo(setup_.openWith); break;
        case Command::Print: giveTo(setup_.print); break;
        case Command::Share: giveTo(setup_.share); break;
        case Command::Settings: setup_.openSettings(); break;
        case Command::EasyMode:
        case Command::ProMode:  // not from inside the menu, which goes with the rest of what is there now
            inbox_.add([this, command] { changeMode(command == Command::ProMode ? Mode::Pro : Mode::Easy); });
            break;
        default: change([&] { model_.run(command); }); break;
    }
}

void DrawWindow::takeNew(int seconds) {
    if (!isLeaving()) {
        goTo({}, std::chrono::seconds(seconds));
    }
}

// Nothing is asked before there is a file, since the person may think better of it.
void DrawWindow::openFile() {
    if (isLeaving()) {
        return;
    }
    std::optional<NewSnip::Wanted> wanted;
    try {
        wanted = setup_.chooseFile(window_.window());
    } catch (const std::exception&) {
        MessageBeep(MB_ICONWARNING);  // Windows couldn't open it
    }
    if (wanted && !isLeaving()) {  // it could be closed meanwhile
        goTo(*std::move(wanted), {});
    }
}

void DrawWindow::addPicture() {
    std::optional<Image> picture;
    try {
        picture = setup_.choosePicture(window_.window());
    } catch (const std::exception&) {
        trouble_ = Text::CouldNotOpenFile;
        tellProblem();
    }
    if (picture) {
        change([&] { model_.addPicture(std::move(*picture)); });
    }
}

void DrawWindow::goTo(NewSnip::Wanted wanted, std::chrono::seconds wait) {
    takeWhatShows();
    renewCopyNow();
    life_.close([this, wanted = std::move(wanted), wait] {
        // Not from inside the click, which still has a menu open.
        inbox_.add([this, wanted, wait] {
            new_.begin(wanted, wait, now());
            goOnWithNew();
        });
    });
    goOn();
}

void DrawWindow::goOnWithNew() {
    if (const auto next = new_.goOn(now())) {
        newAlarm_.set(*next - now());
    }
}

// Not from inside the click, since Windows' own window can open now.
void DrawWindow::giveTo(const std::function<void(HWND owner, const Image& picture)>& door) {
    takeWhatShows();
    inbox_.add([this, &door] {
        std::optional<Image> picture;
        change([&] { picture = result(); });
        if (picture) {
            door(window_.window(), *picture);
        }
    });
}

bool DrawWindow::isOn(Command command) const {
    switch (command) {
        case Command::Save: return model_.drawing().isChanged() || model_.hasCropToApply() || life_.place().empty() || face().isBegun();
        case Command::OpenFile: return static_cast<bool>(setup_.chooseFile);
        case Command::AddPicture: return static_cast<bool>(setup_.choosePicture);
        case Command::OpenWith: return static_cast<bool>(setup_.openWith);
        case Command::Print: return static_cast<bool>(setup_.print);
        case Command::Share: return static_cast<bool>(setup_.share);
        case Command::Settings: return static_cast<bool>(setup_.openSettings);
        default: return model_.look(command).isOn;
    }
}

// What is only begun, but looks done to the person.
void DrawWindow::takeWhatShows() {
    face().settle();
    if (model_.hasCropToApply()) {
        change([this] { model_.run(Command::ApplyCrop); });
    }
}

void DrawWindow::renewCopyNow() {
    if (copyAlarm_.isSet()) {
        copyAlarm_.stop();
        life_.renewCopy();
    }
}

// ---- Saving, and the end ----

// Windows can fail in the middle of it, for a very large snip or with little memory. The drawing is
// still there then, so it is only told.
DrawLife::Written DrawWindow::write(const Sheet& sheet) {
    try {
        return writeFile(painter_.drawn(sheet));
    } catch (...) {
        return std::nullopt;
    }
}

DrawLife::Written DrawWindow::writeFile(const Image& picture) {
    const std::scoped_lock lock(writing_);
    return setup_.write(picture);
}

// The picture is made at once, and the file on a thread of its own: the person is drawing the next line by then.
void DrawWindow::writeAside(const Sheet& sheet) {
    const auto tell = [this](const DrawLife::Written& written) {
        inbox_.add([this, written] {
            life_.hasWritten(written, now());
            goOn();
        });
    };
    try {
        if (!writer_) {
            writer_ = std::make_unique<Worker>();
        }
        writer_->add([this, tell, picture = std::make_shared<const Image>(painter_.drawn(sheet))] {
            DrawLife::Written written;
            try {
                const ComHere com;
                written = writeFile(*picture);
            } catch (...) {
                written = std::nullopt;
            }
            tell(written);
        });
    } catch (...) {
        tell(std::nullopt);
    }
}

std::optional<std::wstring> DrawWindow::choosePlace(const std::wstring& place) const {
    try {
        return setup_.choosePlace(window_.window(), place);
    } catch (const std::exception&) {
        MessageBeep(MB_ICONWARNING);  // Windows couldn't open it. The drawing is still here
        return std::nullopt;
    }
}

bool DrawWindow::hear(const link::Message& message) {
    const bool isAboutThis = message.isSnip && message.recording == setup_.snip;
    if (isAboutThis && message.what == link::Message::What::ShowEditor) {
        return bringForward();
    }
    if (isAboutThis && new_.hear(message.what)) {
        return true;
    }
    const bool isOurs = life_.hear(message);
    if (isOurs) {
        goOn();
    }
    return isOurs;
}

void DrawWindow::goOn() {
    if (const auto next = life_.goOn(now())) {
        timer_.Interval(*next - now());
        timer_.Start();
    }
    face().showButtons();
    tellProblem();
}

void DrawWindow::answer(DrawLife::Answer answer) {
    isAsking_ = false;
    life_.answered(answer, now());
    goOn();
}

void DrawWindow::closeProblem() {
    trouble_.reset();
    life_.forgetProblem();
    tellProblem();
}

void DrawWindow::tellProblem() {
    const std::wstring& path = life_.place();
    // Windows' own app never says which file it is.
    window_.setTitle(mode_ == Mode::Pro && !path.empty() ? folderName(path) : std::wstring(text(mode_ == Mode::Pro ? Text::Draw : Text::AppName)));
    const auto& problem = life_.problem();
    face().showProblem(trouble_ ? std::wstring(text(*trouble_)) : problem ? wordsOf(*problem) : std::wstring{});
}

}  // namespace snip::draw

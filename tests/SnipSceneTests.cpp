#include "Check.h"
#include "view/SnipScene.h"

#include <algorithm>
#include <cstdlib>
#include <string>

using namespace snip;
using namespace snip::view;
using Kind = KeyAction::Kind;
using Do = SnipScene::Wish::Do;
using State = Choosing::State;
using ui::ToolbarButton;

namespace {

ui::Size measure(std::wstring_view words, int fontSize, int width) {
    return {std::min(width, static_cast<int>(words.size()) * fontSize / 2), fontSize * 4 / 3};
}

SnipScene::Facts factsFor(Look look = Look::WithExtras) {
    SnipScene::Facts facts{.screens = {{{0, 0, 1920, 1080}, 96}, {{1920, 0, 5760, 2160}, 192}},
                           .windows = {{{100, 100, 500, 400}}},
                           .pointer = {960, 540},
                           .style = look == Look::LikeWindows ? ui::windowsStyle() : ui::pickedStyle(),
                           .measure = measure};
    applyLook(facts.settings, look);
    return facts;
}

Point middleOf(const SnipScene& scene, ToolbarButton button) {
    const auto found = std::ranges::find(scene.toolbar().buttons, button, &ui::ToolbarLayout::ButtonPlace::button);
    const Rect corner = scene.toolbarPlace();
    const Rect place = found->place.moved(corner.left, corner.top);
    return {(place.left + place.right) / 2, (place.top + place.bottom) / 2};
}

std::optional<SnipScene::Wish> click(SnipScene& scene, ToolbarButton button) {
    scene.moveTo(middleOf(scene, button));
    scene.press();
    CHECK(scene.isButtonPressed());
    return scene.release();
}

ToolbarButton focusOf(const SnipScene& scene) {
    return scene.toolbar().buttons.at(scene.focusedButton().value_or(99)).button;
}

using Shape = SnipScene::Pointer;

const SnipScene::ColorsAround White = [](Point, std::span<std::uint32_t> colors) { std::ranges::fill(colors, 0xFFFFFFU); };

void drawsAnArea() {
    SnipScene scene(factsFor());
    CHECK(scene.guides() == Point(960, 540) && !scene.area() && scene.showsToolbar() && scene.pointerShape() == Shape::OwnCross);
    scene.moveTo({200, 300});
    scene.press();
    CHECK(!scene.showsToolbar());  // it may be in the way
    scene.moveTo({960, 20});       // where the toolbar was
    CHECK(scene.pointerShape() == Shape::OwnCross && scene.guides() == Point(960, 20));
    CHECK(scene.area() == (Rect{200, 20, 960, 300}));
    CHECK(scene.panel(White)->layout.rows.back().valueWords == L"760 x 280");
    CHECK(!scene.release() && scene.state() == State::Done);
    CHECK(scene.area() == (Rect{200, 20, 960, 300}));
}

void theToolbarTakesItsClicks() {
    SnipScene scene(factsFor());
    scene.moveTo(middleOf(scene, ToolbarButton::Window));
    CHECK(scene.pointerShape() == Shape::Arrow && !scene.guides() && !scene.panel(White));
    scene.press();
    scene.moveTo({300, 700});  // away again
    CHECK(!scene.isButtonPressed() && !scene.release());
    CHECK(scene.kind() == SnipKind::Rectangle && scene.state() == State::Open);

    // Thrown against the edge of the screen above it, the mouse still means the button.
    const Point window = middleOf(scene, ToolbarButton::Window);
    scene.moveTo({window.x, 0});
    CHECK(scene.pointerShape() == Shape::Arrow && scene.toolbar().buttons[*scene.hoveredButton()].button == ToolbarButton::Window);
    scene.moveTo({10, 0});
    CHECK(scene.pointerShape() != Shape::Arrow);

    CHECK(!click(scene, ToolbarButton::Window) && scene.kind() == SnipKind::Window);
    CHECK(!scene.area());  // not while the pointer is on the toolbar
    scene.moveTo({150, 150});
    CHECK(scene.area() == (Rect{100, 100, 500, 400}) && !scene.guides());

    const auto menu = click(scene, ToolbarButton::Folder);
    CHECK(menu->what == Do::FolderMenu && menu->below.contains(middleOf(scene, ToolbarButton::Folder)));
    CHECK(click(scene, ToolbarButton::Panel)->what == Do::KeepPanel && !scene.settings().showPanel);
    CHECK(click(scene, ToolbarButton::Delay)->what == Do::DelayMenu && click(scene, ToolbarButton::Delay)->number == 0);
    CHECK(!click(scene, ToolbarButton::Gif) && click(scene, ToolbarButton::Delay)->number == 1);
    CHECK(!click(scene, ToolbarButton::Gif) && click(scene, ToolbarButton::Delay)->number == 0);
    CHECK(click(scene, ToolbarButton::Settings)->what == Do::OpenSettings && scene.state() == State::Open);
    CHECK(scene.pressRight()->what == Do::ToolbarMenu && scene.state() == State::Open);
    CHECK(!click(scene, ToolbarButton::Close) && scene.state() == State::Closed);
    CHECK(!scene.area());  // or the window below would light up as the view fades

    SnipScene whole(factsFor());
    CHECK(!click(whole, ToolbarButton::FullScreen));
    CHECK(whole.state() == State::Done && whole.area() == (Rect{0, 0, 1920, 1080}));

    SnipScene left(factsFor());
    CHECK(!left.pressRight() && left.state() == State::Closed);
}

void choosesForARecording() {
    const auto isChosen = [](const SnipScene& scene, ToolbarButton button) {
        return std::ranges::find(scene.toolbar().buttons, button, &ui::ToolbarLayout::ButtonPlace::button)->isChosen;
    };
    SnipScene scene(factsFor());
    CHECK(!scene.isRecording() && !click(scene, ToolbarButton::Gif) && scene.isRecording());
    CHECK(isChosen(scene, ToolbarButton::Gif) && isChosen(scene, ToolbarButton::Rectangle));
    CHECK(!click(scene, ToolbarButton::Gif) && !scene.isRecording());
    (void)click(scene, ToolbarButton::Gif);
    // Dragging takes an area as always.
    scene.moveTo({600, 600});
    scene.press();
    scene.moveTo({700, 650});
    CHECK(!scene.release() && scene.state() == State::Done && scene.area() == (Rect{600, 600, 700, 650}));

    // A click takes the window under it, where a snip would leave the view.
    auto facts = factsFor();
    facts.isRecording = true;
    SnipScene window(facts);
    window.moveTo({150, 150});
    window.press();
    CHECK(!window.release() && window.state() == State::Done && window.area() == (Rect{100, 100, 500, 400}));

    // A GIF can't have a freeform edge.
    SnipScene freeform(facts);
    CHECK(!click(freeform, ToolbarButton::Freeform) && !freeform.isRecording() && freeform.kind() == SnipKind::Freeform);
    CHECK(!click(freeform, ToolbarButton::Gif) && freeform.isRecording() && freeform.kind() == SnipKind::Rectangle);
}

void keysReachEverything() {
    SnipScene scene(factsFor());
    CHECK((scene.act({.kind = Kind::Folder, .folder = 3}) == SnipScene::Wish{.what = Do::ChooseNumber, .number = 3}));
    CHECK(scene.act({.kind = Kind::ExplorerFolder})->what == Do::ExplorerFolder);
    CHECK(scene.act({.kind = Kind::Panel})->what == Do::KeepPanel && !scene.panel(White));
    CHECK(scene.act({.kind = Kind::Panel})->what == Do::KeepPanel && scene.panel(White));

    CHECK(!scene.act({.kind = Kind::Toolbar}) && focusOf(scene) == ToolbarButton::Rectangle);
    (void)scene.act({.kind = Kind::Left});
    CHECK(focusOf(scene) == ToolbarButton::Close);  // it goes round
    (void)scene.act({.kind = Kind::Panel});
    (void)scene.act({.kind = Kind::Right});
    CHECK(focusOf(scene) == ToolbarButton::Freeform && scene.pointer() == Point(960, 540));
    (void)scene.act({.kind = Kind::Close});  // back to the area, and not out of the view
    CHECK(!scene.focusedButton() && scene.state() == State::Open);

    (void)scene.act({.kind = Kind::Toolbar});
    (void)scene.act({.kind = Kind::Right});
    CHECK(!scene.act({.kind = Kind::Choose}) && scene.kind() == SnipKind::Freeform && !scene.focusedButton());
    (void)scene.act({.kind = Kind::Toolbar});
    CHECK(focusOf(scene) == ToolbarButton::Freeform);  // starts at the one in use
    (void)scene.act({.kind = Kind::Left});
    (void)scene.act({.kind = Kind::Choose});

    // An area with nothing but keys
    (void)scene.act({.kind = Kind::Choose});
    CHECK(!scene.showsToolbar() && !scene.act({.kind = Kind::Toolbar}) && !scene.focusedButton());
    for (int i = 0; i < 10; ++i) {
        (void)scene.act({.kind = Kind::Right, .isRepeat = i > 0});
        (void)scene.act({.kind = Kind::Down, .isRepeat = i > 0});
    }
    CHECK(scene.act({.kind = Kind::Folder, .folder = 0})->what == Do::ChooseNumber);  // also in the middle of it
    (void)scene.act({.kind = Kind::Choose});
    CHECK(scene.state() == State::Done && scene.area()->left == 960 && scene.area()->width() > 10);
    SnipScene closed(factsFor());
    (void)closed.act({.kind = Kind::Close});
    CHECK(closed.state() == State::Closed);
}

void takesTheLastAreaAgain() {
    SnipScene first(factsFor());
    CHECK((first.act({.kind = Kind::Again}) == SnipScene::Wish{.what = Do::SayNoLastArea}) && first.state() == State::Open);  // there was none yet
    const auto note = first.note(L"There's no last area yet.");
    const Rect toolbar = first.toolbarPlace();
    CHECK(note.place.top >= toolbar.bottom && note.place.top < toolbar.bottom + 20 && note.place.width() == note.layout.size.width);
    CHECK(std::abs(note.place.left + note.place.right - toolbar.left - toolbar.right) <= 1);
    auto facts = factsFor();
    facts.last = TakenArea{.area = {100, 200, 300, 260}, .line = {}};
    SnipScene scene(facts);
    (void)scene.act({.kind = Kind::Toolbar});  // wherever the keyboard is
    CHECK(!scene.act({.kind = Kind::Again}) && scene.state() == State::Done && (scene.area() == Rect{100, 200, 300, 260}));
    facts.isRecording = true;
    SnipScene recording(facts);
    CHECK(!recording.act({.kind = Kind::Again}) && recording.isRecording() && recording.state() == State::Done);
    SnipScene drawing(facts);
    drawing.moveTo({500, 500});
    drawing.press();
    CHECK(!drawing.act({.kind = Kind::Again}) && drawing.state() == State::Open);  // that area is wanted now
}

void copiesTheColor() {
    const SnipScene::ColorsAround colors = [](Point at, std::span<std::uint32_t> all) {
        std::ranges::fill(all, 0xFFFFFFu);
        all[all.size() / 2] = at.x == 700 ? 0x1A2B3Cu : 0u;
    };
    SnipScene scene(factsFor());
    scene.moveTo({700, 600});
    CHECK((scene.copyColor(colors) == SnipScene::Wish{.what = Do::CopyColor, .number = 0x1A2B3C}) && scene.state() == State::Closed);
    CHECK(ui::colorWords(look::rgb(0x1A2B3C)) == L"#1A2B3C" && ui::colorWords(look::rgb(0)) == L"#000000");

    // Never one that nobody sees.
    SnipScene early(factsFor());
    CHECK(!early.copyColor({}) && early.state() == State::Open);
    auto facts = factsFor();
    facts.settings.panelColor = false;
    SnipScene without(facts);
    CHECK(!without.copyColor(colors) && without.state() == State::Open);
    SnipScene hidden(factsFor());
    (void)hidden.act({.kind = Kind::Panel});
    CHECK(!hidden.copyColor(colors));
    SnipScene like(factsFor(Look::LikeWindows));
    CHECK(!like.copyColor(colors));
    auto small = factsFor();
    small.settings.panelMinimal = true;
    SnipScene minimal(small);
    CHECK(minimal.panel(colors) && !minimal.copyColor(colors));
    SnipScene onToolbar(factsFor());
    onToolbar.moveTo({960, 20});
    CHECK(!onToolbar.copyColor(colors));
}

void showsOnlyTwoLinesIfAsked() {
    auto facts = factsFor();
    facts.settings.panelMinimal = true;
    SnipScene scene(facts);
    scene.moveTo({700, 600});
    const auto dimmed = scene.panel(White);
    CHECK(dimmed->layout.isMinimal && !dimmed->layout.isOnBright);
    CHECK(dimmed->place.left == 709 && dimmed->place.top == 607);  // with their edge
    // From the lower right to the upper left they lie on the area itself.
    scene.press();
    scene.moveTo({400, 300});
    CHECK(scene.panel(White)->layout.isOnBright);
    const SnipScene::ColorsAround night = [](Point, std::span<std::uint32_t> all) { std::ranges::fill(all, 0x101030u); };
    CHECK(!scene.panel(night)->layout.isOnBright);
    scene.moveTo({900, 800});  // and here beside it
    CHECK(!scene.panel(White)->layout.isOnBright);
    scene.moveTo({1915, 1075});
    const Rect corner = scene.panel(White)->place;
    CHECK(corner.right == 1915 - 9 && corner.bottom == 1075 - 7);
    (void)scene.act({.kind = Kind::Panel});
    CHECK(!scene.panel(White));  // Tab, as with the full one
}

void namesEverythingWithF1() {
    SnipScene scene(factsFor());
    CHECK(!scene.help());
    CHECK(!scene.act({.kind = Kind::Help}) && scene.help());
    scene.moveTo({300, 700});
    CHECK(scene.help() && scene.guides());  // while someone looks for what they need
    (void)scene.act({.kind = Kind::Help});
    CHECK(!scene.help());

    // Whatever comes next takes it away, and does what it always does.
    (void)scene.act({.kind = Kind::Help});
    CHECK(scene.act({.kind = Kind::Folder, .folder = 2})->number == 2 && !scene.help());
    (void)scene.act({.kind = Kind::Help});
    CHECK(click(scene, ToolbarButton::Folder)->what == Do::FolderMenu && !scene.help());
    (void)scene.act({.kind = Kind::Help});
    scene.moveTo({300, 700});
    scene.press();
    scene.moveTo({400, 800});
    CHECK(!scene.help() && scene.area() == (Rect{300, 700, 400, 800}));
    CHECK(!scene.act({.kind = Kind::Help}) && !scene.help());  // it would lie over what is chosen now
    CHECK(!scene.release() && scene.state() == State::Done);

    SnipScene closed(factsFor());
    (void)closed.act({.kind = Kind::Help});
    (void)closed.act({.kind = Kind::Close});
    CHECK(closed.state() == State::Closed);  // as it says beside that button

    // Only keys that do something
    const auto hasColor = [](const SnipScene& of) {
        const auto keys = of.helpKeys();
        return std::ranges::any_of(keys, [](const ui::KeyMeaning& each) { return each.key == L"C"; });
    };
    SnipScene other(factsFor());
    CHECK(hasColor(other));
    (void)other.act({.kind = Kind::Panel});
    CHECK(!hasColor(other));
    auto facts = factsFor();
    facts.settings.panelMinimal = true;
    CHECK(!hasColor(SnipScene(facts)));
    // In the look of Windows too, as all of these keys. It has a few names less.
    SnipScene like(factsFor(Look::LikeWindows));
    CHECK(!like.act({.kind = Kind::Help}) && like.help() && !hasColor(like));
}

void offersAFolder() {
    using Part = ui::TipLayout::Part;
    const auto offered = [] {
        SnipScene scene(factsFor());
        scene.offerFolder();
        CHECK(scene.tip().has_value());
        return scene;
    };
    const auto partOf = [](const SnipScene& scene, Part part) {
        const ui::TipLayout& tip = *scene.tip();
        const Rect place = (part == Part::Button ? tip.button : tip.close).moved(tip.place.left, tip.place.top);
        return Point{(place.left + place.right) / 2, (place.top + place.bottom) / 2};
    };
    // Below its button, and nothing of the area shows through
    SnipScene scene = offered();
    const ui::TipLayout tip = *scene.tip();
    CHECK(tip.place.left + tip.beak.x == middleOf(scene, ToolbarButton::Folder).x && tip.place.top == scene.toolbarPlace().bottom);
    const Point onWords{tip.place.left + 40, tip.place.top + 60};
    scene.moveTo(onWords);
    CHECK(scene.pointerShape() == Shape::Arrow && !scene.guides() && !scene.panel(White) && !scene.hoveredPart());

    // A click on it isn't one on what lies below it, which would close the view.
    scene.press();
    CHECK(!scene.release() && scene.tip() && scene.state() == State::Open);
    CHECK(!scene.pressRight() && scene.tip() && scene.state() == State::Open);
    // But a drag is a drag.
    scene.press();
    scene.moveTo({onWords.x + 2, onWords.y});
    CHECK(scene.tip().has_value());
    scene.moveTo({onWords.x + 200, onWords.y + 300});
    CHECK(!scene.tip() && scene.area() == (Rect{onWords.x, onWords.y, onWords.x + 200, onWords.y + 300}));
    CHECK(!scene.release() && scene.state() == State::Done);

    SnipScene used = offered();
    used.moveTo(partOf(used, Part::Button));
    CHECK(used.hoveredPart() == Part::Button);
    used.press();
    CHECK(used.isPartPressed());
    used.moveTo(onWords);
    CHECK(!used.isPartPressed() && !used.release() && used.tip());  // moving away takes it back
    used.moveTo(partOf(used, Part::Button));
    used.press();
    CHECK((used.release() == SnipScene::Wish{.what = Do::ChooseFolder}) && !used.tip() && used.state() == State::Open);

    SnipScene closed = offered();
    closed.moveTo(partOf(closed, Part::Close));
    closed.press();
    CHECK(!closed.release() && !closed.tip() && closed.state() == State::Open);

    // Everything else goes first.
    SnipScene pressed = offered();
    CHECK(pressed.act({.kind = Kind::Folder, .folder = 1}) && !pressed.tip());
    SnipScene chosen = offered();
    chosen.setFolder(L"Client work");
    CHECK(!chosen.tip());
    SnipScene dragged = offered();
    dragged.moveTo({300, 700});
    dragged.press();
    CHECK(!dragged.tip() && !dragged.showsToolbar());
    dragged.offerFolder();
    CHECK(!dragged.tip());
    SnipScene helped(factsFor());
    (void)helped.act({.kind = Kind::Help});
    helped.offerFolder();
    CHECK(!helped.tip());
    auto facts = factsFor();
    facts.settings.folderButton = false;
    SnipScene without(facts);
    without.offerFolder();
    CHECK(!without.tip());

    // In the middle of choosing a window it is in the way, and not a window.
    SnipScene window = offered();
    (void)window.pressButton(2);
    window.offerFolder();
    window.moveTo(onWords);
    window.press();
    window.moveTo({onWords.x + 50, onWords.y});
    CHECK(!window.release() && window.state() == State::Open && window.tip());
}

void likeWindowsHasNoExtras() {
    SnipScene scene(factsFor(Look::LikeWindows));
    CHECK(!scene.guides() && !scene.panel(White) && scene.toolbar().buttons.size() == 5);
    CHECK(scene.pointerShape() == Shape::WindowsCross && scene.toolbarPlace() == (Rect{840, 1, 1081, 49}));  // where Windows has its own
    CHECK(!scene.act({.kind = Kind::Panel}));  // Tab goes to the toolbar
    CHECK(focusOf(scene) == ToolbarButton::Rectangle && !scene.settings().showPanel);
}

void followsTheFolder() {
    SnipScene scene(factsFor(Look::LikeWindows));
    const Rect before = scene.toolbarPlace();
    (void)scene.act({.kind = Kind::Toolbar});
    (void)scene.act({.kind = Kind::Left});
    scene.setFolder(L"Client work");
    CHECK(focusOf(scene) == ToolbarButton::Close);  // which is further to the right now
    CHECK(scene.toolbarPlace().width() > before.width());
    const Rect after = scene.toolbarPlace();
    CHECK(std::abs(after.left + after.right - before.left - before.right) <= 1);  // still in the middle
    (void)scene.act({.kind = Kind::Left});
    CHECK(focusOf(scene) == ToolbarButton::Folder);
    scene.setFolder({});
    CHECK(focusOf(scene) == ToolbarButton::Rectangle && scene.toolbarPlace() == before);
}

void fitsEachScreen() {
    auto facts = factsFor();
    facts.pointer = {3000, 1000};
    SnipScene scene(facts);
    const Rect bar = scene.toolbarPlace();
    CHECK(bar.left > 1920 && bar.top == 2 && bar.height() == 96);  // twice as large there
    const auto large = scene.panel(White);
    scene.moveTo({500, 500});
    const auto small = scene.panel(White);
    CHECK(large->place.width() > small->place.width() * 3 / 2);
    CHECK(small->place.left == 520 && small->place.top == 520);
    CHECK(scene.toolbarPlace() == bar);  // it stays where it was opened

    for (const Point at : {Point{0, 0}, Point{1919, 1079}, Point{1920, 0}, Point{5759, 2159}, Point{5759, 0}}) {
        scene.moveTo(at);
        const Rect screen = at.x < 1920 ? Rect{0, 0, 1920, 1080} : Rect{1920, 0, 5760, 2160};
        const auto panel = scene.panel(White);
        CHECK(panel && panel->place.intersected(screen) == panel->place && !panel->place.contains(at));
    }
    CHECK(!scene.panel({}));  // nothing that isn't known yet

    // The size comes with the first move of a drag. The panel gets higher by it and stays where it is, also
    // where it stands above the pointer.
    for (const Point at : {Point{500, 500}, Point{500, 1000}}) {
        scene.moveTo(at);
        const auto before = scene.panel(White);
        CHECK((before->place.bottom < at.y) == (at.y == 1000));
        scene.press();
        CHECK(!scene.area() || !scene.area()->empty());
        scene.moveTo({at.x + 1, at.y + 1});
        const auto during = scene.panel(White);
        CHECK(during->layout.rows.size() == before->layout.rows.size() + 1);
        CHECK(during->place.top == before->place.top + 1 && during->place.left == before->place.left + 1);
        CHECK(during->place.bottom == before->place.bottom + 1 + before->layout.comes && during->place.intersected({0, 0, 1920, 1080}) == during->place);
        CHECK((during->place.bottom < at.y) == (at.y == 1000));
        (void)scene.pressRight();
        scene = SnipScene(facts);
    }

    facts.settings.panelInCorner = true;
    SnipScene corner(facts);
    CHECK(corner.panel(White)->place.right == 5760 - 32);
}

}  // namespace

int main() {
    drawsAnArea();
    theToolbarTakesItsClicks();
    choosesForARecording();
    keysReachEverything();
    takesTheLastAreaAgain();
    copiesTheColor();
    showsOnlyTwoLinesIfAsked();
    namesEverythingWithF1();
    offersAFolder();
    likeWindowsHasNoExtras();
    followsTheFolder();
    fitsEachScreen();
    return snip::test::checkResult();
}

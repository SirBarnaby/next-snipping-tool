#include "Check.h"
#include "GifSamples.h"
#include "MarkSamples.h"
#include "core/Number.h"
#include "core/RecordingNumber.h"
#include "recorder/FrameRenderer.h"
#include "recorder/PixelPacker.h"
#include "recorder/editor/HandOver.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <random>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <variant>
#include <vector>

using namespace snip::test;
using namespace snip::recorder;
using namespace snip::recorder::editor;
using snip::Image;

namespace {

using Bytes = std::vector<std::byte>;

// A file with the pictures, in memory. Small blocks, so that some tiles lie near its end.
class OneBlock final : public BlockSource {
public:
    explicit OneBlock(std::span<std::byte> room) : room_(room) {}
    std::span<std::byte> newBlock() override {
        if (used_) {
            throw std::bad_alloc();
        }
        used_ = true;
        return room_;
    }

private:
    std::span<std::byte> room_;
    bool used_ = false;
};

struct Handed {
    Bytes file = Bytes(BlockSource::BlockSize / 8);
    Recording recording;
    Bytes list;
};

// What an editor has made of it.
struct HandedBack {
    Bytes file = Bytes(BlockSource::BlockSize / 8);  // only its own pictures
    Recording recording;                             // as it was in that editor
    Bytes list;
};

// Noise, flat parts, a pointer, frames that share a picture, a crop and a size.
Handed handOver() {
    Handed handed;
    Random random(8);
    Clip& clip = handed.recording.clip;
    clip.store = std::make_shared<PictureStore>(100, 70, std::make_unique<OneBlock>(handed.file));
    Image image = paint(100, 70, [&](std::uint32_t x, std::uint32_t y) -> Rgb {
        return x < 20 ? random.color() : (x / 9 + y / 7) * 0x10203;
    });
    const auto pointer = whiteSquare(5);
    for (int i = 0; i < 6; ++i) {
        if (i % 2 == 0) {
            setColor(image, random.below(100 * 70), random.color());
            setColor(image, 45, 40, static_cast<Rgb>(i + 1));  // where the brush goes later
        }
        const bool repeats = i % 2 != 0;
        clip.frames.push_back(
            {.picture = repeats ? clip.frames.back().picture
                                : std::make_shared<const StoredPicture>(clip.store->add(image)),
             .pointer = i == 3 ? PointerPlace{} : PointerPlace{.shape = pointer, .left = i * 9 - 10, .top = 40},
             .delay = Hundredths{2 + i}});
    }
    clip.view.crop = {.left = 3, .top = 5, .right = 95, .bottom = 66};
    clip.view.isSharp = true;
    clip.view.colors = {.mode = snip::recorder::ColorMode::Grayscale, .most = 40, .dithering = snip::recorder::Dithering::Pattern,
                        .amount = 30, .ignored = 3, .brightness = -7, .contrast = 8, .saturation = 9, .hue = -170};
    clip.view.resize({.width = 70, .height = 80});
    clip.playsBackAndForth = true;
    clip.repeats = 3;
    clip.speed = 150;
    clip.hides = true;
    handed.recording.gifBytes = 123'456'789'012;
    handed.recording.frameBytes = {1000, 0, 50'000'000'000, 3, 4, 5};
    handed.recording.number = 42;
    handed.recording.saved = {.place = L"C:\\Client work\\Recording 2026-12-22 211529.gif", .stamp = 1234567890123};
    handed.list = packRecording(handed.recording, [&](const std::byte* tile) {
        return static_cast<std::uint64_t>(tile - handed.file.data());
    });
    return handed;
}

Recording unpack(const Bytes& list, std::span<const std::byte> file) {
    return unpackRecording(list, file, std::make_unique<HeapBlocks>());
}

bool sameFrames(const Clip& one, const Clip& other) {
    FrameRenderer first(one);
    FrameRenderer second(other);
    return std::ranges::equal(one.frames, other.frames, [&](const ClipFrame& a, const ClipFrame& b) {
        return a.delay == b.delay && sameColors(first.render(a), second.render(b));
    });
}

Bytes packBack(const Recording& recording, const Bytes& recorded, const Bytes& own) {
    return packEdited(recording.clip, *recording.edited, recording.gifBytes, recording.frameBytes, [&](const std::byte* tile) {
        const bool isOwn = tile >= own.data() && tile < own.data() + own.size();
        return static_cast<std::uint64_t>(tile - (isOwn ? own : recorded).data()) | (isOwn ? InEditedFile : 0);
    });
}

// The next editor opens it, with what one before has left if there was one.
HandedBack openAgain(const Handed& handed, const HandedBack* before) {
    HandedBack editor;
    editor.recording = unpackRecording(handed.list, handed.file, std::make_unique<OneBlock>(editor.file));
    if (before) {
        unpackEdited(editor.recording, before->list, handed.file, before->file);
    }
    return editor;
}

void freezeIn(HandedBack& editor, snip::recorder::Mask::Point from, snip::recorder::Mask::Point to) {
    Clip clip = editor.recording.latest();
    snip::recorder::Mask mask(100, 70);
    mask.paint(from, to, 9);
    clip.freeze({.first = 1, .count = clip.frames.size() - 1}, mask);
    editor.recording.edited = std::move(clip);
}

// One of each kind.
void addMarks(Clip& clip) {
    namespace marks = snip::marks;
    const std::vector<marks::InkSpot> spots{{.x = 1.5f, .y = 2, .pressure = 0.25f, .tiltX = 3, .tiltY = 4, .time = 5}, {.x = 30, .y = 31}};
    const std::variant<marks::Ink, marks::Shape, marks::Words, marks::Step, marks::Photo> kinds[] = {
        marks::Ink{.spots = std::make_shared<const std::vector<marks::InkSpot>>(spots),
                   .pen = {.kind = marks::Pen::Kind::Highlighter, .isSquare = true, .width = 7, .height = 8, .tilt = {.across1 = 2}, .pencilOpacity = 0.5f},
                   .shift = {.byX = 9}},
        marks::Shape{.kind = marks::Shape::Kind::Arrow, .from = {-3, 5}, .to = {40, 50}},
        marks::Words{.at = {20, 20}, .text = L"Click h\u00E4r", .room = 60, .taken = {.width = 40, .height = 12}}, marks::Step{.at = {60, 30}, .number = 12},
        marks::Photo{.picture = std::make_shared<const snip::Image>(snip::test::plain(7, 5, 0xABCDEF)), .place = {-4, 6, 24, 16}, .turns = 3}};
    marks::MarkId id = 0;
    for (const auto& what : kinds) {
        ++id;
        snip::recorder::ClipMark mark = markAt(id, {static_cast<int>(id) * 12, 10, static_cast<int>(id) * 12 + 9, 30}, 0x80800000 + id * 9, id == 1 ? std::optional(0xFFFF00U) : std::nullopt);
        mark.mark.style = {.color = id, .fill = id % 2 == 0 ? std::optional(id * 2) : std::nullopt, .opacity = 50, .width = 3, .corner = 2};
        mark.mark.what = what;
        const snip::recorder::FrameRange frames{.first = id % 2, .count = 2};
        clip.addMark(std::move(mark), std::span(&frames, 1));
    }
}

// Two frames are gone, a part is frozen, some things lie over it, and it is smaller and slower.
HandedBack handBack(const Handed& handed) {
    HandedBack editor = openAgain(handed, nullptr);
    editor.recording.edited = editor.recording.clip;
    editor.recording.edited->remove({.first = 1});
    editor.recording.edited->remove({.first = 3});
    freezeIn(editor, {10, 20}, {80, 60});
    editor.recording.edited->setDelay({.first = 0}, Hundredths{33});
    addMarks(*editor.recording.edited);
    editor.recording.edited->view.scaleTo(50);
    editor.recording.edited->playsBackAndForth = false;
    editor.recording.edited->hides = false;
    editor.recording.gifBytes = 4321;
    editor.recording.frameBytes = {4000, 100, 200, 0};
    editor.list = packBack(editor.recording, handed.file, editor.file);
    return editor;
}

void arrivesAsItWas() {
    const Handed handed = handOver();
    const Clip& sent = handed.recording.clip;
    Recording got = unpack(handed.list, handed.file);
    CHECK(got.gifBytes == handed.recording.gifBytes && got.number == 42 && got.saved == handed.recording.saved);
    CHECK(got.frameBytes == handed.recording.frameBytes && got.clip.speed == 150);
    CHECK(got.clip.view == sent.view && got.clip.playsBackAndForth && got.clip.repeats == 3 && got.clip.hides && got.clip.frames.size() == sent.frames.size());
    FrameRenderer before(sent);
    FrameRenderer after(got.clip);
    for (std::size_t i = 0; i < sent.frames.size(); ++i) {
        CHECK(got.clip.frames[i].delay == sent.frames[i].delay);
        CHECK(sameColors(after.render(got.clip.frames[i]), before.render(sent.frames[i])));
    }
    CHECK(got.clip.frames[1].picture == got.clip.frames[0].picture);  // still shared
    CHECK(handed.list.size() < 4000 + 29 * 6);  // pictures that hardly differ take hardly any room

    // It can be edited there, and new pictures go into memory of its own.
    const Clip original = got.clip;
    snip::recorder::Mask mask(100, 70);
    mask.paint({10, 20}, {80, 60}, 30);
    got.clip.freeze({.first = 1, .count = 5}, mask);
    CHECK(got.clip != original);
    const Bytes untouched = handOver().file;
    CHECK(handed.file == untouched);
}

void editingGoesOnWhereItWasLeft() {
    const Handed handed = handOver();
    const HandedBack first = handBack(handed);
    const Clip& left = *first.recording.edited;
    const HandedBack second = openAgain(handed, &first);
    const Recording& got = second.recording;
    CHECK(got.edited && got.gifBytes == 4321 && got.number == 42 && got.saved == handed.recording.saved);
    CHECK((got.frameBytes == std::vector<std::uint64_t>{4000, 100, 200, 0}));
    CHECK(sameFrames(got.clip, handed.recording.clip) && sameFrames(*got.edited, left) && left.frames.size() == 4);
    CHECK(got.edited->view == left.view && !got.edited->playsBackAndForth && !got.edited->hides && &got.latest() == &*got.edited);
    CHECK(got.edited->marks.size() == 5 && std::ranges::equal(std::span(got.edited->marks).subspan(1, 3), std::span(left.marks).subspan(1, 3)));
    const auto photoOf = [](const Clip& clip) { return std::get<snip::marks::Photo>(clip.marks[4].mark.what); };
    CHECK(photoOf(*got.edited).place == photoOf(left).place && photoOf(*got.edited).turns == 3);
    CHECK(photoOf(*got.edited).picture->width() == 7 && std::ranges::equal(photoOf(*got.edited).picture->pixels(), photoOf(left).picture->pixels()));
    const auto inkOf = [](const Clip& clip) { return std::get<snip::marks::Ink>(clip.marks[0].mark.what); };
    CHECK(inkOf(*got.edited).pen == inkOf(left).pen && inkOf(*got.edited).shift == inkOf(left).shift && inkOf(*got.edited).spots->size() == 2);
    CHECK(inkOf(*got.edited).spots->front().time == 5 && inkOf(*got.edited).spots->front().pressure == 0.25f);
    CHECK(got.edited->framesWith(3) == left.framesWith(3) && got.edited->framesWith(4) == left.framesWith(4));
    // What wasn't changed is the very same, so it takes no room, and undoing shows only what differs.
    CHECK(got.edited->store == got.clip.store && got.edited->frames[0].picture == got.clip.frames[0].picture);
    CHECK(got.edited->frames[0].pointer.shape == got.clip.frames[0].pointer.shape);

    // The file of the first editor isn't needed any more once the second one has it open.
    const auto usedBy = [](const HandedBack& editor) { return editor.recording.clip.store->bytesUsed(); };
    CHECK(usedBy(first) > 0 && usedBy(second) == usedBy(first));
}

// Each editor has a file of its own, and what it hands back needs only that and the recording.
void everyEditorLeavesOneFile() {
    const Handed handed = handOver();
    HandedBack before = handBack(handed);
    for (int i = 0; i < 4; ++i) {
        HandedBack next = openAgain(handed, &before);
        std::ranges::fill(before.file, std::byte{0xEE});  // as if it were gone
        const double x = 90 - i * 9;
        freezeIn(next, {x, 5}, {x, 60});
        next.list = packBack(next.recording, handed.file, next.file);
        const HandedBack seen = openAgain(handed, &next);
        CHECK(sameFrames(*seen.recording.edited, *next.recording.edited));
        CHECK(sameFrames(seen.recording.clip, handed.recording.clip));
        before = std::move(next);
        CHECK(before.list == packBack(before.recording, handed.file, before.file));
    }
}

// Everything was undone and saved. That is no edit, so there is nothing to undo.
void undoneIsAsRecorded() {
    const Handed handed = handOver();
    HandedBack editor = openAgain(handed, nullptr);
    editor.recording.edited = editor.recording.clip;
    editor.list = packBack(editor.recording, handed.file, editor.file);
    const HandedBack next = openAgain(handed, &editor);
    CHECK(next.recording.edited && *next.recording.edited == next.recording.clip);
    CHECK(editor.list.size() < 34 * 6 + 100 && next.recording.clip.store->bytesUsed() == 0);
}

void draw(const Clip& clip) {
    FrameRenderer renderer(clip);
    for (const ClipFrame& frame : clip.frames) {
        (void)renderer.render(frame);
    }
    (void)clip.length();
}

// Whatever comes out, all of it can be drawn. Nothing else is asked of a damaged list.
bool canBeUsed(const Bytes& list, std::span<const std::byte> file) {
    try {
        draw(unpack(list, file).clip);
        return true;
    } catch (const ListError&) {
        return false;
    }
}

// The same for what an editor handed back. If it is refused, the recording is as it was.
bool canGoOn(const Handed& handed, const Bytes& list, std::span<const std::byte> file) {
    Recording recording = unpack(handed.list, handed.file);
    try {
        unpackEdited(recording, list, handed.file, file);
        draw(*recording.edited);
        return true;
    } catch (const ListError&) {
        CHECK(!recording.edited && recording.gifBytes == handed.recording.gifBytes);
        return false;
    }
}

void refusesACutOffList() {
    const Handed handed = handOver();
    for (std::size_t length = 0; length < handed.list.size(); ++length) {
        const Bytes cut(handed.list.begin(), handed.list.begin() + static_cast<std::ptrdiff_t>(length));
        CHECK(!canBeUsed(cut, handed.file));
    }
    Bytes longer = handed.list;
    longer.push_back(std::byte{0});
    CHECK(!canBeUsed(longer, handed.file));

    const HandedBack back = handBack(handed);
    for (std::size_t length = 0; length < back.list.size(); ++length) {
        const Bytes cut(back.list.begin(), back.list.begin() + static_cast<std::ptrdiff_t>(length));
        CHECK(!canGoOn(handed, cut, back.file));
    }
    longer = back.list;
    longer.push_back(std::byte{0});
    CHECK(canGoOn(handed, back.list, back.file) && !canGoOn(handed, longer, back.file));
    Recording wrong = back.recording;
    wrong.frameBytes.pop_back();  // or somebody would look for one that isn't there
    CHECK(!canGoOn(handed, packBack(wrong, handed.file, back.file), back.file));
    CHECK(!canGoOn(handed, handed.list, back.file) && !canBeUsed(back.list, handed.file));  // one for the other
}

// Damages a list in many ways, and some of each have to be usable and refused.
void damage(const Bytes& list, const std::function<bool(const Bytes&)>& isUsed) {
    std::mt19937 numbers(6);
    int used = 0;
    int refused = 0;
    for (std::size_t at = 0; at < list.size(); ++at) {
        for (const unsigned value : {0U, 1U, 0xFFU}) {
            Bytes damaged = list;
            damaged[at] = static_cast<std::byte>(value);
            ++(isUsed(damaged) ? used : refused);
        }
    }
    for (int round = 0; round < 1500; ++round) {
        Bytes damaged = list;
        for (unsigned i = 0; i <= numbers() % 6; ++i) {
            const std::size_t at = numbers() % (damaged.size() - 4);
            const auto value = static_cast<std::uint32_t>(numbers() % 3 == 0 ? numbers() : numbers() % 300);
            std::memcpy(&damaged[at], &value, sizeof value);
        }
        ++(isUsed(damaged) ? used : refused);
    }
    CHECK(used > 100 && refused > 100);
}

void standsAnyDamage() {
    const Handed handed = handOver();
    damage(handed.list, [&](const Bytes& list) { return canBeUsed(list, handed.file); });
    const HandedBack back = handBack(handed);
    damage(back.list, [&](const Bytes& list) { return canGoOn(handed, list, back.file); });
}

// The places of the tiles are right in form, but there is something else, or nothing but noise.
void standsWrongPlacesInTheFile() {
    const Handed handed = handOver();
    std::mt19937 numbers(7);
    Bytes noise(handed.file.size());
    std::ranges::generate(noise, [&] { return static_cast<std::byte>(numbers() & 0xFF); });
    CHECK(canBeUsed(handed.list, noise));

    for (int round = 0; round < 200; ++round) {
        const Bytes list = packRecording(handed.recording, [&](const std::byte*) {
            return std::uint64_t{numbers()} % handed.file.size();
        });
        (void)canBeUsed(list, handed.file);
        (void)canBeUsed(list, noise);
    }

    const HandedBack back = handBack(handed);
    CHECK(canGoOn(handed, back.list, noise));
    for (int round = 0; round < 200; ++round) {
        const Bytes list = packEdited(back.recording.clip, *back.recording.edited, 1, {}, [&](const std::byte*) {
            return std::uint64_t{numbers()} % handed.file.size() | (numbers() % 2 == 0 ? InEditedFile : 0);
        });
        (void)canGoOn(handed, list, back.file);
        (void)canGoOn(handed, list, noise);
    }
}

// The file ends in the middle of its last tiles.
void neverReadsPastTheEndOfTheFile() {
    const Handed handed = handOver();
    const auto used = static_cast<std::size_t>(handed.recording.clip.store->bytesUsed());
    CHECK(canBeUsed(handed.list, std::span(handed.file).first(used)));
    CHECK(!canBeUsed(handed.list, std::span(handed.file).first(used - 1)));
    CHECK(!canBeUsed(handed.list, {}));
    const HandedBack back = handBack(handed);
    const auto own = static_cast<std::size_t>(back.recording.clip.store->bytesUsed());
    CHECK(canGoOn(handed, back.list, std::span(back.file).first(own)));
    CHECK(!canGoOn(handed, back.list, std::span(back.file).first(own - 1)) && !canGoOn(handed, back.list, {}));

    std::mt19937 numbers(5);
    for (int round = 0; round < 3000; ++round) {
        Bytes packed(numbers() % 60);
        std::ranges::generate(packed, [&] { return static_cast<std::byte>(numbers() & 0xFF); });
        // How far unpacking really reads, seen by what is behind it.
        const std::size_t pixels = 1 + numbers() % 40;
        Bytes roomy = packed;
        roomy.resize(packed.size() + pixels * MostBytesPerPixel, std::byte{0});
        if (const auto size = packedSize(packed, pixels)) {
            CHECK(*size <= packed.size() && packedSize(std::span(packed).first(*size), pixels) == size);
            CHECK(*size == 0 || !packedSize(std::span(packed).first(*size - 1), pixels));
            Bytes first(pixels * Image::BytesPerPixel);
            Bytes second(pixels * Image::BytesPerPixel);
            unpackPixels(roomy.data(), first);
            std::fill(roomy.begin() + static_cast<std::ptrdiff_t>(packed.size()), roomy.end(), std::byte{0xAB});
            unpackPixels(roomy.data(), second);
            CHECK(first == second);
        } else {
            CHECK(!packedSize(std::span(roomy).first(packed.size()), pixels));
        }
    }
}

// The editor is started with the number in its words.
void numbersCanBeWrittenAndRead() {
    std::set<std::uint64_t> seen;
    for (int i = 0; i < 1000; ++i) {
        const std::uint64_t number = snip::newRecordingNumber();
        CHECK(snip::readNumber(std::to_wstring(number)) == number && seen.insert(number).second);
    }
}

}  // namespace

int main() {
    numbersCanBeWrittenAndRead();
    arrivesAsItWas();
    editingGoesOnWhereItWasLeft();
    everyEditorLeavesOneFile();
    undoneIsAsRecorded();
    refusesACutOffList();
    standsAnyDamage();
    standsWrongPlacesInTheFile();
    neverReadsPastTheEndOfTheFile();
    return checkResult();
}

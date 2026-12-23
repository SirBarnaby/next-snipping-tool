#include "Check.h"
#include "GifSamples.h"
#include "core/Number.h"
#include "recorder/FrameRenderer.h"
#include "recorder/PixelPacker.h"
#include "recorder/RecordingNumber.h"
#include "recorder/editor/HandOver.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <random>
#include <set>
#include <span>
#include <string>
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
    clip.view = {.crop = {.left = 3, .top = 5, .right = 95, .bottom = 66}, .percent = 75, .showsPointer = true};
    clip.playsBackAndForth = true;
    handed.recording.gifBytes = 123'456'789'012;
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

void arrivesAsItWas() {
    const Handed handed = handOver();
    const Clip& sent = handed.recording.clip;
    Recording got = unpack(handed.list, handed.file);
    CHECK(got.gifBytes == handed.recording.gifBytes && got.number == 42 && got.saved == handed.recording.saved);
    CHECK(got.clip.view == sent.view && got.clip.playsBackAndForth && got.clip.frames.size() == sent.frames.size());
    FrameRenderer before(sent);
    FrameRenderer after(got.clip);
    for (std::size_t i = 0; i < sent.frames.size(); ++i) {
        CHECK(got.clip.frames[i].delay == sent.frames[i].delay);
        CHECK(sameColors(after.render(got.clip.frames[i]), before.render(sent.frames[i])));
    }
    CHECK(got.clip.frames[1].picture == got.clip.frames[0].picture);  // still shared
    CHECK(handed.list.size() < 4000 + 25 * 6);  // pictures that hardly differ take hardly any room

    // It can be edited there, and new pictures go into memory of its own.
    const Clip original = got.clip;
    snip::recorder::Mask mask(100, 70);
    mask.paint({10, 20}, {80, 60}, 30);
    got.clip.freeze({.first = 1, .count = 5}, mask);
    CHECK(got.clip != original);
    const Bytes untouched = handOver().file;
    CHECK(handed.file == untouched);
}

// Whatever comes out, all of it can be drawn. Nothing else is asked of a damaged list.
bool canBeUsed(const Bytes& list, std::span<const std::byte> file) {
    try {
        const Recording got = unpack(list, file);
        FrameRenderer renderer(got.clip);
        for (const ClipFrame& frame : got.clip.frames) {
            (void)renderer.render(frame);
        }
        (void)got.clip.length();
        return true;
    } catch (const ListError&) {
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
}

void standsAnyDamage() {
    const Handed handed = handOver();
    std::mt19937 numbers(6);
    int used = 0;
    int refused = 0;
    for (std::size_t at = 0; at < handed.list.size(); ++at) {
        for (const unsigned value : {0U, 1U, 0xFFU}) {
            Bytes damaged = handed.list;
            damaged[at] = static_cast<std::byte>(value);
            ++(canBeUsed(damaged, handed.file) ? used : refused);
        }
    }
    for (int round = 0; round < 1500; ++round) {
        Bytes damaged = handed.list;
        for (unsigned i = 0; i <= numbers() % 6; ++i) {
            const std::size_t at = numbers() % (damaged.size() - 4);
            const auto value = static_cast<std::uint32_t>(numbers() % 3 == 0 ? numbers() : numbers() % 300);
            std::memcpy(&damaged[at], &value, sizeof value);
        }
        ++(canBeUsed(damaged, handed.file) ? used : refused);
    }
    CHECK(used > 100 && refused > 100);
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
}

// The file ends in the middle of its last tiles.
void neverReadsPastTheEndOfTheFile() {
    const Handed handed = handOver();
    const auto used = static_cast<std::size_t>(handed.recording.clip.store->bytesUsed());
    CHECK(canBeUsed(handed.list, std::span(handed.file).first(used)));
    CHECK(!canBeUsed(handed.list, std::span(handed.file).first(used - 1)));
    CHECK(!canBeUsed(handed.list, {}));

    std::mt19937 numbers(5);
    for (int round = 0; round < 3000; ++round) {
        Bytes packed(numbers() % 60);
        std::ranges::generate(packed, [&] { return static_cast<std::byte>(numbers() & 0xFF); });
        // How far unpacking really reads, seen by what is behind it.
        const std::size_t pixels = 1 + numbers() % 40;
        Bytes roomy = packed;
        roomy.resize(packed.size() + pixels * MostBytesPerPixel, std::byte{0});
        const bool holds = holdsPixels(packed, pixels);
        if (holds) {
            Bytes first(pixels * Image::BytesPerPixel);
            Bytes second(pixels * Image::BytesPerPixel);
            unpackPixels(roomy.data(), first);
            std::fill(roomy.begin() + static_cast<std::ptrdiff_t>(packed.size()), roomy.end(), std::byte{0xAB});
            unpackPixels(roomy.data(), second);
            CHECK(first == second);
        } else {
            CHECK(!holdsPixels(std::span(roomy).first(packed.size()), pixels));
        }
    }
}

// The editor is started with the number in its words.
void numbersCanBeWrittenAndRead() {
    std::set<std::uint64_t> seen;
    for (int i = 0; i < 1000; ++i) {
        const std::uint64_t number = newRecordingNumber();
        CHECK(snip::readNumber(std::to_wstring(number)) == number && seen.insert(number).second);
    }
}

}  // namespace

int main() {
    numbersCanBeWrittenAndRead();
    arrivesAsItWas();
    refusesACutOffList();
    standsAnyDamage();
    standsWrongPlacesInTheFile();
    neverReadsPastTheEndOfTheFile();
    return checkResult();
}

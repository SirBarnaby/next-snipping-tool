#include "recorder/editor/HandOver.h"

#include "recorder/PixelPacker.h"
#include "recorder/Pointer.h"
#include "recorder/gif/GifFormat.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <type_traits>
#include <unordered_map>
#include <utility>

namespace snip::recorder::editor {
namespace {

constexpr std::uint32_t Mark = 0x47494E53;  // "SNIG"
constexpr std::uint32_t Version = 1;
constexpr std::uint32_t NoShape = 0xFFFFFFFF;

// More than a day of a whole large screen. A list that asks for more is damaged.
constexpr std::uint64_t MostTilePlaces = std::uint64_t{1} << 28;
constexpr std::uint32_t LargestPointer = 4096;

class Writer {
public:
    template <typename Number>
        requires std::is_arithmetic_v<Number>
    void put(Number number) {
        const auto* const bytes = reinterpret_cast<const std::byte*>(&number);
        out_.insert(out_.end(), bytes, bytes + sizeof number);
    }
    void put(const std::wstring& words) {
        put(static_cast<std::uint32_t>(words.size()));
        for (const wchar_t letter : words) {
            put(static_cast<std::uint32_t>(letter));
        }
    }
    void putCount(std::size_t count) { put(static_cast<std::uint32_t>(count)); }
    [[nodiscard]] std::vector<std::byte> done() { return std::move(out_); }

private:
    std::vector<std::byte> out_;
};

void require(bool condition, const char* what) {
    if (!condition) {
        throw ListError(what);
    }
}

class Reader {
public:
    explicit Reader(std::span<const std::byte> list) : rest_(list) {}

    template <typename Number>
        requires std::is_arithmetic_v<Number>
    [[nodiscard]] Number get() {
        require(rest_.size() >= sizeof(Number), "The list ends too early");
        Number number{};
        std::memcpy(&number, rest_.data(), sizeof number);
        rest_ = rest_.subspan(sizeof number);
        return number;
    }
    // How many things follow that take at least so many bytes each. So a damaged count can't ask
    // for more memory than the list itself has.
    [[nodiscard]] std::size_t getCount(std::size_t bytesEach) {
        const auto count = get<std::uint32_t>();
        require(count <= rest_.size() / bytesEach, "The list says it has more than it has");
        return count;
    }
    [[nodiscard]] std::wstring getWords() {
        std::wstring words(getCount(sizeof(std::uint32_t)), L'\0');
        for (wchar_t& letter : words) {
            const auto value = get<std::uint32_t>();
            require(value != 0 && value <= static_cast<std::uint32_t>(std::numeric_limits<wchar_t>::max()),
                    "A letter that is none");
            letter = static_cast<wchar_t>(value);
        }
        return words;
    }
    [[nodiscard]] bool atEnd() const noexcept { return rest_.empty(); }

private:
    std::span<const std::byte> rest_;
};

// ---- Pictures: for each one, the tiles that differ from the one before ----

constexpr std::size_t BytesPerTile = sizeof(std::uint32_t) + sizeof(std::uint64_t);

void putPicture(Writer& out, const StoredPicture& picture, const StoredPicture& before, const PlaceOf& placeOf) {
    std::vector<std::size_t> changed;
    for (std::size_t i = 0; i < picture.tiles.size(); ++i) {
        if (before.tiles.empty() || picture.tiles[i] != before.tiles[i]) {
            changed.push_back(i);
        }
    }
    out.putCount(changed.size());
    for (const std::size_t tile : changed) {
        out.put(static_cast<std::uint32_t>(tile));
        out.put(placeOf(picture.tiles[tile]));
    }
}

StoredPicture getPicture(Reader& in, const StoredPicture& before, const PictureStore& store,
                         std::span<const std::byte> file) {
    StoredPicture picture = before;
    const std::size_t changes = in.getCount(BytesPerTile);
    for (std::size_t i = 0; i < changes; ++i) {
        const auto tile = in.get<std::uint32_t>();
        const auto place = in.get<std::uint64_t>();
        require(tile < picture.tiles.size(), "A tile outside the picture");
        require(place < file.size(), "A tile outside the file");
        // Whatever is there, unpacking takes no more than this. Only near the end of the file it
        // has to be looked at.
        const std::span<const std::byte> packed = file.subspan(static_cast<std::size_t>(place));
        const std::size_t pixels = store.pixelsInTile(tile);
        require(packed.size() >= pixels * MostBytesPerPixel || holdsPixels(packed, pixels),
                "A tile that goes on after the end of the file");
        picture.tiles[tile] = packed.data();
    }
    require(std::ranges::find(picture.tiles, nullptr) == picture.tiles.end(), "A picture with a hole");
    return picture;
}

// ---- Pointer shapes ----

constexpr std::size_t BytesPerPointerPixel = sizeof(std::uint32_t) + 2;

void putShape(Writer& out, const PointerShape& shape) {
    out.put(shape.width());
    out.putCount(shape.pixels().size());
    for (const PointerShape::Pixel& pixel : shape.pixels()) {
        out.put(pixel.color);
        out.put(pixel.cover);
        out.put(static_cast<std::uint8_t>(pixel.turnsColors));
    }
}

std::shared_ptr<const PointerShape> getShape(Reader& in) {
    const auto width = in.get<std::uint32_t>();
    std::vector<PointerShape::Pixel> pixels(in.getCount(BytesPerPointerPixel));
    require(width > 0 && width <= LargestPointer && !pixels.empty() && pixels.size() % width == 0 &&
                pixels.size() / width <= LargestPointer,
            "A pointer with no shape");
    for (PointerShape::Pixel& pixel : pixels) {
        pixel.color = in.get<std::uint32_t>() & 0x00FFFFFF;
        pixel.cover = in.get<std::uint8_t>();
        pixel.turnsColors = in.get<std::uint8_t>() != 0;
    }
    return std::make_shared<const PointerShape>(PointerShape::fromPixels(width, std::move(pixels)));
}

// ---- Frames ----

constexpr std::size_t BytesPerFrame = 2 * sizeof(std::uint32_t) + 3 * sizeof(std::int32_t);

// Everything that several frames share gets a number, in the order it is first seen.
template <typename Shared>
class Numbers {
public:
    std::uint32_t of(const std::shared_ptr<const Shared>& each) {
        const auto [known, isNew] = numbers_.try_emplace(each.get(), static_cast<std::uint32_t>(all_.size()));
        if (isNew) {
            all_.push_back(each.get());
        }
        return known->second;
    }
    [[nodiscard]] const std::vector<const Shared*>& all() const noexcept { return all_; }

private:
    std::unordered_map<const Shared*, std::uint32_t> numbers_;
    std::vector<const Shared*> all_;
};

View getView(Reader& in, const PictureStore& store) {
    View view;
    view.crop.left = in.get<std::uint32_t>();
    view.crop.top = in.get<std::uint32_t>();
    view.crop.right = in.get<std::uint32_t>();
    view.crop.bottom = in.get<std::uint32_t>();
    view.percent = in.get<std::uint32_t>();
    view.showsPointer = in.get<std::uint8_t>() != 0;
    require(!view.crop.empty() && overlap(view.crop, store.area()) == view.crop, "A crop outside the picture");
    require(view.percent > 0 && view.percent <= 100, "A size that can't be");
    return view;
}

}  // namespace

std::vector<std::byte> packRecording(const Recording& recording, const PlaceOf& placeOf) {
    const Clip& clip = recording.clip;
    Numbers<StoredPicture> pictures;
    Numbers<PointerShape> shapes;
    Writer frames;
    for (const ClipFrame& frame : clip.frames) {
        frames.put(pictures.of(frame.picture));
        frames.put(frame.pointer.shape ? shapes.of(frame.pointer.shape) : NoShape);
        frames.put(static_cast<std::int32_t>(frame.pointer.left));
        frames.put(static_cast<std::int32_t>(frame.pointer.top));
        frames.put(static_cast<std::int32_t>(frame.delay.count()));
    }

    Writer out;
    out.put(Mark);
    out.put(Version);
    out.put(clip.store->width());
    out.put(clip.store->height());
    out.putCount(pictures.all().size());
    StoredPicture before;
    for (const StoredPicture* const picture : pictures.all()) {
        putPicture(out, *picture, before, placeOf);
        before = *picture;
    }
    out.putCount(shapes.all().size());
    for (const PointerShape* const shape : shapes.all()) {
        putShape(out, *shape);
    }
    out.putCount(clip.frames.size());
    const std::vector<std::byte> packedFrames = frames.done();
    for (const std::byte each : packedFrames) {
        out.put(std::to_integer<std::uint8_t>(each));
    }
    out.put(clip.view.crop.left);
    out.put(clip.view.crop.top);
    out.put(clip.view.crop.right);
    out.put(clip.view.crop.bottom);
    out.put(clip.view.percent);
    out.put(static_cast<std::uint8_t>(clip.view.showsPointer));
    out.put(static_cast<std::uint8_t>(clip.playsBackAndForth));
    out.put(recording.gifBytes);
    out.put(recording.number);
    out.put(recording.saved.place);
    out.put(recording.saved.stamp);
    out.put(Mark);
    return out.done();
}

Recording unpackRecording(std::span<const std::byte> list, std::span<const std::byte> pictures,
                          std::unique_ptr<BlockSource> blocks) {
    Reader in(list);
    require(in.get<std::uint32_t>() == Mark, "Not a recording");
    require(in.get<std::uint32_t>() == Version, "A recording of another version");
    const auto width = in.get<std::uint32_t>();
    const auto height = in.get<std::uint32_t>();
    require(width > 0 && width <= gif::LongestSide && height > 0 && height <= gif::LongestSide,
            "Pictures of a size that can't be");

    Recording recording;
    Clip& clip = recording.clip;
    const std::size_t pictureCount = in.getCount(sizeof(std::uint32_t));
    const std::size_t tiles = PictureStore::tilesIn(width, height);
    require(std::uint64_t{pictureCount} * tiles <= MostTilePlaces, "More pictures than can be");
    clip.store = std::make_shared<PictureStore>(width, height, std::move(blocks));
    std::vector<std::shared_ptr<const StoredPicture>> known;
    StoredPicture before{.tiles = std::vector<const std::byte*>(tiles)};
    for (std::size_t i = 0; i < pictureCount; ++i) {
        before = getPicture(in, before, *clip.store, pictures);
        known.push_back(std::make_shared<const StoredPicture>(before));
    }

    std::vector<std::shared_ptr<const PointerShape>> shapes(in.getCount(2 * sizeof(std::uint32_t)));
    std::ranges::generate(shapes, [&] { return getShape(in); });

    clip.frames.resize(in.getCount(BytesPerFrame));
    require(!clip.frames.empty(), "No frames");
    std::int64_t length = 0;
    for (ClipFrame& frame : clip.frames) {
        const auto picture = in.get<std::uint32_t>();
        const auto shape = in.get<std::uint32_t>();
        require(picture < known.size() && (shape == NoShape || shape < shapes.size()), "A frame without its picture");
        frame.picture = known[picture];
        frame.pointer.shape = shape == NoShape ? nullptr : shapes[shape];
        frame.pointer.left = in.get<std::int32_t>();
        frame.pointer.top = in.get<std::int32_t>();
        frame.delay = Hundredths{in.get<std::int32_t>()};
        length += frame.delay.count();
        // Twice, for playing back and forth.
        require(frame.delay >= ShortestDelay && length <= std::numeric_limits<int>::max() / 2,
                "A frame that shows for a time that can't be");
    }
    clip.view = getView(in, *clip.store);
    clip.playsBackAndForth = in.get<std::uint8_t>() != 0;
    recording.gifBytes = in.get<std::uint64_t>();
    recording.number = in.get<std::uint64_t>();
    recording.saved.place = in.getWords();
    recording.saved.stamp = in.get<std::uint64_t>();
    require(in.get<std::uint32_t>() == Mark && in.atEnd(), "The list doesn't end where it should");
    return recording;
}

}  // namespace snip::recorder::editor

#include "recorder/editor/HandOver.h"

#include "recorder/PixelPacker.h"
#include "recorder/Pointer.h"
#include "recorder/gif/GifFormat.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <variant>

namespace snip::recorder::editor {
namespace {

constexpr std::uint32_t Mark = 0x47494E53;  // "SNIG"
constexpr std::uint32_t EditedMark = 0x45494E53;  // "SNIE"
constexpr std::uint32_t Version = 7;
constexpr std::uint32_t NoShape = 0xFFFFFFFF;
constexpr std::uint32_t NoMarks = 0xFFFFFFFF;

// More than a day of a whole large screen. A list that asks for more is damaged.
constexpr std::uint64_t MostTilePlaces = std::uint64_t{1} << 28;
constexpr std::uint32_t LargestPointer = 4096;
constexpr std::int32_t FarthestMark = 1 << 24;  // from the picture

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
    void put(std::span<const std::byte> bytes) { out_.insert(out_.end(), bytes.begin(), bytes.end()); }
    void put(const Writer& other) { out_.insert(out_.end(), other.out_.begin(), other.out_.end()); }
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
    [[nodiscard]] std::span<const std::byte> getBytes(std::size_t each, std::size_t count) {
        require(count <= rest_.size() / each, "The list ends too early");
        const auto bytes = rest_.first(each * count);
        rest_ = rest_.subspan(bytes.size());
        return bytes;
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

void putPicture(Writer& out, const StoredPicture& picture, const StoredPicture* before, std::size_t tiles,
                const PlaceOf& placeOf) {
    std::vector<std::size_t> changed;
    for (std::size_t i = 0; i < tiles; ++i) {
        if (!before || picture.tile(i) != before->tile(i)) {
            changed.push_back(i);
        }
    }
    out.putCount(changed.size());
    for (const std::size_t tile : changed) {
        out.put(static_cast<std::uint32_t>(tile));
        out.put(placeOf(picture.tile(tile)));
    }
}

// The files that the places in a list are about.
class TileFiles {
public:
    TileFiles(PictureStore& store, std::span<const std::byte> recorded, std::span<const std::byte> edited)
        : store_(store), recorded_(recorded), edited_(edited) {}

    [[nodiscard]] Tile at(std::uint64_t place, std::size_t pixels) {
        if ((place & InEditedFile) == 0) {
            const std::span<const std::byte> packed = after(recorded_, place);
            // Whatever is there, unpacking takes no more than this. Only near the end of the file it
            // has to be looked at.
            require(packed.size() >= pixels * MostBytesPerPixel || packedSize(packed, pixels),
                    "A tile that goes on after the end of the file");
            return packed.data();
        }
        const auto [known, isNew] = copied_.try_emplace(place);
        if (isNew) {
            const std::span<const std::byte> packed = after(edited_, place & ~InEditedFile);
            const std::optional<std::size_t> size = packedSize(packed, pixels);
            require(size.has_value(), "A tile that goes on after the end of the file");
            known->second = {.tile = store_.storeTile(packed.first(*size)), .pixels = pixels};
        }
        require(known->second.pixels == pixels, "A tile in a place of another size");
        return known->second.tile;
    }

private:
    struct Copied {
        Tile tile = nullptr;
        std::size_t pixels = 0;
    };

    static std::span<const std::byte> after(std::span<const std::byte> file, std::uint64_t place) {
        require(place < file.size(), "A tile outside the file");
        return file.subspan(static_cast<std::size_t>(place));
    }

    PictureStore& store_;
    std::span<const std::byte> recorded_;
    std::span<const std::byte> edited_;
    std::unordered_map<std::uint64_t, Copied> copied_;
};

// Goes on from the tiles of the picture before.
void getPicture(Reader& in, std::vector<Tile>& tiles, const PictureStore& store, TileFiles& files) {
    const std::size_t changes = in.getCount(BytesPerTile);
    for (std::size_t i = 0; i < changes; ++i) {
        const auto tile = in.get<std::uint32_t>();
        const auto place = in.get<std::uint64_t>();
        require(tile < tiles.size(), "A tile outside the picture");
        tiles[tile] = files.at(place, store.grid().pixelsIn(tile));
    }
    require(std::ranges::find(tiles, nullptr) == tiles.end(), "A picture with a hole");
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

// ---- Marks ----

void putPlace(Writer& out, const Point& at) {
    out.put(at.x);
    out.put(at.y);
}

Point getPlace(Reader& in) {
    const Point at{in.get<std::int32_t>(), in.get<std::int32_t>()};
    require(std::max(std::abs(std::int64_t{at.x}), std::abs(std::int64_t{at.y})) <= FarthestMark, "A mark that is nowhere near the picture");
    return at;
}

float getNumber(Reader& in) {
    const auto number = in.get<float>();
    require(std::isfinite(number), "A number that is none");
    return number;
}

template <typename Kind>
Kind getKind(Reader& in, Kind last) {
    const auto kind = in.get<std::uint8_t>();
    require(kind <= static_cast<std::uint8_t>(last), "A mark of no known kind");
    return static_cast<Kind>(kind);
}

void putCorners(Writer& out, const Rect& place) {
    putPlace(out, {place.left, place.top});
    putPlace(out, {place.right, place.bottom});
}

Rect getCorners(Reader& in) {
    const Point from = getPlace(in);
    const Point to = getPlace(in);
    return {from.x, from.y, to.x, to.y};
}

void put(Writer& out, const marks::Style& style) {
    out.put(style.color);
    out.put(static_cast<std::uint8_t>(style.fill.has_value()));
    out.put(style.fill.value_or(0));
    out.put(style.opacity);
    out.put(style.width);
    out.put(style.corner);
}

marks::Style getStyle(Reader& in) {
    marks::Style style;
    style.color = in.get<std::uint32_t>();
    const bool isFilled = in.get<std::uint8_t>() != 0;
    const auto fill = in.get<std::uint32_t>();
    style.fill = isFilled ? std::optional(fill) : std::nullopt;
    style.opacity = in.get<int>();
    style.width = in.get<int>();
    style.corner = in.get<int>();
    constexpr int Widest = 10'000;
    require(style.opacity >= 0 && style.opacity <= 100 && style.width > 0 && style.width <= Widest && style.corner >= 0 && style.corner <= Widest,
            "A mark that can't look like this");
    return style;
}

constexpr std::size_t BytesPerSpot = 5 * sizeof(float) + sizeof(std::uint64_t);

struct PutMark {
    void operator()(const marks::Ink& ink) const {
        const auto& [kind, isSquare, width, height, tilt, isSmooth, ignoresPressure, ignoresTilt, pencilOpacity] = ink.pen;
        out.put(static_cast<std::uint8_t>(kind));
        for (const bool is : {isSquare, isSmooth, ignoresPressure, ignoresTilt}) {
            out.put(static_cast<std::uint8_t>(is));
        }
        for (const float number : {width, height, tilt.across1, tilt.across2, tilt.down1, tilt.down2, pencilOpacity, ink.shift.acrossX, ink.shift.acrossY,
                                   ink.shift.downX, ink.shift.downY, ink.shift.byX, ink.shift.byY}) {
            out.put(number);
        }
        out.putCount(ink.spots ? ink.spots->size() : 0);
        for (std::size_t i = 0; ink.spots && i < ink.spots->size(); ++i) {
            const marks::InkSpot& spot = (*ink.spots)[i];
            for (const float number : {spot.x, spot.y, spot.pressure, spot.tiltX, spot.tiltY}) {
                out.put(number);
            }
            out.put(spot.time);
        }
    }
    void operator()(const marks::Shape& shape) const {
        out.put(static_cast<std::uint8_t>(shape.kind));
        putPlace(out, shape.from);
        putPlace(out, shape.to);
    }
    void operator()(const marks::Words& words) const {
        putPlace(out, words.at);
        out.put(words.text);
        out.put(words.room);
        out.put(words.taken.width);
        out.put(words.taken.height);
    }
    void operator()(const marks::Step& step) const {
        putPlace(out, step.at);
        out.put(step.number);
    }
    void operator()(const marks::Photo& photo) const {
        putCorners(out, photo.place);
        out.put(static_cast<std::uint8_t>(photo.turns));
        out.put(photo.picture->width());
        out.put(photo.picture->height());
        out.put(photo.picture->pixels());
    }

    Writer& out;
};

marks::Ink getInk(Reader& in) {
    marks::Ink ink;
    marks::Pen& pen = ink.pen;
    pen.kind = getKind(in, marks::Pen::Kind::Highlighter);
    for (bool* const is : {&pen.isSquare, &pen.isSmooth, &pen.ignoresPressure, &pen.ignoresTilt}) {
        *is = in.get<std::uint8_t>() != 0;
    }
    for (float* const number : {&pen.width, &pen.height, &pen.tilt.across1, &pen.tilt.across2, &pen.tilt.down1, &pen.tilt.down2, &pen.pencilOpacity,
                                &ink.shift.acrossX, &ink.shift.acrossY, &ink.shift.downX, &ink.shift.downY, &ink.shift.byX, &ink.shift.byY}) {
        *number = getNumber(in);
    }
    std::vector<marks::InkSpot> spots(in.getCount(BytesPerSpot));
    for (marks::InkSpot& spot : spots) {
        for (float* const number : {&spot.x, &spot.y, &spot.pressure, &spot.tiltX, &spot.tiltY}) {
            *number = getNumber(in);
        }
        spot.time = in.get<std::uint64_t>();
    }
    ink.spots = std::make_shared<const std::vector<marks::InkSpot>>(std::move(spots));
    return ink;
}

marks::Words getWords(Reader& in) {
    marks::Words words;
    words.at = getPlace(in);
    words.text = in.getWords();
    words.room = in.get<int>();
    words.taken.width = in.get<int>();
    words.taken.height = in.get<int>();
    require(std::min({words.room, words.taken.width, words.taken.height}) >= 0 && std::max({words.room, words.taken.width, words.taken.height}) <= FarthestMark,
            "Words that take more room than there is");
    return words;
}

marks::Photo getPhoto(Reader& in) {
    marks::Photo photo;
    photo.place = getCorners(in);
    photo.turns = in.get<std::uint8_t>();
    const auto width = in.get<std::uint32_t>();
    const auto height = in.get<std::uint32_t>();
    require(!photo.place.empty() && photo.turns < 4 && width > 0 && height > 0, "A picture that has no size");
    const std::size_t row = std::size_t{width} * Image::BytesPerPixel;
    photo.picture = std::make_shared<const Image>(Image::fromRows(width, height, in.getBytes(row, height), row));
    return photo;
}

void putMark(Writer& out, const ClipMark& mark) {
    out.put(mark.mark.id);
    put(out, mark.mark.style);
    out.put(static_cast<std::uint8_t>(mark.mark.what.index()));
    std::visit(PutMark{out}, mark.mark.what);

    const marks::MarkPicture& picture = *mark.picture;
    const Rect& place = picture.place();
    putCorners(out, place);
    out.put(static_cast<std::uint8_t>(picture.isHighlighter()));
    out.putCount(picture.rows().size());
    for (const std::uint32_t end : picture.rows()) {
        out.put(end);
    }
    out.putCount(picture.runs().size());
    for (const auto& [left, width, color] : picture.runs()) {
        out.put(left);
        out.put(width);
        out.put(color);
    }
}

ClipMark getMark(Reader& in) {
    ClipMark mark;
    mark.mark.id = in.get<marks::MarkId>();
    mark.mark.style = getStyle(in);
    switch (in.get<std::uint8_t>()) {
        case 0: mark.mark.what = getInk(in); break;
        case 1: {
            const auto kind = getKind(in, marks::Shape::Kind::Ellipse);
            const Point from = getPlace(in);
            mark.mark.what = marks::Shape{.kind = kind, .from = from, .to = getPlace(in)};
            break;
        }
        case 2: mark.mark.what = getWords(in); break;
        case 3: {
            const Point at = getPlace(in);
            mark.mark.what = marks::Step{.at = at, .number = in.get<int>()};
            break;
        }
        case 4: mark.mark.what = getPhoto(in); break;
        default: throw ListError("A mark of no known kind");
    }

    const Rect place = getCorners(in);
    const bool isHighlighter = in.get<std::uint8_t>() != 0;
    std::vector<std::uint32_t> rows(in.getCount(sizeof(std::uint32_t)));
    std::ranges::generate(rows, [&in] { return in.get<std::uint32_t>(); });
    std::vector<marks::MarkPicture::Run> runs(in.getCount(sizeof(marks::MarkPicture::Run)));
    for (auto& [left, width, color] : runs) {
        left = in.get<std::uint16_t>();
        width = in.get<std::uint16_t>();
        color = in.get<std::uint32_t>();
    }
    try {
        mark.picture = std::make_shared<const marks::MarkPicture>(place, isHighlighter, std::move(rows), std::move(runs));
    } catch (const std::invalid_argument&) {
        throw ListError("A mark that looks like nothing");
    }
    return mark;
}

// ---- Frames ----

constexpr std::size_t BytesPerFrame = 3 * sizeof(std::uint32_t) + 3 * sizeof(std::int32_t);

// Everything that several frames share gets a number, in the order it is first seen.
template <typename Shared>
class Numbers {
public:
    Numbers() = default;
    ~Numbers() = default;
    Numbers(const Numbers&) = delete;
    Numbers& operator=(const Numbers&) = delete;

    std::uint32_t of(const std::shared_ptr<const Shared>& each) {
        const auto [known, isNew] = numbers_.try_emplace(each.get(), static_cast<std::uint32_t>(all_.size()));
        if (isNew) {
            all_.push_back(each);
        }
        return known->second;
    }
    [[nodiscard]] const std::vector<std::shared_ptr<const Shared>>& all() const noexcept { return all_; }

private:
    std::unordered_map<const Shared*, std::uint32_t> numbers_;
    std::vector<std::shared_ptr<const Shared>> all_;
};

struct SharedParts {
    SharedParts() = default;
    explicit SharedParts(const Clip& clip) {
        for (const ClipFrame& frame : clip.frames) {
            pictures.of(frame.picture);
            if (frame.pointer.shape) {
                shapes.of(frame.pointer.shape);
            }
        }
    }
    ~SharedParts() = default;
    SharedParts(const SharedParts&) = delete;
    SharedParts& operator=(const SharedParts&) = delete;

    Numbers<StoredPicture> pictures;
    Numbers<PointerShape> shapes;
};

void putView(Writer& out, const View& view) {
    out.put(view.crop.left);
    out.put(view.crop.top);
    out.put(view.crop.right);
    out.put(view.crop.bottom);
    out.put(view.width());
    out.put(view.height());
    out.put(static_cast<std::uint8_t>(view.isSharp));
    out.put(static_cast<std::uint8_t>(view.showsPointer));
    const ColorChoice& colors = view.colors;
    out.put(static_cast<std::uint8_t>(colors.mode));
    out.put(colors.most);
    out.put(static_cast<std::uint8_t>(colors.dithering));
    out.put(colors.amount);
    out.put(colors.ignored);
    out.put(colors.brightness);
    out.put(colors.contrast);
    out.put(colors.saturation);
    out.put(colors.hue);
}

// Whoever reads it knows already what is in `known`, which the rest of the clip is added to.
void putClip(Writer& out, const Clip& clip, SharedParts& known, const PlaceOf& placeOf) {
    const std::size_t knownPictures = known.pictures.all().size();
    const std::size_t knownShapes = known.shapes.all().size();
    Numbers<std::vector<marks::MarkId>> marks;
    Writer frames;
    for (const ClipFrame& frame : clip.frames) {
        frames.put(known.pictures.of(frame.picture));
        frames.put(frame.pointer.shape ? known.shapes.of(frame.pointer.shape) : NoShape);
        frames.put(static_cast<std::int32_t>(frame.pointer.left));
        frames.put(static_cast<std::int32_t>(frame.pointer.top));
        frames.put(static_cast<std::int32_t>(frame.delay.count()));
        frames.put(frame.marks ? marks.of(frame.marks) : NoMarks);
    }

    const std::size_t tiles = clip.store->grid().count();
    const auto& pictures = known.pictures.all();
    out.putCount(pictures.size() - knownPictures);
    for (std::size_t i = knownPictures; i < pictures.size(); ++i) {
        putPicture(out, *pictures[i], i == 0 ? nullptr : pictures[i - 1].get(), tiles, placeOf);
    }
    const auto& shapes = known.shapes.all();
    out.putCount(shapes.size() - knownShapes);
    for (std::size_t i = knownShapes; i < shapes.size(); ++i) {
        putShape(out, *shapes[i]);
    }
    out.putCount(clip.marks.size());
    for (const ClipMark& mark : clip.marks) {
        putMark(out, mark);
    }
    out.putCount(marks.all().size());
    for (const auto& ids : marks.all()) {
        out.putCount(ids->size());
        for (const marks::MarkId id : *ids) {
            out.put(id);
        }
    }
    out.putCount(clip.frames.size());
    out.put(frames);
    putView(out, clip.view);
    out.put(static_cast<std::uint8_t>(clip.playsBackAndForth));
    out.put(clip.repeats);
    out.put(clip.speed);
    out.put(static_cast<std::uint8_t>(clip.hides));
}

View getView(Reader& in, const PictureStore& store) {
    View view;
    view.crop.left = in.get<std::uint32_t>();
    view.crop.top = in.get<std::uint32_t>();
    view.crop.right = in.get<std::uint32_t>();
    view.crop.bottom = in.get<std::uint32_t>();
    Extent size;
    size.width = in.get<std::uint32_t>();
    size.height = in.get<std::uint32_t>();
    view.isSharp = in.get<std::uint8_t>() != 0;
    view.showsPointer = in.get<std::uint8_t>() != 0;
    ColorChoice& colors = view.colors;
    colors.mode = static_cast<ColorMode>(in.get<std::uint8_t>());
    colors.most = in.get<std::uint32_t>();
    colors.dithering = static_cast<Dithering>(in.get<std::uint8_t>());
    colors.amount = in.get<std::uint32_t>();
    colors.ignored = in.get<std::uint32_t>();
    colors.brightness = in.get<std::int32_t>();
    colors.contrast = in.get<std::int32_t>();
    colors.saturation = in.get<std::int32_t>();
    colors.hue = in.get<std::int32_t>();
    require(!view.crop.empty() && overlap(view.crop, store.area()) == view.crop, "A crop outside the picture");
    require(view.isPossible(size), "A size that can't be");
    view.resize(size);
    require(colors.isPossible(), "Colors that can't be");
    return view;
}

Clip getClip(Reader& in, const std::shared_ptr<PictureStore>& store, const SharedParts& known, TileFiles files) {
    std::vector<std::shared_ptr<const StoredPicture>> pictures = known.pictures.all();
    std::vector<Tile> tiles(store->grid().count());
    for (std::size_t i = 0; !pictures.empty() && i < tiles.size(); ++i) {
        tiles[i] = pictures.back()->tile(i);
    }
    const std::size_t newPictures = in.getCount(sizeof(std::uint32_t));
    require(std::uint64_t{newPictures} * tiles.size() <= MostTilePlaces, "More pictures than can be");
    for (std::size_t i = 0; i < newPictures; ++i) {
        getPicture(in, tiles, *store, files);
        pictures.push_back(std::make_shared<const StoredPicture>(store->list(tiles)));
    }
    std::vector<std::shared_ptr<const PointerShape>> shapes = known.shapes.all();
    for (std::size_t left = in.getCount(2 * sizeof(std::uint32_t)); left > 0; --left) {
        shapes.push_back(getShape(in));
    }

    Clip clip;
    clip.store = store;
    for (std::size_t left = in.getCount(sizeof(marks::MarkId)); left > 0; --left) {
        clip.marks.push_back(getMark(in));
    }
    std::vector<MarkIds> shown;
    for (std::size_t left = in.getCount(sizeof(std::uint32_t)); left > 0; --left) {
        std::vector<marks::MarkId> ids(in.getCount(sizeof(marks::MarkId)));
        std::ranges::generate(ids, [&in] { return in.get<marks::MarkId>(); });
        shown.push_back(std::make_shared<const std::vector<marks::MarkId>>(std::move(ids)));
    }
    clip.frames.resize(in.getCount(BytesPerFrame));
    require(!clip.frames.empty(), "No frames");
    std::int64_t length = 0;
    for (ClipFrame& frame : clip.frames) {
        const auto picture = in.get<std::uint32_t>();
        const auto shape = in.get<std::uint32_t>();
        require(picture < pictures.size() && (shape == NoShape || shape < shapes.size()), "A frame without its picture");
        frame.picture = pictures[picture];
        frame.pointer.shape = shape == NoShape ? nullptr : shapes[shape];
        frame.pointer.left = in.get<std::int32_t>();
        frame.pointer.top = in.get<std::int32_t>();
        frame.delay = Hundredths{in.get<std::int32_t>()};
        length += frame.delay.count();
        // Twice, for playing back and forth.
        require(frame.delay >= ShortestDelay && length <= std::numeric_limits<int>::max() / 2,
                "A frame that shows for a time that can't be");
        const auto marks = in.get<std::uint32_t>();
        require(marks == NoMarks || marks < shown.size(), "A frame without its marks");
        frame.marks = marks == NoMarks ? nullptr : shown[marks];
    }
    clip.view = getView(in, *store);
    clip.playsBackAndForth = in.get<std::uint8_t>() != 0;
    clip.repeats = in.get<std::uint32_t>();
    clip.speed = in.get<std::uint32_t>();
    require(clip.repeats <= gif::MostRepeats && clip.speed >= Clip::SlowestSpeed && clip.speed <= Clip::FastestSpeed, "A GIF that can't play like this");
    clip.hides = in.get<std::uint8_t>() != 0;
    return clip;
}

void putFrameBytes(Writer& out, const std::vector<std::uint64_t>& frameBytes) {
    out.putCount(frameBytes.size());
    for (const std::uint64_t bytes : frameBytes) {
        out.put(bytes);
    }
}

std::vector<std::uint64_t> getFrameBytes(Reader& in, const Clip& clip) {
    std::vector<std::uint64_t> frameBytes(in.getCount(sizeof(std::uint64_t)));
    require(frameBytes.empty() || frameBytes.size() == clip.frames.size(), "Sizes of other frames");
    std::ranges::generate(frameBytes, [&in] { return in.get<std::uint64_t>(); });
    return frameBytes;
}

void requireStart(Reader& in, std::uint32_t mark) {
    require(in.get<std::uint32_t>() == mark, "Not a list of this kind");
    require(in.get<std::uint32_t>() == Version, "A list of another version");
}

void requireEnd(Reader& in, std::uint32_t mark) {
    require(in.get<std::uint32_t>() == mark && in.atEnd(), "The list doesn't end where it should");
}

}  // namespace

std::vector<std::byte> packRecording(const Recording& recording, const PlaceOf& placeOf) {
    Writer out;
    out.put(Mark);
    out.put(Version);
    out.put(recording.clip.store->width());
    out.put(recording.clip.store->height());
    SharedParts nothing;
    putClip(out, recording.clip, nothing, placeOf);
    out.put(recording.gifBytes);
    putFrameBytes(out, recording.frameBytes);
    out.put(recording.number);
    out.put(recording.saved.place);
    out.put(recording.saved.stamp);
    out.put(Mark);
    return out.done();
}

Recording unpackRecording(std::span<const std::byte> list, std::span<const std::byte> pictures,
                          std::unique_ptr<BlockSource> blocks) {
    Reader in(list);
    requireStart(in, Mark);
    const auto width = in.get<std::uint32_t>();
    const auto height = in.get<std::uint32_t>();
    require(width > 0 && width <= gif::LongestSide && height > 0 && height <= gif::LongestSide,
            "Pictures of a size that can't be");

    Recording recording;
    const auto store = std::make_shared<PictureStore>(width, height, std::move(blocks));
    recording.clip = getClip(in, store, {}, TileFiles(*store, pictures, {}));
    recording.gifBytes = in.get<std::uint64_t>();
    recording.frameBytes = getFrameBytes(in, recording.clip);
    recording.number = in.get<std::uint64_t>();
    recording.saved.place = in.getWords();
    recording.saved.stamp = in.get<std::uint64_t>();
    requireEnd(in, Mark);
    return recording;
}

std::vector<std::byte> packEdited(const Clip& recorded, const Clip& edited, std::uint64_t gifBytes,
                                  const std::vector<std::uint64_t>& frameBytes, const PlaceOf& placeOf) {
    Writer out;
    out.put(EditedMark);
    out.put(Version);
    SharedParts known(recorded);
    putClip(out, edited, known, placeOf);
    out.put(gifBytes);
    putFrameBytes(out, frameBytes);
    out.put(EditedMark);
    return out.done();
}

void unpackEdited(Recording& recording, std::span<const std::byte> list, std::span<const std::byte> recorded,
                  std::span<const std::byte> edited) {
    Reader in(list);
    requireStart(in, EditedMark);
    const std::shared_ptr<PictureStore>& store = recording.clip.store;
    Clip clip = getClip(in, store, SharedParts(recording.clip), TileFiles(*store, recorded, edited));
    const auto gifBytes = in.get<std::uint64_t>();
    std::vector<std::uint64_t> frameBytes = getFrameBytes(in, clip);
    requireEnd(in, EditedMark);
    recording.edited = std::move(clip);
    recording.gifBytes = gifBytes;
    recording.frameBytes = std::move(frameBytes);
}

}  // namespace snip::recorder::editor

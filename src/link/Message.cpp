#include "link/Message.h"

#include <cstring>

namespace snip::link {

namespace {

// Changes whenever the meaning of a message does.
constexpr std::uint32_t Version = 0x534E000A;
constexpr std::size_t LongestFile = 32768;  // as long as a path can be in Windows

struct Header {
    std::uint32_t version;
    std::uint32_t what;
    std::uint64_t recording;
    std::uint64_t stamp;
    std::uint64_t editedPictures;
    std::uint64_t editedList;
    std::uint32_t why;
    std::uint32_t fileLetters;
    std::uint32_t placeLetters;
    std::uint32_t targetLetters;
    std::uint8_t isSnip;
    std::uint8_t isCopy;
    std::uint8_t isLost;
    std::uint8_t hides;
    std::uint32_t isPart;  // as long as this, so that there is no gap in which anything could be
};

}  // namespace

std::vector<std::byte> pack(const Message& message) {
    const Header header{.version = Version,
                        .what = static_cast<std::uint32_t>(message.what),
                        .recording = message.recording,
                        .stamp = message.saved.stamp,
                        .editedPictures = message.edited.pictures,
                        .editedList = message.edited.list,
                        .why = static_cast<std::uint32_t>(message.why),
                        .fileLetters = static_cast<std::uint32_t>(message.file.size()),
                        .placeLetters = static_cast<std::uint32_t>(message.saved.place.size()),
                        .targetLetters = static_cast<std::uint32_t>(message.target.size()),
                        .isSnip = static_cast<std::uint8_t>(message.isSnip),
                        .isCopy = static_cast<std::uint8_t>(message.isCopy),
                        .isLost = static_cast<std::uint8_t>(message.isLost),
                        .hides = static_cast<std::uint8_t>(message.hides),
                        .isPart = message.isPart ? 1U : 0U};
    const std::wstring letters = message.file + message.saved.place + message.target;
    std::vector<std::byte> bytes(sizeof header + letters.size() * sizeof(wchar_t));
    std::memcpy(bytes.data(), &header, sizeof header);
    std::memcpy(bytes.data() + sizeof header, letters.data(), letters.size() * sizeof(wchar_t));
    return bytes;
}

std::optional<Message> unpack(std::span<const std::byte> bytes) {
    Header header{};
    if (bytes.size() < sizeof header) {
        return std::nullopt;
    }
    std::memcpy(&header, bytes.data(), sizeof header);
    const auto letters = bytes.subspan(sizeof header);
    if (header.version != Version || header.what > static_cast<std::uint32_t>(Message::What::SnipNotPinned) ||
        header.isSnip > 1 || header.isCopy > 1 || header.isLost > 1 || header.hides > 1 || header.isPart > 1 || header.why > static_cast<std::uint32_t>(SaveFailure::FileInUse) || header.fileLetters > LongestFile ||
        header.placeLetters > LongestFile || header.targetLetters > LongestFile ||
        letters.size() != (std::size_t{header.fileLetters} + header.placeLetters + header.targetLetters) * sizeof(wchar_t)) {
        return std::nullopt;
    }
    std::wstring all(letters.size() / sizeof(wchar_t), L'\0');
    std::memcpy(all.data(), letters.data(), letters.size());
    return Message{.what = static_cast<Message::What>(header.what),
                   .recording = header.recording,
                   .isSnip = header.isSnip == 1,
                   .why = static_cast<SaveFailure>(header.why),
                   .isCopy = header.isCopy == 1,
                   .isLost = header.isLost == 1,
                   .hides = header.hides == 1,
                   .isPart = header.isPart == 1,
                   .target = all.substr(std::size_t{header.fileLetters} + header.placeLetters),
                   .file = all.substr(0, header.fileLetters),
                   .saved = {.place = all.substr(header.fileLetters, header.placeLetters), .stamp = header.stamp},
                   .edited = {.pictures = header.editedPictures, .list = header.editedList}};
}

}  // namespace snip::link

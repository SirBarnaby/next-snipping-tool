#include "link/Message.h"

#include <cstring>

namespace snip::link {

namespace {

// Changes whenever the meaning of a message does.
constexpr std::uint32_t Version = 0x534E0007;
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
    std::uint32_t isSnip;
    std::uint32_t isCopy;
    std::uint32_t isLost;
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
                        .isSnip = message.isSnip ? 1u : 0u,
                        .isCopy = message.isCopy ? 1u : 0u,
                        .isLost = message.isLost ? 1u : 0u};
    const std::wstring letters = message.file + message.saved.place;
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
    if (header.version != Version || header.what > static_cast<std::uint32_t>(Message::What::EndEditor) ||
        header.isSnip > 1 || header.isCopy > 1 || header.isLost > 1 || header.why > static_cast<std::uint32_t>(SaveFailure::FileInUse) || header.fileLetters > LongestFile ||
        header.placeLetters > LongestFile ||
        letters.size() != (std::size_t{header.fileLetters} + header.placeLetters) * sizeof(wchar_t)) {
        return std::nullopt;
    }
    std::wstring both(letters.size() / sizeof(wchar_t), L'\0');
    std::memcpy(both.data(), letters.data(), letters.size());
    return Message{.what = static_cast<Message::What>(header.what),
                   .recording = header.recording,
                   .isSnip = header.isSnip == 1,
                   .why = static_cast<SaveFailure>(header.why),
                   .isCopy = header.isCopy == 1,
                   .isLost = header.isLost == 1,
                   .file = both.substr(0, header.fileLetters),
                   .saved = {.place = both.substr(header.fileLetters), .stamp = header.stamp},
                   .edited = {.pictures = header.editedPictures, .list = header.editedList}};
}

}  // namespace snip::link

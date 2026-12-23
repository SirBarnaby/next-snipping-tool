#include "link/Message.h"

#include <cstring>

namespace snip::link {

namespace {

// Changes whenever the meaning of a message does.
constexpr std::uint32_t Version = 0x534E0001;
constexpr std::size_t LongestFile = 32768;  // as long as a path can be in Windows

struct Header {
    std::uint32_t version;
    std::uint32_t what;
    std::uint64_t recording;
    std::uint32_t why;
    std::uint32_t letters;
};

}  // namespace

std::vector<std::byte> pack(const Message& message) {
    const Header header{.version = Version,
                        .what = static_cast<std::uint32_t>(message.what),
                        .recording = message.recording,
                        .why = static_cast<std::uint32_t>(message.why),
                        .letters = static_cast<std::uint32_t>(message.file.size())};
    std::vector<std::byte> bytes(sizeof header + message.file.size() * sizeof(wchar_t));
    std::memcpy(bytes.data(), &header, sizeof header);
    if (!message.file.empty()) {
        std::memcpy(bytes.data() + sizeof header, message.file.data(), message.file.size() * sizeof(wchar_t));
    }
    return bytes;
}

std::optional<Message> unpack(std::span<const std::byte> bytes) {
    Header header{};
    if (bytes.size() < sizeof header) {
        return std::nullopt;
    }
    std::memcpy(&header, bytes.data(), sizeof header);
    const auto letters = bytes.subspan(sizeof header);
    if (header.version != Version || header.what > static_cast<std::uint32_t>(Message::What::GifNotSaved) ||
        header.why > static_cast<std::uint32_t>(SaveFailure::NetworkGone) || header.letters > LongestFile ||
        letters.size() != header.letters * sizeof(wchar_t)) {
        return std::nullopt;
    }
    Message message{.what = static_cast<Message::What>(header.what),
                    .recording = header.recording,
                    .why = static_cast<SaveFailure>(header.why),
                    .file = std::wstring(header.letters, L'\0')};
    if (!letters.empty()) {
        std::memcpy(message.file.data(), letters.data(), letters.size());
    }
    return message;
}

}  // namespace snip::link

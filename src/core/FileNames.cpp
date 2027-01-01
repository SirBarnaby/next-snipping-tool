#include "core/FileNames.h"

#include <algorithm>
#include <array>
#include <cwchar>

namespace snip {
namespace {

// The ending of a path in small letters.
std::wstring smallEndingOf(std::wstring_view path) {
    std::wstring ending = endingOf(std::wstring(path));
    std::ranges::transform(ending, ending.begin(), [](wchar_t letter) { return letter >= L'A' && letter <= L'Z' ? static_cast<wchar_t>(letter + (L'a' - L'A')) : letter; });
    return ending;
}

}  // namespace

std::wstring FileNames::next(FileKind kind, const WallTime& time) {
    std::array<wchar_t, 64> words{};
    std::swprintf(words.data(), words.size(), L"%ls %04d-%02d-%02d %02d%02d%02d",
                  kind == FileKind::Snip ? L"Screenshot" : L"Recording", time.year, time.month, time.day, time.hour,
                  time.minute, time.second);
    const std::wstring stem(words.data());
    count_ = stem == latest_ ? count_ + 1 : 1;
    latest_ = stem;
    return count_ == 1 ? stem : stem + L"_" + std::to_wstring(count_);
}

std::wstring nextName(const std::wstring& stem) {
    const std::size_t line = stem.rfind(L'_');
    if (line != std::wstring::npos) {
        const std::wstring number = stem.substr(line + 1);
        const bool isNumber = !number.empty() && number.size() < 7 && number.front() != L'0' &&
                              std::ranges::all_of(number, [](wchar_t digit) { return digit >= L'0' && digit <= L'9'; });
        if (isNumber) {
            return stem.substr(0, line + 1) + std::to_wstring(std::stoi(number) + 1);
        }
    }
    return stem + L"_2";
}

std::wstring endingOf(const std::wstring& path) {
    const std::size_t dot = path.rfind(L'.');
    const std::size_t line = path.rfind(L'\\');
    return dot == std::wstring::npos || (line != std::wstring::npos && dot < line) ? std::wstring{} : path.substr(dot);
}

std::wstring stemOf(const std::wstring& path) {
    const std::size_t start = path.rfind(L'\\') + 1;  // 0 if there is none
    return path.substr(start, path.size() - endingOf(path).size() - start);
}

std::optional<PictureFormat> formatOf(std::wstring_view path) {
    const std::wstring ending = smallEndingOf(path);
    if (ending == L".png") {
        return PictureFormat::Png;
    }
    if (ending == L".jpg" || ending == L".jpeg") {
        return PictureFormat::Jpg;
    }
    return ending == L".gif" ? std::optional(PictureFormat::Gif) : std::nullopt;
}

bool isVideo(std::wstring_view path) { return smallEndingOf(path) == L".mp4"; }

std::wstring usualEnding(PictureFormat format) {
    switch (format) {
        case PictureFormat::Jpg: return L".jpg";
        case PictureFormat::Gif: return L".gif";
        default: return L".png";
    }
}

std::wstring folderOf(const std::wstring& path) {
    const std::size_t end = path.rfind(L'\\');
    const bool isDrive = end == 2 && path[1] == L':';
    return end == std::wstring::npos ? std::wstring{} : path.substr(0, isDrive ? end + 1 : end);
}

std::wstring folderName(const std::wstring& path) {
    const std::size_t end = path.find_last_not_of(L'\\');
    if (end == std::wstring::npos) {
        return path;
    }
    const std::wstring whole = path.substr(0, end + 1);
    const std::size_t line = whole.rfind(L'\\');
    return whole.back() == L':' || line == std::wstring::npos ? path : whole.substr(line + 1);
}

}  // namespace snip

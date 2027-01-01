#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace snip {

// As the clock on the wall shows it.
struct WallTime {
    int year = 0;
    int month = 0;
    int day = 0;
    int hour = 0;
    int minute = 0;
    int second = 0;

    friend bool operator==(const WallTime&, const WallTime&) = default;
};

// "Screenshot 2026-12-22 211529" for a snip, "Recording 2026-12-22 211529" for a GIF.
enum class FileKind { Snip, Gif };

// Gives each snip its name when it is taken. Those of the same second get _2, _3 and so on, which
// File Explorer sorts behind the first. So their order is kept, whenever they are written.
class FileNames {
public:
    [[nodiscard]] std::wstring next(FileKind kind, const WallTime& time);

private:
    std::wstring latest_;
    int count_ = 0;
};

// The same name one further, for when there is a file with that name already: _2 after none, _4
// after _3.
[[nodiscard]] std::wstring nextName(const std::wstring& stem);

// The ending of a path with its dot, or nothing if it has none. And its name without that.
[[nodiscard]] std::wstring endingOf(const std::wstring& path);
[[nodiscard]] std::wstring stemOf(const std::wstring& path);

// What a picture can be saved as. The ending of its file says which.
enum class PictureFormat { Png, Jpg, Gif };
[[nodiscard]] std::optional<PictureFormat> formatOf(std::wstring_view path);
[[nodiscard]] std::wstring usualEnding(PictureFormat format);  // with its dot
// The one kind of file besides those that a GIF can be saved as.
[[nodiscard]] bool isVideo(std::wstring_view path);

// The folder that a file is in. That of "D:\a.png" is "D:\", since "D:" alone means another one.
[[nodiscard]] std::wstring folderOf(const std::wstring& path);

// The last part of a path, as people call the folder. "D:\" stays as it is.
[[nodiscard]] std::wstring folderName(const std::wstring& path);

}  // namespace snip

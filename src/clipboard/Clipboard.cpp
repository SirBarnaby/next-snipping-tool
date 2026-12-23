#include "clipboard/Clipboard.h"

#include "win/Handle.h"

#include <shlobj.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <system_error>
#include <utility>
#include <vector>

namespace snip::clipboard {

using namespace std::chrono_literals;

namespace {

constexpr wchar_t WindowClass[] = L"SnippingClipboard";
constexpr UINT WorkCame = WM_APP;
constexpr UINT End = WM_APP + 1;
constexpr DWORD PatienceMs = 1000;  // with a program that keeps the clipboard open
constexpr auto FilePatience = 2s;   // with our own file, while someone waits to paste it

struct MemoryDeleter {
    using pointer = HGLOBAL;
    void operator()(HGLOBAL memory) const noexcept { GlobalFree(memory); }
};
using Memory = std::unique_ptr<HGLOBAL, MemoryDeleter>;

template <typename Fill>
Memory makeMemory(std::size_t size, Fill fill) {
    Memory memory(GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, size));
    void* const place = memory ? GlobalLock(memory.get()) : nullptr;
    if (!place) {
        throw std::bad_alloc();
    }
    fill(static_cast<std::byte*>(place));
    GlobalUnlock(memory.get());
    return memory;
}

// The kind of picture that every program can paste. It knows nothing of seeing through, so what
// lies outside a freeform snip becomes white, as on paper.
Memory makePicture(const Image& image) {
    const std::size_t size = image.pixels().size();
    return makeMemory(sizeof(BITMAPINFOHEADER) + size, [&](std::byte* place) {
        BITMAPINFOHEADER header{};
        header.biSize = sizeof header;
        header.biWidth = static_cast<LONG>(image.width());
        header.biHeight = static_cast<LONG>(image.height());  // the lowest row comes first
        header.biPlanes = 1;
        header.biBitCount = 32;
        header.biCompression = BI_RGB;
        header.biSizeImage = static_cast<DWORD>(size);
        std::memcpy(place, &header, sizeof header);
        std::byte* target = place + sizeof header;
        for (std::uint32_t y = image.height(); y-- > 0; target += image.stride()) {
            const auto row = image.row(y);
            for (std::size_t i = 0; i < row.size(); i += Image::BytesPerPixel) {
                std::uint32_t pixel = 0;
                std::memcpy(&pixel, row.data() + i, sizeof pixel);
                const std::uint32_t alpha = pixel >> 24;
                if (alpha != 255) {
                    std::uint32_t paper = 0xFF;
                    for (int shift = 16; shift >= 0; shift -= 8) {
                        const std::uint32_t part = pixel >> shift & 0xFF;
                        paper = paper << 8 | (part * alpha + 255 * (255 - alpha) + 127) / 255;
                    }
                    pixel = paper;
                }
                std::memcpy(target + i, &pixel, sizeof pixel);
            }
        }
    });
}

Memory makeFileList(const std::wstring& path) {
    // One name, and an empty one that ends the list.
    const std::size_t letters = (path.size() + 2) * sizeof(wchar_t);
    return makeMemory(sizeof(DROPFILES) + letters, [&](std::byte* place) {
        DROPFILES list{};
        list.pFiles = sizeof list;
        list.fWide = TRUE;
        std::memcpy(place, &list, sizeof list);
        std::memcpy(place + sizeof list, path.data(), path.size() * sizeof(wchar_t));
    });
}

// Windows owns the memory once it is on the clipboard.
bool give(UINT format, Memory memory) noexcept {
    if (!SetClipboardData(format, memory.get())) {
        return false;
    }
    (void)memory.release();
    return true;
}

UINT pngFormat() noexcept {
    static const UINT format = RegisterClipboardFormatW(L"PNG");
    return format;
}

// Without this, pasting the file could move it out of our folder.
void sayCopyOnly() {
    static const UINT format = RegisterClipboardFormatW(CFSTR_PREFERREDDROPEFFECT);
    give(format, makeMemory(sizeof(DWORD), [](std::byte* place) {
             const DWORD effect = DROPEFFECT_COPY;
             std::memcpy(place, &effect, sizeof effect);
         }));
}

std::vector<char> readFile(const std::wstring& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

}  // namespace

Clipboard::Clipboard(Copied copied) : copied_(std::move(copied)) {
    std::promise<DWORD> started;
    auto error = started.get_future();
    thread_ = std::thread([this, promise = std::move(started)]() mutable { run(std::move(promise)); });
    if (const DWORD code = error.get(); code != ERROR_SUCCESS) {
        thread_.join();
        throw std::system_error(static_cast<int>(code), std::system_category(), "a window for the clipboard");
    }
}

Clipboard::~Clipboard() {
    PostMessageW(window_, End, 0, 0);
    thread_.join();
}

void Clipboard::copy(SnipNumber snip, std::shared_ptr<const Image> picture) {
    {
        const std::scoped_lock lock(mutex_);
        newest_ = snip;
    }
    hand([this, snip, picture = std::move(picture)] { put(snip, picture.get(), {}); });
}

void Clipboard::copyFile(SnipNumber snip, std::wstring path) {
    {
        const std::scoped_lock lock(mutex_);
        newest_ = snip;
        files_[snip] = path;
    }
    hand([this, snip, path = std::move(path)] { put(snip, nullptr, path); });
}

void Clipboard::fileReady(SnipNumber snip, std::wstring path) {
    {
        const std::scoped_lock lock(mutex_);
        files_[snip] = std::move(path);
        changed_.notify_all();  // someone may be waiting to paste it
    }
    hand([this, snip] { keepPromise(snip); });
}

void Clipboard::noFile(SnipNumber snip) {
    const std::scoped_lock lock(mutex_);
    files_[snip].clear();
    changed_.notify_all();
}

void Clipboard::copyText(std::wstring words) {
    hand([this, words = std::move(words)] {
        const auto memory = [&] {
            return makeMemory((words.size() + 1) * sizeof(wchar_t), [&](std::byte* place) {
                std::memcpy(place, words.data(), words.size() * sizeof(wchar_t));
            });
        };
        Memory made = memory();
        if (open(newest_)) {
            EmptyClipboard();
            give(CF_UNICODETEXT, std::move(made));
            CloseClipboard();
        }
    });
}

std::optional<SnipNumber> Clipboard::holds() const {
    const std::scoped_lock lock(mutex_);
    return current_;
}

std::wstring Clipboard::file() const {
    const std::scoped_lock lock(mutex_);
    const auto found = current_ ? files_.find(*current_) : files_.end();
    return found == files_.end() ? std::wstring{} : found->second;
}

void Clipboard::hand(std::function<void()> work) {
    {
        const std::scoped_lock lock(mutex_);
        work_.push_back(std::move(work));
    }
    PostMessageW(window_, WorkCame, 0, 0);
}

void Clipboard::work() {
    std::function<void()> next;
    {
        const std::scoped_lock lock(mutex_);
        if (work_.empty()) {
            return;
        }
        next = std::move(work_.front());
        work_.pop_front();
    }
    next();
}

// Another program can have the clipboard open for a moment. While we wait it may ask us for the
// file, so its questions must still get through, or both would wait for each other.
bool Clipboard::open(SnipNumber snip) {
    const ULONGLONG end = GetTickCount64() + PatienceMs;
    while (!OpenClipboard(window_)) {
        {
            const std::scoped_lock lock(mutex_);
            if (newest_ != snip) {
                return false;  // a newer snip is on its way, so this one would only be in its way
            }
        }
        if (GetTickCount64() > end) {
            return false;
        }
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 5, QS_SENDMESSAGE);
        MSG message;
        PeekMessageW(&message, nullptr, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
    }
    return true;
}

void Clipboard::put(SnipNumber snip, const Image* picture, const std::wstring& file) {
    // Made before the clipboard is opened, so that others don't have to wait for it.
    Memory made = picture ? makePicture(*picture) : makeFileList(file);
    bool worked = false;
    if (open(snip)) {
        isWriting_ = true;
        EmptyClipboard();
        isWriting_ = false;
        if (picture) {
            worked = give(CF_DIB, std::move(made));
            SetClipboardData(CF_HDROP, nullptr);  // the promise
        } else {
            worked = give(CF_HDROP, std::move(made));
        }
        fileIsReal_ = !picture;
        sayCopyOnly();
        {
            const std::scoped_lock lock(mutex_);
            current_ = worked ? std::optional(snip) : std::nullopt;
            // Older ones can't be asked for any more.
            std::erase_if(files_, [snip](const auto& known) { return known.first < snip; });
        }
        CloseClipboard();
    }
    copied_(snip, worked);
    if (worked && picture) {
        keepPromise(snip);  // the file may have been quicker
    }
}

void Clipboard::keepPromise(SnipNumber snip) {
    std::wstring path;
    {
        const std::scoped_lock lock(mutex_);
        const auto found = files_.find(snip);
        if (current_ != snip || found == files_.end() || found->second.empty()) {
            return;
        }
        path = found->second;
    }
    const std::vector<char> png = readFile(path);
    Memory packed = makeMemory(std::max<std::size_t>(png.size(), 1),
                               [&](std::byte* place) { std::memcpy(place, png.data(), png.size()); });
    Memory list = makeFileList(path);
    if (!open(snip)) {
        return;  // the promise still stands
    }
    // Nobody can change it now. If someone has, we were told, and it is theirs.
    if (holds() == snip) {
        if (!fileIsReal_) {
            fileIsReal_ = give(CF_HDROP, std::move(list));
        }
        if (!png.empty()) {
            give(pngFormat(), std::move(packed));
        }
    }
    CloseClipboard();
}

std::optional<std::wstring> Clipboard::waitForFile(SnipNumber snip) {
    std::unique_lock lock(mutex_);
    changed_.wait_for(lock, FilePatience, [&] { return files_.contains(snip); });
    const auto found = files_.find(snip);
    return found == files_.end() || found->second.empty() ? std::nullopt : std::optional(found->second);
}

// Someone wants to paste the file that was promised. The clipboard is open already.
void Clipboard::renderFile() {
    const auto snip = holds();
    const auto path = snip && !fileIsReal_ ? waitForFile(*snip) : std::nullopt;
    if (path) {
        fileIsReal_ = give(CF_HDROP, makeFileList(*path));
    }
}

LRESULT CALLBACK Clipboard::onMessage(HWND window, UINT message, WPARAM wide, LPARAM data) noexcept {
    auto* const self = reinterpret_cast<Clipboard*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (!self) {
        return DefWindowProcW(window, message, wide, data);
    }
    try {
        switch (message) {
            case WorkCame: self->work(); return 0;
            case End: DestroyWindow(window); return 0;
            case WM_RENDERFORMAT:
                if (wide == CF_HDROP) {
                    self->renderFile();
                }
                return 0;
            case WM_RENDERALLFORMATS:
                // We are ending. What is still promised would be gone.
                if (OpenClipboard(window)) {
                    if (GetClipboardOwner() == window) {
                        self->renderFile();
                    }
                    CloseClipboard();
                }
                return 0;
            case WM_DESTROYCLIPBOARD:
                // Someone copies something else. That can also be us.
                if (!self->isWriting_) {
                    const std::scoped_lock lock(self->mutex_);
                    self->current_.reset();
                }
                return 0;
            case WM_DESTROY: PostQuitMessage(0); return 0;
            default: break;
        }
    } catch (...) {
        return 0;  // too little memory. Nothing may leave a window procedure
    }
    return DefWindowProcW(window, message, wide, data);
}

void Clipboard::run(std::promise<DWORD> started) noexcept {
    WNDCLASSW description{};
    description.lpfnWndProc = onMessage;
    description.hInstance = GetModuleHandleW(nullptr);
    description.lpszClassName = WindowClass;
    RegisterClassW(&description);  // may be there already
    window_ = CreateWindowExW(0, WindowClass, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, description.hInstance, nullptr);
    if (window_) {
        SetWindowLongPtrW(window_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    }
    started.set_value(window_ ? ERROR_SUCCESS : GetLastError());
    if (!window_) {
        return;
    }
    MSG message;
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        DispatchMessageW(&message);
    }
}

}  // namespace snip::clipboard

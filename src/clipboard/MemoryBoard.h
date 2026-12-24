#pragma once

#include "clipboard/Board.h"

#include <functional>
#include <utility>

namespace snip::clipboard {

// Works like the clipboard and touches nothing outside the program. For tests, and for the last
// moments of a program that is ending.
class MemoryBoard : public Board {
public:
    using Copied = std::function<void(SnipNumber snip, bool worked)>;
    explicit MemoryBoard(Copied copied = {}) : copied_(std::move(copied)) {}

    void copy(SnipNumber snip, std::shared_ptr<const Image> picture) override {
        put(snip, std::move(picture), {});
    }
    void copyFile(SnipNumber snip, std::wstring path) override { put(snip, nullptr, std::move(path)); }
    void fileReady(SnipNumber snip, std::wstring path) override {
        if (holds_ == snip) {
            file_ = std::move(path);
        }
    }
    void noFile(SnipNumber) override {}
    void copyText(std::wstring words, std::function<void(bool worked)> done) override {
        if (!isTaken) {
            someoneCopies();
            words_ = std::move(words);
        }
        if (done) {
            done(!isTaken);
        }
    }
    [[nodiscard]] std::optional<SnipNumber> holds() const override { return holds_; }
    [[nodiscard]] std::wstring file() const override { return file_; }
    [[nodiscard]] std::uint32_t changes() const override { return changes_; }

    // As if something was copied in another program.
    void someoneCopies() {
        ++changes_;
        holds_.reset();
        picture_.reset();
        file_.clear();
        words_.clear();
        tellLost();
    }

    [[nodiscard]] const std::shared_ptr<const Image>& picture() const noexcept { return picture_; }
    [[nodiscard]] const std::wstring& words() const noexcept { return words_; }
    // As if another program kept the clipboard to itself.
    bool isTaken = false;

private:
    void put(SnipNumber snip, std::shared_ptr<const Image> picture, std::wstring file) {
        if (!isTaken) {
            ++changes_;
            holds_ = snip;
            picture_ = std::move(picture);
            file_ = std::move(file);
            words_.clear();
        }
        if (copied_) {
            copied_(snip, !isTaken);
        }
    }

    Copied copied_;
    std::optional<SnipNumber> holds_;
    std::shared_ptr<const Image> picture_;
    std::wstring file_;
    std::wstring words_;
    std::uint32_t changes_ = 0;
};

}  // namespace snip::clipboard

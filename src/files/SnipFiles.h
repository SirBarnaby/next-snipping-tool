#pragma once

#include "core/FileNames.h"
#include "core/Image.h"
#include "core/RecentSnips.h"
#include "core/Saving.h"
#include "files/Disk.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace snip::files {

using Saved = SavedFile;

// Makes the bytes of a file of this format. Called on the thread, and may throw.
using PackAs = std::function<std::vector<std::byte>(const Image& picture, PictureFormat format)>;

// Writes snips and GIFs to disk, one after the other on a thread of its own, so the next snip
// never waits for a file.
//
// Each snip goes into the app's own folder first. That copy is what the clipboard names. Then it
// goes into the chosen folder, if there is one. If that fails it waits, and it still does after
// a restart or a crash. The copy of a snip is a PNG, whatever its file in the folder is.
class SnipFiles {
public:
    // What a file of our own shows.
    enum class Version {
        Taken,    // the snip or GIF as it came
        Changed,  // a new version of it that is saved, or is to be
        Copied,   // one that is only for the clipboard
    };
    // All of these are called on the thread, in order for each snip, and must be quick.
    struct Events {
        std::function<void(SnipNumber snip, const std::wstring& ownFile, Version version)> kept;
        // Our own disk is full, so it is only in memory. It is tried again with each save.
        std::function<void(SnipNumber snip, SaveFailure why)> notKept;
        // `ownFile` is our copy of what was saved.
        std::function<void(SnipNumber snip, const Saved& where, const std::wstring& ownFile)> saved;
        // It waits for its folder now.
        std::function<void(SnipNumber snip, SaveFailure why)> failed;
        // What was handed over couldn't even be kept, so it is still where it was. Nothing about the
        // snip has changed.
        std::function<void(SnipNumber snip, SaveFailure why, Version version)> refused;
    };
    // What a crash or the last sign-out has left. It has a number already and is not tried by
    // itself: give each to save().
    struct Left {
        SnipNumber snip;
        Folder folder;
        std::wstring ownFile;
        std::uint64_t recording;  // 0 for a snip
        std::uint64_t taken;
        std::wstring stem;
        Rect place = {};  // if it was in the list of recent ones
        std::vector<std::wstring> versions = {};
    };

    // `usualFolder` is made if it isn't there. All others have to be. Without `pack` nothing can be saved in another
    // format.
    SnipFiles(std::wstring ownFolder, Events events, WriteNew write = writeNew, std::wstring usualFolder = {}, PackAs pack = {});
    // Finishes what it can in a moment. The rest goes on at the next start.
    ~SnipFiles();
    SnipFiles(const SnipFiles&) = delete;
    SnipFiles& operator=(const SnipFiles&) = delete;

    [[nodiscard]] const std::vector<Left>& leftFromBefore() const noexcept { return left_; }
    // What remember() was given last, before the app was started again. Those have numbers too, and
    // everything can be done with them. What was left isn't in here once more.
    [[nodiscard]] const std::vector<RecentSnip>& recentFromBefore() const noexcept { return recent_; }
    // Numbers below this are taken.
    [[nodiscard]] SnipNumber firstFreeNumber() const noexcept {
        return static_cast<SnipNumber>(left_.size() + recent_.size()) + 1;
    }

    // A new snip. `stem` is its name without the ending.
    void add(SnipNumber snip, std::shared_ptr<const Image> picture, std::wstring stem, Moment taken,
             std::optional<Folder> folder);
    // A finished GIF, closed and on the same disk as our own folder. It is moved there and gets
    // this name. If one of the same recording waits already, this one takes its place, since the
    // same GIF was handed over twice. The same for a snip that was drawn on and never saved.
    // `isPart` is for one that was made of a part of the GIF before. It never takes the place of that,
    // whether that is in its folder by now or still waits for it, but goes beside it.
    void addFile(SnipNumber snip, std::uint64_t recording, std::wstring file, std::wstring stem, Moment taken,
                 std::optional<Folder> folder, bool isPart = false);
    // One that is only for the clipboard. It changes nothing about where the snip is saved, or for
    // which folder it waits. Only a snip that has no place at all goes on as this version.
    void addCopy(SnipNumber snip, std::uint64_t recording, std::wstring file, std::wstring stem, Moment taken);
    // The first save, or another try, or another folder.
    void save(const SaveJob& job);
    // A new version of a GIF that is known already, or was before the app was started again. It
    // is written over `before` if that is still the same file, and beside it otherwise.
    void saveAgain(SnipNumber snip, std::uint64_t recording, std::wstring file, const Saved& before, Moment changed,
                   bool isPart = false);
    // A version for a file that the person chose. It goes over one that is there, and what the snip was saved as
    // before stays as it is.
    void saveAs(SnipNumber snip, std::uint64_t recording, std::wstring file, std::wstring place, Moment changed);
    // The same for what we have already. `ownFile` is the one of our copies that is meant, since a newer one can have
    // been made only for the clipboard.
    void saveOwnAs(SnipNumber snip, std::uint64_t recording, std::wstring ownFile, std::wstring place);

    // Into another folder. The file in the one before goes, if it is still ours.
    void move(SnipNumber snip, Folder folder);
    // Makes a copy of our own from a file that was saved, if it is still the same one. For one that is to
    // be copied or brought back when ours is gone. Tells kept() or refused().
    void keepCopy(SnipNumber snip, std::uint64_t recording, const Saved& saved);

    // Nobody needs our own copy any more. It stays all the same if it still waits for its folder.
    // `versions` are all that kept() has told of, since an older one can still lie there.
    // `alsoGiven` if the copies that other programs got have to go too, because the person has deleted it.
    void dropOwn(SnipNumber snip, std::vector<std::wstring> versions = {}, bool alsoGiven = false);
    // Copies of our own that a newer one has taken the place of, and what other programs got of them. Something may be
    // hidden in the newer one.
    void dropVersions(std::vector<std::wstring> versions);
    // The file that it was saved as is gone, or another snip has taken its place. `isDeleted` if the person wants
    // nothing of it any more, so it isn't saved into a folder that it waits for either.
    void forgetSaved(SnipNumber snip, bool isDeleted = false);

    // Writes the list of what can still be brought back, for the next start.
    void remember(std::vector<RecentSnip> recent);

    // Removes our own copies that are older than a day, or all but the last minute's. What waits
    // to be saved stays, and so do the files that are still needed, such as the clipboard's.
    void cleanUp(bool all, std::vector<std::wstring> needed);
    // Copies that other programs got, and whose time is over.
    void dropOldGiven();

    // Until everything that was handed over so far is done.
    void settle(std::chrono::milliseconds longest);
    // The same, and nothing can be added afterwards.
    bool finish(std::chrono::milliseconds longest);

private:
    struct Item {
        std::shared_ptr<const Image> picture;  // until our own copy is written
        std::wstring stem;
        std::wstring ownFile;  // empty until it is written
        std::uint64_t fileTime = 0;
        std::uint64_t recording = 0;
        Saved saved;  // what was really written, never what is still to be
        // Of the file in the person's folder, if they have chosen it. It says which format that has.
        std::wstring ending = {};
        bool isLeft = false;  // from before the app was started again
        // The GIF before, if this one was made of a part of it. It still waits for the folder too, with a note
        // of its own, and goes first.
        struct Whole {
            std::wstring ownFile;
            std::wstring stem;
            std::uint64_t fileTime = 0;
        };
        std::optional<Whole> whole = {};
    };

    void hand(std::function<void()> work);
    void run() noexcept;
    void findLeft();
    void findRecent();
    // A small file of ours, which is there whole or not at all.
    [[nodiscard]] DWORD writeWords(const std::wstring& path, const std::wstring& words);

    // `folder` is where it is still to be saved, or null.
    [[nodiscard]] DWORD putOwn(SnipNumber snip, Item& item, Version version, const std::wstring& ending, const Folder* folder,
                               const std::function<DWORD(const std::wstring& place)>& put);
    [[nodiscard]] bool keep(SnipNumber snip, Item& item, const Folder* folder, std::vector<std::byte>* packed = nullptr);
    [[nodiscard]] bool takeIn(SnipNumber snip, Item& item, Version version, const std::wstring& file, const Folder* folder);
    // Whether it is saved, or still to be. Then a copy leaves it alone.
    [[nodiscard]] static bool hasPlace(const Item& item);
    [[nodiscard]] std::wstring freePlace(const std::wstring& stem, const std::wstring& ending) const;
    [[nodiscard]] static std::wstring endingFor(const Item& item);  // of its file in the person's folder
    // What our copy is as that file. Without room on our disk it is only in memory. If there is nothing, it has told
    // failed().
    [[nodiscard]] std::optional<std::vector<std::byte>> bytesFor(SnipNumber snip, const Item& item);
    // Reads what lies in the person's folder. That can be a server that doesn't answer.
    [[nodiscard]] std::optional<std::vector<std::byte>> readSaved(const Saved& saved);
    void dropWaiting(SnipNumber newOne, std::uint64_t recording);
    void takeOver(SnipNumber snip, Item next, bool isPart);
    [[nodiscard]] DWORD deliverWhole(Item& item, const std::wstring& folder);
    // `asIs` are the bytes of its file, if that was written before.
    void deliver(SnipNumber snip, Item& item, const Folder& folder, std::vector<std::byte> asIs = {});
    void replaceSaved(SnipNumber snip, std::uint64_t recording, const std::wstring& file, const Saved& given, Moment changed,
                      bool isPart);
    // Over `target` if that is still as its stamp says, and beside it otherwise. `saved` is what the snip has until then.
    void putAt(SnipNumber snip, std::uint64_t recording, const std::wstring& file, const Saved& target, const Saved& saved, Moment changed,
               bool isPart);
    void deliverOver(SnipNumber snip, Item& item, const Saved& target);
    void tell(SnipNumber snip, Item& item, const Written& file, const std::wstring& folder);
    [[nodiscard]] DWORD note(const std::wstring& ownFile, const Item& item, const Folder& folder);

    std::wstring ownFolder_;
    std::wstring usualFolder_;
    Events events_;
    WriteNew write_;
    PackAs pack_;
    std::vector<Left> left_;
    std::vector<RecentSnip> recent_;
    std::map<SnipNumber, Item> items_;  // only on the thread, once it runs

    std::mutex mutex_;
    std::condition_variable changed_;
    std::deque<std::function<void()>> work_;
    std::optional<std::vector<RecentSnip>> toRemember_;  // the newest list, once for all that wait
    bool isBusy_ = false;
    bool isEnding_ = false;
    // The program ends, so only what isn't on our own disk yet is still written.
    std::atomic<bool> isHurrying_ = false;
    std::atomic<bool> isDelivering_ = false;
    std::thread thread_;
};

}  // namespace snip::files

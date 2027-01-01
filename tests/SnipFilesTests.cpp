// Writes real files, in a folder of its own under the user's temporary files, which is removed
// again. One test ends a process in the middle of its work.

#include "Check.h"
#include "OnWindows.h"
#include "files/GivenCopies.h"
#include "files/Png.h"
#include "files/SnipFiles.h"

#include <aclapi.h>
#include <objbase.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace snip;
using namespace snip::files;
using namespace std::chrono_literals;
namespace fs = std::filesystem;

namespace {

std::shared_ptr<const Image> picture(std::uint8_t shade, std::uint32_t width = 60, std::uint32_t height = 40) {
    Image image(width, height);
    for (std::size_t i = 0; i < image.pixels().size(); ++i) {
        image.pixels()[i] = i % 4 == 3 ? std::byte{0xFF} : std::byte{shade};
    }
    return std::make_shared<const Image>(std::move(image));
}

// Everything that was reported, for looking at once the work is done.
struct Report {
    std::mutex mutex;
    std::map<SnipNumber, std::wstring> kept;
    std::map<SnipNumber, Saved> saved;
    std::map<SnipNumber, SaveFailure> failed;
    std::vector<SnipNumber> notKept;
    std::vector<SnipNumber> savedInOrder;
    std::map<SnipNumber, SnipFiles::Version> versions;  // of what was kept last
    std::map<SnipNumber, SnipFiles::Version> refused;

    SnipFiles::Events events() {
        return {.kept =
                    [this](SnipNumber snip, const std::wstring& file, SnipFiles::Version version) {
                        const std::scoped_lock lock(mutex);
                        kept[snip] = file;
                        versions[snip] = version;
                    },
                .notKept =
                    [this](SnipNumber snip, SaveFailure) {
                        const std::scoped_lock lock(mutex);
                        notKept.push_back(snip);
                    },
                .saved =
                    [this](SnipNumber snip, const Saved& where, const std::wstring&) {
                        const std::scoped_lock lock(mutex);
                        saved[snip] = where;
                        savedInOrder.push_back(snip);
                        failed.erase(snip);
                    },
                .failed =
                    [this](SnipNumber snip, SaveFailure why) {
                        const std::scoped_lock lock(mutex);
                        failed[snip] = why;
                    },
                .refused =
                    [this](SnipNumber snip, SaveFailure, SnipFiles::Version version) {
                        const std::scoped_lock lock(mutex);
                        refused[snip] = version;
                    }};
    }
};

Folder folderAt(const fs::path& path) {
    return {.path = path.wstring(), .name = path.filename().wstring()};
}

std::vector<std::wstring> namesIn(const fs::path& folder) {
    std::vector<std::wstring> names;
    if (fs::exists(folder)) {
        for (const auto& entry : fs::directory_iterator(folder)) {
            names.push_back(entry.path().filename().wstring());
        }
    }
    std::ranges::sort(names, [](const std::wstring& a, const std::wstring& b) {
        return CompareStringEx(LOCALE_NAME_INVARIANT, SORT_DIGITSASNUMBERS, a.c_str(), -1, b.c_str(), -1, nullptr, nullptr,
                               0) == CSTR_LESS_THAN;
    });
    return names;
}

bool isWholePng(const fs::path& file) {
    const auto bytes = readWhole(file.wstring());
    constexpr std::byte End[] = {std::byte{0x49}, std::byte{0x45}, std::byte{0x4E}, std::byte{0x44}};
    return bytes && bytes->size() > 60 && std::equal(std::begin(End), std::end(End), bytes->end() - 8);
}

void savesAFastSeries(const test::OwnFolder& test) {
    const fs::path work = test / L"series";
    fs::create_directories(work);
    Report report;
    const Moment taken = Moment::now();
    {
        SnipFiles files((test / L"own1").wstring(), report.events());
        FileNames names;
        const auto start = std::chrono::steady_clock::now();
        for (SnipNumber snip = 1; snip <= 20; ++snip) {
            files.add(snip, picture(static_cast<std::uint8_t>(snip * 10)), names.next(FileKind::Snip, taken.wall), taken,
                      folderAt(work));
        }
        const std::chrono::duration<double, std::milli> waited = std::chrono::steady_clock::now() - start;
        std::printf("handing over 20 snips: %.2f ms\n", waited.count());
        CHECK(waited < 2s);  // a moment on a busy PC, and mostly under a millisecond
        CHECK(files.finish(10s));
    }
    const auto names = namesIn(work);
    CHECK(names.size() == 20 && report.saved.size() == 20 && std::ranges::is_sorted(report.savedInOrder));
    for (SnipNumber snip = 1; snip <= 20 && snip <= names.size(); ++snip) {
        const fs::path file = work / names[static_cast<std::size_t>(snip) - 1];  // as File Explorer sorts them
        CHECK(file.wstring() == report.saved[snip].place);
        CHECK(isWholePng(file) && stampOf(file.wstring()) == report.saved[snip].stamp);
    }
    CHECK(namesIn(test / L"own1").size() == 20);  // our own copies, and no note or half file
}

void waitsForAFolder(const test::OwnFolder& test) {
    const fs::path work = test / L"comes and goes";
    const Folder folder = folderAt(work);
    Report report;
    {
        SnipFiles files((test / L"own2").wstring(), report.events());
        CHECK(files.leftFromBefore().empty() && files.firstFreeNumber() == 1);
        files.add(1, picture(1), L"one", Moment::now(), folder);
        files.add(2, picture(2), L"two", Moment::now(), folder);
        CHECK(files.finish(10s));
    }
    CHECK(report.failed.size() == 2 && report.failed[1] == SaveFailure::FolderGone);
    CHECK(!fs::exists(work));  // nobody makes it again in silence
    CHECK(namesIn(test / L"own2").size() == 4);

    fs::create_directories(work);
    Report later;
    {
        SnipFiles files((test / L"own2").wstring(), later.events());  // as after a restart
        const auto left = files.leftFromBefore();
        CHECK(left.size() == 2 && files.firstFreeNumber() == 3);
        for (const auto& each : left) {
            CHECK(each.folder == folder && each.folder.name == folder.name);
            files.save({.snip = each.snip, .folder = each.folder});
        }
        CHECK(files.finish(10s));
    }
    CHECK(later.saved.size() == 2 && later.failed.empty());
    CHECK((namesIn(work) == std::vector<std::wstring>{L"one.png", L"two.png"}));
    CHECK(SnipFiles((test / L"own2").wstring(), later.events()).leftFromBefore().empty());
}

void neverTouchesOtherFiles(const test::OwnFolder& test) {
    const fs::path work = test / L"names";
    fs::create_directories(work);
    CHECK(writeNew((work / L"one.png").wstring(), std::as_bytes(std::span("theirs"))) == ERROR_SUCCESS);
    Report report;
    SnipFiles files((test / L"own3").wstring(), report.events());
    files.add(1, picture(1), L"one", Moment::now(), folderAt(work));
    files.add(2, picture(2), L"one_2", Moment::now(), folderAt(work));
    CHECK(files.finish(10s));
    CHECK((namesIn(work) == std::vector<std::wstring>{L"one.png", L"one_2.png", L"one_3.png"}));
    CHECK(sizeOf((work / L"one.png").wstring()) == 7);
    CHECK(report.saved[1].place.ends_with(L"one_2.png") && report.saved[2].place.ends_with(L"one_3.png"));
}

// Nobody may put a file into this folder until it goes.
class LockedFolder {
public:
    explicit LockedFolder(std::wstring path) : path_(std::move(path)) {
        EXPLICIT_ACCESSW no{};
        wchar_t everyone[] = L"CURRENT_USER";
        BuildExplicitAccessWithNameW(&no, everyone, FILE_ADD_FILE, DENY_ACCESS, NO_INHERITANCE);
        GetNamedSecurityInfoW(path_.c_str(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, &before_, nullptr,
                              &descriptor_);
        PACL list = nullptr;
        SetEntriesInAclW(1, &no, before_, &list);
        SetNamedSecurityInfoW(path_.data(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, list, nullptr);
        LocalFree(list);
    }
    ~LockedFolder() {
        SetNamedSecurityInfoW(path_.data(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, before_, nullptr);
        LocalFree(descriptor_);
    }
    LockedFolder(const LockedFolder&) = delete;
    LockedFolder& operator=(const LockedFolder&) = delete;

private:
    std::wstring path_;
    PACL before_ = nullptr;
    PSECURITY_DESCRIPTOR descriptor_ = nullptr;
};

void saysWhatIsWrong(const test::OwnFolder& test) {
    const fs::path locked = test / L"locked";
    fs::create_directories(locked);
    Report report;
    {
        const LockedFolder lock(locked.wstring());
        SnipFiles files((test / L"own4").wstring(), report.events());
        files.add(1, picture(1), L"one", Moment::now(), folderAt(locked));
        files.add(2, picture(2), L"two", Moment::now(), Folder{.path = L"B:\\nowhere", .name = L"nowhere"});
        CHECK(files.finish(10s));
    }
    CHECK(report.failed[1] == SaveFailure::NoPermission);
    CHECK(report.failed[2] == SaveFailure::DriveGone);
    CHECK(reasonFor(ERROR_BAD_NETPATH, L"\\\\server\\share") == SaveFailure::NetworkGone);
    CHECK(reasonFor(ERROR_SHARING_VIOLATION, L"C:\\") == SaveFailure::FileInUse);
}

void survivesAFullDisk(const test::OwnFolder& test) {
    const fs::path own = test / L"own5";
    const fs::path work = test / L"full";
    fs::create_directories(work);
    std::atomic<bool> ownIsFull = true;
    std::atomic<bool> workIsFull = true;
    Report report;
    SnipFiles files(own.wstring(), report.events(), [&](const std::wstring& path, std::span<const std::byte> bytes) {
        const bool isOwn = path.starts_with(own.wstring());
        if (isOwn ? ownIsFull : workIsFull) {
            (void)writeNew(path, bytes.first(bytes.size() / 2));  // as much as there was room for
            return static_cast<DWORD>(ERROR_DISK_FULL);
        }
        return writeNew(path, bytes);
    });
    const auto settle = [&](auto holds) {
        return test::waitFor(
            [&] {
                const std::scoped_lock lock(report.mutex);
                return holds();
            },
            test::sleepBriefly);
    };
    files.add(1, picture(1), L"one", Moment::now(), folderAt(work));
    CHECK(settle([&] { return report.failed.contains(1); }));
    CHECK(report.notKept == std::vector<SnipNumber>{1} && report.failed[1] == SaveFailure::DiskFull);
    CHECK(namesIn(own).empty() && namesIn(work).empty());  // no half files

    ownIsFull = false;  // our own disk has room again, so it is safe there
    files.save({.snip = 1, .folder = folderAt(work)});
    CHECK(settle([&] { return report.kept.contains(1); }));
    workIsFull = false;
    files.save({.snip = 1, .folder = folderAt(work)});
    CHECK(settle([&] { return report.saved.contains(1); }));
    CHECK(isWholePng(work / L"one.png"));
}

void writesOverOnlyTheSameFile(const test::OwnFolder& test) {
    const fs::path work = test / L"edited";
    fs::create_directories(work);
    const auto finished = [&](const char* words) {
        const std::wstring path = (test / L"finished.gif").wstring();
        CHECK(writeNew(path, std::as_bytes(std::span(words, std::strlen(words)))) == ERROR_SUCCESS);
        return path;
    };
    const auto wordsIn = [](const std::wstring& path) {
        const auto bytes = readWhole(path);
        return bytes ? std::string(reinterpret_cast<const char*>(bytes->data()), bytes->size()) : std::string("gone");
    };
    const auto after = [&](const Saved& before, const char* words) {
        Report report;
        SnipFiles files((test / L"own6").wstring(), report.events());
        files.saveAgain(7, 70, finished(words), before, Moment::now());
        CHECK(files.finish(10s));
        CHECK(!fs::exists(test / L"finished.gif"));  // it was taken in
        CHECK(report.failed.empty() || report.saved.empty());
        return std::pair(report.saved[7], report.failed);
    };
    Report first;
    {
        SnipFiles files((test / L"own6").wstring(), first.events());
        files.addFile(7, 70, finished("first"), L"Recording 1", Moment::now(), folderAt(work));
        CHECK(files.finish(10s));
    }
    const Saved one = first.saved[7];
    CHECK(one.place == (work / L"Recording 1.gif").wstring() && wordsIn(one.place) == "first");

    Sleep(20);  // so that the time of the file is another one
    const Saved two = after(one, "second").first;
    CHECK(two.place == one.place && two.stamp != one.stamp && wordsIn(two.place) == "second");

    const Saved three = after(one, "third").first;  // the stamp is out of date, so it isn't ours
    CHECK(three.place == (work / L"Recording 1_2.gif").wstring() && wordsIn(three.place) == "third");
    CHECK(wordsIn(two.place) == "second");

    fs::remove(three.place);
    CHECK(after(three, "fourth").first.place == three.place);  // the name is free again

    const Saved now{.place = two.place, .stamp = stampOf(two.place)};
    {
        const Handle open(CreateFileW(two.place.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr));
        const auto [saved, failed] = after(now, "fifth");
        CHECK(failed.contains(7) && failed.at(7) == SaveFailure::FileInUse);
    }
    CHECK(wordsIn(two.place) == "second");
    // It waits, also after a restart. Then the editor hands the same GIF over once more, because
    // it never got an answer. There must not be two of them in the end.
    Report late;
    SnipFiles files((test / L"own6").wstring(), late.events());
    CHECK(files.leftFromBefore().size() == 1 && files.leftFromBefore()[0].recording == 70);
    files.addFile(2, 70, finished("sixth"), L"Recording 1", Moment::now(), folderAt(test / L"not there"));
    CHECK(files.finish(10s));
    std::size_t waiting = 0;
    for (const std::wstring& name : namesIn(test / L"own6")) {
        if (name.ends_with(L".waiting")) {
            ++waiting;
            CHECK(wordsIn((test / L"own6" / name.substr(0, name.size() - 8)).wstring()) == "sixth");
        }
    }
    CHECK(waiting == 1);
}

// Says which format and which shade, in place of a real file.
std::vector<std::byte> packed(const Image& picture, PictureFormat format) {
    return {static_cast<std::byte>(format), picture.pixels()[0]};
}
bool isPacked(const std::wstring& file, PictureFormat format, std::uint8_t shade) {
    return readWhole(file) == std::vector{static_cast<std::byte>(format), std::byte{shade}};
}

void keepsTheFormatThatWasChosen(const test::OwnFolder& test) {
    const fs::path own = test / L"own formats";
    const fs::path work = test / L"formats";
    const fs::path other = test / L"other formats";
    const fs::path missing = test / L"no such folder";
    fs::create_directories(work);
    fs::create_directories(other);
    const auto finished = [&](std::uint8_t shade) {
        const std::wstring path = (test / L"drawn.png").wstring();
        CHECK(writeNew(path, toPng(*picture(shade))) == ERROR_SUCCESS);
        return path;
    };
    const std::wstring there = (work / L"mine.jpg").wstring();
    {
        Report report;
        SnipFiles files(own.wstring(), report.events(), writeNew, {}, packed);
        const auto settle = [&] {
            files.settle(10s);
            const std::scoped_lock lock(report.mutex);
            return std::pair(report.saved[1], report.failed);
        };
        files.add(1, picture(1), L"one", Moment::now(), std::nullopt);
        (void)settle();
        files.saveOwnAs(1, 0, report.kept[1], there);
        const Saved jpg = settle().first;
        CHECK(jpg.place == there && isPacked(there, PictureFormat::Jpg, 1) && isWholePng(own / L"one.png"));
        CHECK((namesIn(own) == std::vector<std::wstring>{L"one.png"}));  // and no note

        // Drawn on and saved once more
        files.saveAgain(1, 0, finished(2), jpg, Moment::now());
        const Saved drawn = settle().first;
        CHECK(drawn.place == there && isPacked(there, PictureFormat::Jpg, 2) && namesIn(work).size() == 1);
        CHECK(isWholePng(report.kept[1]));

        files.move(1, folderAt(other));
        CHECK(settle().first.place == (other / L"mine.jpg").wstring() && isPacked((other / L"mine.jpg").wstring(), PictureFormat::Jpg, 2));
        CHECK(namesIn(work).empty());

        // Over a file that is there, which Windows' window has asked about
        CHECK(writeNew((work / L"theirs.gif").wstring(), std::as_bytes(std::span("theirs"))) == ERROR_SUCCESS);
        files.saveOwnAs(1, 0, report.kept[1], (work / L"theirs.gif").wstring());
        CHECK(settle().first.place == (work / L"theirs.gif").wstring() && isPacked((work / L"theirs.gif").wstring(), PictureFormat::Gif, 2));
        CHECK(namesIn(other).size() == 1);  // the earlier file stays

        // An editor has made a newer one only for the clipboard, and that is what shows.
        files.addCopy(1, 0, finished(3), L"one", Moment::now());
        (void)settle();
        files.saveOwnAs(1, 0, report.kept[1], (work / L"newer.JPEG").wstring());
        CHECK(settle().first.place == (work / L"newer.JPEG").wstring() && isPacked((work / L"newer.JPEG").wstring(), PictureFormat::Jpg, 3));

        files.saveOwnAs(1, 0, report.kept[1], (missing / L"late.gif").wstring());
        const auto failed = settle().second;
        CHECK(failed.contains(1) && failed.at(1) == SaveFailure::FolderGone);
        CHECK(files.finish(10s));
    }
    {
        Report report;
        SnipFiles files(own.wstring(), report.events(), writeNew, {}, packed);  // as after a restart
        CHECK(files.leftFromBefore().size() == 1 && files.leftFromBefore()[0].stem == L"late");
        fs::create_directories(missing);
        files.save({.snip = 1, .folder = folderAt(missing)});
        CHECK(files.finish(10s));
        CHECK(report.saved[1].place == (missing / L"late.gif").wstring() && isPacked(report.saved[1].place, PictureFormat::Gif, 3));
    }
    {
        // Ours is gone, and it is brought back from the person's own file. The clipboard needs a PNG.
        Report report;
        std::vector<std::byte> made;  // the same picture again would be a worse JPG each time
        SnipFiles files(own.wstring(), report.events(), writeNew, {}, [&made](const Image& shown, PictureFormat) {
            made = made.empty() ? toPng(shown) : std::vector{std::byte{0}};
            return made;
        });
        files.add(1, picture(6), L"six", Moment::now(), std::nullopt);
        files.settle(10s);
        files.saveOwnAs(1, 0, report.kept[1], (work / L"six.jpg").wstring());
        files.dropOwn(1, {report.kept[1]});
        files.settle(10s);
        CHECK(!fs::exists(report.kept[1]) && fs::exists(work / L"six.jpg"));
        files.keepCopy(1, 0, report.saved[1]);
        files.settle(10s);
        CHECK(report.kept[1].ends_with(L"six.png") && isWholePng(report.kept[1]));
        files.move(1, folderAt(other));
        CHECK(files.finish(10s));
        CHECK(report.saved[1].place == (other / L"six.jpg").wstring() && !fs::exists(work / L"six.jpg"));
        CHECK(isWholePng(other / L"six.jpg"));  // the very same bytes
    }
    {
        // One that can't be packed is no reason to lose anything.
        Report report;
        SnipFiles files(own.wstring(), report.events());
        files.add(9, picture(5), L"nine", Moment::now(), std::nullopt);
        files.settle(10s);
        files.saveOwnAs(9, 0, report.kept[9], (work / L"nine.jpg").wstring());
        files.settle(10s);
        CHECK(report.failed.contains(9) && !fs::exists(work / L"nine.jpg") && fs::exists(own / L"nine.png.waiting"));
        // Our own copy of a recording is a GIF already.
        const std::wstring gif = (test / L"made.gif").wstring();
        CHECK(writeNew(gif, std::as_bytes(std::span("GIF"))) == ERROR_SUCCESS);
        files.addFile(8, 80, gif, L"eight", Moment::now(), std::nullopt);
        files.settle(10s);
        files.saveOwnAs(8, 80, report.kept[8], (work / L"eight.gif").wstring());
        CHECK(files.finish(10s));
        CHECK(sizeOf((work / L"eight.gif").wstring()) == 4 && report.saved[8].place.ends_with(L"eight.gif"));
    }
}

// The editor could read only the start of a GIF that breaks off. What was made of that is never in its place.
void keepsTheWholeOneBesideAPart(const test::OwnFolder& test) {
    const fs::path own = test / L"own part";
    const auto finished = [&](const char* words) {
        const std::wstring path = (test / L"part.gif").wstring();
        CHECK(writeNew(path, std::as_bytes(std::span(words, std::strlen(words)))) == ERROR_SUCCESS);
        return path;
    };
    const auto handOver = [&](SnipFiles& files, const char* words, const auto& how) {
        how(finished(words));
        files.settle(10s);
        CHECK(!fs::exists(test / L"part.gif"));
    };
    const auto wordsIn = [](const fs::path& path) {
        const auto bytes = readWhole(path.wstring());
        return bytes ? std::string(reinterpret_cast<const char*>(bytes->data()), bytes->size()) : std::string("gone");
    };
    const auto waiting = [&] {
        return std::ranges::count_if(namesIn(own), [](const std::wstring& name) { return name.ends_with(L".waiting"); });
    };
    const auto hasBoth = [&](const fs::path& work, const char* whole, const char* other) {
        return namesIn(work) == std::vector<std::wstring>{L"Recording 1.gif", L"Recording 1_2.gif"} && wordsIn(work / L"Recording 1.gif") == whole &&
               wordsIn(work / L"Recording 1_2.gif") == other;
    };

    const fs::path work = test / L"parts";
    fs::create_directories(work);
    {
        Report report;
        SnipFiles files(own.wstring(), report.events());
        handOver(files, "whole", [&](auto file) { files.addFile(1, 70, file, L"Recording 1", Moment::now(), folderAt(work)); });
        const Saved whole = report.saved[1];
        handOver(files, "part", [&](auto file) { files.saveAgain(1, 70, file, whole, Moment::now(), true); });
        CHECK(hasBoth(work, "whole", "part"));
        // The next one was made of all of that.
        handOver(files, "part, changed", [&](auto file) { files.saveAgain(1, 70, file, report.saved[1], Moment::now()); });
        CHECK(hasBoth(work, "whole", "part, changed"));
    }
    // Whoever hands it over doesn't know yet that the whole one is saved.
    const fs::path quick = test / L"quick parts";
    fs::create_directories(quick);
    {
        Report report;
        SnipFiles files(own.wstring(), report.events());
        handOver(files, "whole", [&](auto file) { files.addFile(1, 71, file, L"Recording 1", Moment::now(), folderAt(quick)); });
        handOver(files, "part", [&](auto file) { files.addFile(1, 71, file, L"Recording 1", Moment::now(), folderAt(quick), true); });
        CHECK(hasBoth(quick, "whole", "part"));
    }
    // The folder can't be reached, so both wait for it. That can be until after the next start of the app.
    for (const bool startsAgain : {false, true}) {
        const fs::path late = test / (startsAgain ? L"late parts" : L"later parts");
        Report report;
        auto files = std::make_unique<SnipFiles>(own.wstring(), report.events());
        handOver(*files, "whole", [&](auto file) { files->addFile(1, 72, file, L"Recording 1", Moment::now(), folderAt(late)); });
        handOver(*files, "part", [&](auto file) { files->addFile(1, 72, file, L"Recording 1", Moment::now(), folderAt(late), true); });
        CHECK(waiting() == 2 && report.failed.contains(1));
        SnipNumber part = 1;
        if (startsAgain) {
            files.reset();
            files = std::make_unique<SnipFiles>(own.wstring(), report.events());
            const auto& left = files->leftFromBefore();
            const auto it = std::ranges::find(left, 72u, &SnipFiles::Left::recording);
            CHECK(left.size() == 2 && it != left.end());
            part = it == left.end() ? 1 : it->snip;
        }
        handOver(*files, "part, changed", [&](auto file) { files->addFile(part, 72, file, L"Recording 1", Moment::now(), folderAt(late)); });
        CHECK(waiting() == 2);
        fs::create_directories(late);
        if (startsAgain) {
            files->save({.snip = part == 1 ? 2u : 1u, .folder = folderAt(late)});
        }
        files->save({.snip = part, .folder = folderAt(late)});
        files->settle(10s);
        CHECK(waiting() == 0 && hasBoth(late, "whole", "part, changed"));
    }
}

// The person agrees to write over a file of theirs, and then it doesn't work.
void leavesTheirsAloneAfterAFailure(const test::OwnFolder& test) {
    const std::wstring own = (test / L"own theirs").wstring();
    const fs::path work = test / L"theirs";
    const fs::path full = test / L"full disk";
    for (const fs::path& each : {work, full, test / L"new home"}) {
        fs::create_directories(each);
    }
    const std::wstring theirs = (full / L"theirs.jpg").wstring();
    CHECK(writeNew(theirs, std::as_bytes(std::span("theirs"))) == ERROR_SUCCESS);
    const auto drawn = [&](std::uint8_t shade) {
        const std::wstring path = (test / L"drawn.png").wstring();
        CHECK(writeNew(path, toPng(*picture(shade))) == ERROR_SUCCESS);
        return path;
    };
    Report report;
    SnipFiles files(
        own, report.events(),
        [&](const std::wstring& path, std::span<const std::byte> bytes) {
            return path.starts_with(full.wstring()) ? static_cast<DWORD>(ERROR_DISK_FULL) : writeNew(path, bytes);
        },
        {}, packed);
    for (const SnipNumber snip : {1, 2}) {
        const std::wstring name = L"snip " + std::to_wstring(snip);
        files.add(snip, picture(1), name, Moment::now(), folderAt(work));
        files.settle(10s);
        const Saved before = report.saved[snip];
        snip == 1 ? files.saveAs(snip, 0, drawn(2), theirs, Moment::now()) : files.saveOwnAs(snip, 0, report.kept[snip], theirs);
        files.settle(10s);
        CHECK(report.failed.contains(snip) && readWhole(theirs)->size() == sizeof "theirs");
        // What is saved after that goes where the snip really is.
        files.saveAgain(snip, 0, drawn(3), before, Moment::now());
        files.settle(10s);
        CHECK(report.saved[snip].place == before.place && isWholePng(before.place));
        snip == 1 ? files.saveAs(snip, 0, drawn(4), theirs, Moment::now()) : files.saveOwnAs(snip, 0, report.kept[snip], theirs);
        files.move(snip, folderAt(test / L"new home"));
        files.settle(10s);
        CHECK(fs::path(report.saved[snip].place).parent_path() == test / L"new home" && !fs::exists(before.place));
        CHECK(fs::exists(theirs) && readWhole(theirs)->size() == sizeof "theirs");
    }
}

void movesAndCopies(const test::OwnFolder& test) {
    const fs::path from = test / L"from";
    const fs::path to = test / L"to";
    fs::create_directories(from);
    fs::create_directories(to);
    Report report;
    SnipFiles files((test / L"own8").wstring(), report.events());
    files.add(1, picture(1), L"one", Moment::now(), folderAt(from));
    files.move(1, folderAt(to));
    files.move(1, folderAt(test / L"not there"));  // fails, and nothing is lost
    CHECK(files.finish(10s));
    CHECK(namesIn(from).empty() && namesIn(to) == std::vector<std::wstring>{L"one.png"});
    CHECK(report.failed.contains(1) && report.saved[1].place == (to / L"one.png").wstring());

    Report later;
    const Saved saved = report.saved[1];
    SnipFiles again((test / L"own9").wstring(), later.events());
    again.keepCopy(5, 50, saved);
    again.keepCopy(6, 60, {.place = saved.place, .stamp = saved.stamp + 1});  // someone has changed it
    CHECK(again.finish(10s));
    CHECK(later.kept.contains(5) && !later.kept.contains(6) && later.refused.contains(6) && later.failed.empty());
    CHECK(isWholePng(later.kept[5]) && namesIn(to).size() == 1);
}

void putsAQuickChangeOverTheFirst(const test::OwnFolder& test) {
    // A snip is drawn on before anyone has heard that its first version was saved.
    const fs::path own = test / L"own8";
    const fs::path work = test / L"quick";
    fs::create_directories(work);
    Report report;
    SnipFiles files(own.wstring(), report.events());
    files.add(1, picture(1), L"quick", Moment::now(), folderAt(work));
    const auto change = [&](std::uint8_t shade) {
        const std::wstring file = (test / L"changed.png").wstring();
        CHECK(writeNew(file, toPng(*picture(shade))) == ERROR_SUCCESS);
        return file;
    };
    files.addFile(1, 0, change(2), L"quick", Moment::now(), folderAt(work));
    CHECK(test::waitFor([&] { return !fs::exists(test / L"changed.png"); }, test::sleepBriefly));
    CHECK(files.finish(10s));
    CHECK(namesIn(work) == std::vector<std::wstring>{L"quick.png"} && readWhole((work / L"quick.png").wstring()) == toPng(*picture(2)));

    // But not once that file was deleted. Then it is a new one, in the folder that is wanted now.
    SnipFiles later(own.wstring(), report.events());
    fs::create_directories(test / L"elsewhere");
    later.add(5, picture(5), L"gone", Moment::now(), folderAt(work));
    later.forgetSaved(5);
    later.addFile(5, 0, change(6), L"gone", Moment::now(), folderAt(test / L"elsewhere"));
    CHECK(later.finish(10s));
    CHECK(namesIn(test / L"elsewhere") == std::vector<std::wstring>{L"gone.png"});
}

void copiesLeaveTheRestAlone(const test::OwnFolder& test) {
    const fs::path own = test / L"own10";
    const fs::path work = test / L"copied";
    const fs::path other = test / L"copied elsewhere";
    fs::create_directories(work);
    fs::create_directories(other);
    const auto drawn = [&](std::uint8_t shade) {
        const std::wstring file = (test / L"drawn.png").wstring();
        CHECK(writeNew(file, toPng(*picture(shade))) == ERROR_SUCCESS);
        return file;
    };
    const auto isGone = [&] { return test::waitFor([&] { return !fs::exists(test / L"drawn.png"); }, test::sleepBriefly); };
    const auto shows = [](const fs::path& file, std::uint8_t shade) { return readWhole(file.wstring()) == toPng(*picture(shade)); };
    Report report;
    {
        SnipFiles files(own.wstring(), report.events());
        // One waits for its folder. That it was copied since is no reason to forget it.
        files.add(1, picture(1), L"waits", Moment::now(), folderAt(test / L"not there yet"));
        files.addCopy(1, 0, drawn(11), L"waits", Moment::now());
        CHECK(isGone());
        // One is saved. Moved, it goes as it was saved, and nothing stays behind.
        files.add(2, picture(2), L"saved", Moment::now(), folderAt(work));
        files.addCopy(2, 0, drawn(12), L"saved", Moment::now());
        CHECK(isGone());
        files.move(2, folderAt(other));
        // One has no place at all, so it goes on as it was copied.
        files.add(3, picture(3), L"only copied", Moment::now(), std::nullopt);
        files.addCopy(3, 0, drawn(13), L"only copied", Moment::now());
        CHECK(isGone());
        files.save({.snip = 3, .folder = folderAt(work)});
        CHECK(files.finish(10s));
    }
    CHECK(report.versions[1] == SnipFiles::Version::Copied && shows(report.kept[1], 11));
    CHECK(namesIn(work) == std::vector<std::wstring>{L"only copied.png"} && shows(work / L"only copied.png", 13));
    CHECK(namesIn(other) == std::vector<std::wstring>{L"saved.png"} && shows(other / L"saved.png", 2));

    fs::create_directories(test / L"not there yet");
    Report later;
    SnipFiles files(own.wstring(), later.events());
    CHECK(files.leftFromBefore().size() == 1);
    for (const auto& left : files.leftFromBefore()) {
        files.save({.snip = left.snip, .folder = left.folder});
    }
    // A file that isn't there can't be taken, and then everything stays as it is.
    files.addCopy(7, 0, (test / L"nothing.png").wstring(), L"nothing", Moment::now());
    files.addFile(8, 0, (test / L"nothing.png").wstring(), L"nothing", Moment::now(), folderAt(work));
    CHECK(files.finish(10s));
    CHECK(shows(test / L"not there yet" / L"waits.png", 1));
    CHECK(later.refused[7] == SnipFiles::Version::Copied && later.refused.contains(8) && later.failed.empty());
}

void cleansUp(const test::OwnFolder& test) {
    const fs::path own = test / L"own7";
    Report report;
    Moment old = Moment::now();
    old.fileTime -= 25ull * 60 * 60 * 10'000'000;
    SnipFiles files(own.wstring(), report.events());
    files.add(1, picture(1), L"old", old, std::nullopt);
    files.add(2, picture(2), L"on the clipboard", old, std::nullopt);
    files.add(3, picture(3), L"waits", old, folderAt(test / L"not there"));
    files.add(4, picture(4), L"new", Moment::now(), std::nullopt);
    // Somebody has opened a copy of ours and saved another picture beside it.
    CHECK(writeNew((own / L"theirs.jpg").wstring(), toPng(*picture(9))) == ERROR_SUCCESS);
    fs::last_write_time(own / L"theirs.jpg", fs::file_time_type::clock::now() - 25h);
    files.cleanUp(false, {(own / L"on the clipboard.png").wstring()});
    files.add(5, picture(5), L"after", old, std::nullopt);
    CHECK(files.finish(10s));
    CHECK((namesIn(own) == std::vector<std::wstring>{L"after.png", L"new.png", L"on the clipboard.png", L"theirs.jpg",
                                                     L"waits.png", L"waits.png.waiting"}));

    // Everything goes that isn't needed, but not what has only just come.
    SnipFiles again(own.wstring(), report.events());
    again.cleanUp(true, {});
    CHECK(again.finish(10s));
    CHECK((namesIn(own) == std::vector<std::wstring>{L"new.png", L"theirs.jpg", L"waits.png", L"waits.png.waiting"}));
}

// Takes back the time at which a copy was given, as its note has it.
void makeOlder(const std::wstring& note, std::uint64_t by) {
    const auto bytes = readWhole(note);
    std::wstring words(bytes ? bytes->size() / sizeof(wchar_t) : 0, L'\0');
    std::memcpy(words.data(), bytes ? bytes->data() : nullptr, words.size() * sizeof(wchar_t));
    const std::size_t given = words.find(L'\n') + 1;
    const std::size_t until = words.find(L'\n', given) + 1;
    const std::size_t rest = words.find(L'\n', until);
    const auto older = [by](const std::wstring& number) { return std::to_wstring(std::stoull(number) - by); };
    words = words.substr(0, given) + older(words.substr(given, until - 1 - given)) + L'\n' + older(words.substr(until, rest - until)) + words.substr(rest);
    CHECK(DeleteFileW(note.c_str()) && writeNew(note, std::as_bytes(std::span(words))) == ERROR_SUCCESS);
}

void givesCopiesAway(const test::OwnFolder& test) {
    const std::wstring own = (test / L"giving").wstring();
    const std::wstring opened = own + L"\\Opened";
    const auto noteOf = [&](const wchar_t* name) { return own + L"\\" + name + L".given"; };
    const auto there = [&] { return namesIn(opened); };
    using Names = std::vector<std::wstring>;
    const std::vector<std::byte> bytes = toPng(*picture(1));
    CHECK(giveCopy(own, L"a.png", bytes).error != ERROR_SUCCESS);  // there is no folder of ours
    fs::create_directories(own);
    const Written first = giveCopy(own, L"a.png", bytes);
    CHECK(first.path == opened + L"\\a.png" && readWhole(first.path) == bytes);
    CHECK(GetFileAttributesW(first.path.c_str()) == FILE_ATTRIBUTE_READONLY);
    CHECK(giveCopy(own, L"a.png", bytes).path == first.path);  // the same once more
    const Written other = giveCopy(own, L"a.png", toPng(*picture(2)));
    CHECK(other.path == opened + L"\\a_2.png" && readWhole(first.path) == bytes);

    // Without room for it nothing is given, and what is there stays.
    const WriteNew full = [](const std::wstring& path, std::span<const std::byte> part) {
        (void)writeNew(path, part.first(part.size() / 2));
        return static_cast<DWORD>(ERROR_DISK_FULL);
    };
    const Written failed = giveCopy(own, L"a.png", toPng(*picture(3)), Day, full);
    CHECK(failed.error == ERROR_DISK_FULL && failed.path.empty() && (there() == Names{L"a.png", L"a_2.png"}) && filesIn(own).size() == 2);

    // What others make there is theirs: a new picture, one saved over ours, and a copy that File Explorer makes of ours,
    // which can't be changed either and has the same time.
    std::ofstream(opened + L"\\mine.png", std::ios::binary) << "a picture";
    CHECK(CopyFileW(first.path.c_str(), (opened + L"\\keep.png").c_str(), TRUE));
    const std::wstring changed = giveCopy(own, L"b.png", bytes).path;
    SetFileAttributesW(changed.c_str(), FILE_ATTRIBUTE_NORMAL);
    std::ofstream(changed, std::ios::binary) << "changed in Paint";
    cleanGiven(own);
    CHECK((there() == Names{L"a.png", L"a_2.png", L"b.png", L"keep.png", L"mine.png"}) && filesIn(own).size() == 2);
    for (const wchar_t* const name : {L"a.png", L"a_2.png"}) {
        makeOlder(noteOf(name), Day);
    }
    {
        const Handle reading(CreateFileW(other.path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr));
        cleanGiven(own);
        CHECK((there() == Names{L"a_2.png", L"b.png", L"keep.png", L"mine.png"}));
        CHECK(GetFileAttributesW(other.path.c_str()) == FILE_ATTRIBUTE_READONLY);
    }
    cleanGiven(own);
    CHECK((there() == Names{L"b.png", L"keep.png", L"mine.png"}) && filesIn(own).empty());

    // Given once more, its day begins again. The clean-up that comes with snips takes the others along.
    (void)giveCopy(own, L"c.png", bytes);
    (void)giveCopy(own, L"d.png", bytes);
    (void)giveCopy(own, L"e.png", bytes, 0);  // never shorter than others may need it
    makeOlder(noteOf(L"c.png"), Day);
    makeOlder(noteOf(L"d.png"), Day);
    (void)giveCopy(own, L"d.png", bytes);
    // A crash has left a note without its copy, and half of one.
    (void)giveCopy(own, L"f.png", bytes);
    SetFileAttributesW((opened + L"\\f.png").c_str(), FILE_ATTRIBUTE_NORMAL);
    fs::rename(opened + L"\\f.png", opened + L"\\f.png.1234.tmp");
    makeOlder(noteOf(L"f.png"), Hour);
    Report report;
    {
        SnipFiles files(own, report.events());
        files.dropOldGiven();
        CHECK(files.finish(10s));
        CHECK((there() == Names{L"b.png", L"d.png", L"e.png", L"keep.png", L"mine.png"}) && filesIn(own).size() == 2);
    }

    // The person deletes the snip, or hides something in it. What was given a while ago goes at once. Something may still
    // read what came just now, so that waits for its hour.
    // It is known by the name that was asked for, whatever number it got.
    CHECK(giveCopy(own, L"d.png", toPng(*picture(2))).path.ends_with(L"d_2.png"));
    (void)giveCopy(own, L"dd.png", bytes);
    makeOlder(noteOf(L"d.png"), 2 * Hour);
    dropGiven(own, L"d");
    CHECK((there() == Names{L"b.png", L"d_2.png", L"dd.png", L"e.png", L"keep.png", L"mine.png"}));
    makeOlder(noteOf(L"d_2.png"), Hour);
    makeOlder(noteOf(L"dd.png"), Hour);
    cleanGiven(own);
    CHECK((there() == Names{L"b.png", L"dd.png", L"e.png", L"keep.png", L"mine.png"}));
    // Somebody has it open just then. It goes with the next clean-up, and not only after its day.
    {
        const Handle reading(CreateFileW((opened + L"\\dd.png").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr));
        dropGiven(own, L"dd");
    }
    CHECK(fs::exists(opened + L"\\dd.png"));
    cleanGiven(own);
    CHECK((there() == Names{L"b.png", L"e.png", L"keep.png", L"mine.png"}));

    // A clean-up while a large one is being written leaves it alone, and another with that name gets a number.
    std::wstring beside;
    const Written slow = giveCopy(own, L"g.png", bytes, Day, [&](const std::wstring& path, std::span<const std::byte> part) {
        if (path.find(L"g.png.") != std::wstring::npos && !path.ends_with(L".given.tmp") && beside.empty()) {
            cleanGiven(own);
            beside = giveCopy(own, L"g.png", toPng(*picture(2))).path;
        }
        return writeNew(path, part);
    });
    CHECK(slow.path.ends_with(L"\\g.png") && beside.ends_with(L"\\g_2.png") && fs::exists(noteOf(L"g.png")) && fs::exists(noteOf(L"g_2.png")));
    for (const wchar_t* const name : {L"g.png", L"g_2.png"}) {
        makeOlder(noteOf(name), Day);
    }
    cleanGiven(own);
    CHECK((there() == Names{L"b.png", L"e.png", L"keep.png", L"mine.png"}));

    // A name that is too long for Windows with our folder before it
    const std::wstring longName(240, L'x');
    const Written cut = giveCopy(own, longName + L".png", bytes);
    CHECK(cut.error == ERROR_SUCCESS && cut.path.size() < MAX_PATH && cut.path.ends_with(L"x.png") && readWhole(cut.path) == bytes);
    makeOlder(noteOf(fs::path(cut.path).filename().wstring().c_str()), 2 * Hour);
    dropGiven(own, longName);
    CHECK(!fs::exists(cut.path));

    // The program is removed.
    CHECK(removeGiven(own) && (there() == Names{L"b.png", L"keep.png", L"mine.png"}) && filesIn(own).empty());
    fs::remove_all(opened);
    CHECK(!removeGiven(own) && !fs::exists(opened));
}

// Somebody has put a link to their pictures in the place of our folder.
void followsNoLink(const test::OwnFolder& test) {
    const fs::path own = test / L"linked";
    const fs::path theirs = test / L"their pictures";
    fs::create_directories(own);
    const std::vector<std::byte> bytes = toPng(*picture(1));
    (void)giveCopy(own.wstring(), L"a.png", bytes);
    fs::rename(own / GivenFolder, theirs);  // so that it even fits its note
    CHECK(_wsystem((L"mklink /J \"" + (own / GivenFolder).wstring() + L"\" \"" + theirs.wstring() + L"\" >nul").c_str()) == 0);
    CHECK(fs::exists(own / GivenFolder / L"a.png"));
    makeOlder((own / L"a.png.given").wstring(), Day);
    CHECK(giveCopy(own.wstring(), L"b.png", bytes).error != ERROR_SUCCESS);
    dropGiven(own.wstring(), L"a");
    cleanGiven(own.wstring());
    CHECK(!removeGiven(own.wstring()) && fs::exists(theirs / L"a.png") && fs::exists(own / GivenFolder));
    CHECK(RemoveDirectoryW((own / GivenFolder).c_str()));
}

void remembersTheRecentOnes(const test::OwnFolder& test) {
    const std::wstring own = (test / L"own9").wstring();
    const fs::path work = test / L"recent";
    fs::create_directories(work);
    const Moment now = Moment::now();
    const auto recent = [&](SnipNumber number, const wchar_t* stem, std::uint64_t taken, const Saved& saved = {}) {
        return RecentSnip{.number = number, .taken = taken, .stem = stem, .ownFile = own + L"\\" + stem + L".png", .saved = saved, .place = {1, 2, 3, 4}};
    };
    Report report;
    {
        SnipFiles files(own, report.events());
        CHECK(files.recentFromBefore().empty());
        files.add(1, picture(1), L"copied", now, std::nullopt);
        files.add(2, picture(2), L"saved", now, folderAt(work));
        files.add(3, picture(3), L"waits", now, folderAt(test / L"not there"));
        files.add(4, picture(4), L"old", now, std::nullopt);
        CHECK(test::waitFor([&] { const std::scoped_lock lock(report.mutex); return report.saved.contains(2) && report.kept.contains(4); }, test::sleepBriefly));
        for (int i = 0; i < 50; ++i) {
            files.remember({});  // only the last one counts
        }
        files.remember({recent(1, L"copied", now.fileTime), recent(2, L"saved", now.fileTime, report.saved[2]), recent(3, L"waits", now.fileTime),
                        recent(4, L"old", now.fileTime - 2 * Day), recent(5, L"gone", now.fileTime)});
        CHECK(files.finish(10s));
    }
    DeleteFileW((own + L"\\saved.png").c_str());  // ours isn't needed for one that is saved
    Report later;
    SnipFiles files(own, later.events());
    CHECK(files.leftFromBefore().size() == 1 && files.firstFreeNumber() == 4);
    const auto& found = files.recentFromBefore();
    CHECK(found.size() == 2 && found[0].number == 2 && found[1].number == 3);
    CHECK(found[0].stem == L"copied" && found[0].ownFile == own + L"\\copied.png" && (found[0].place == Rect{1, 2, 3, 4}));
    CHECK(found[1].stem == L"saved" && found[1].ownFile.empty() && found[1].saved == report.saved[2]);

    // Everything can be done with them that can be done with a new one.
    files.save({.snip = 2, .folder = folderAt(work)});
    files.keepCopy(3, 0, found[1].saved);
    const fs::path elsewhere = test / L"recent, moved";
    fs::create_directories(elsewhere);
    files.move(3, folderAt(elsewhere));
    CHECK(files.finish(10s));
    CHECK((namesIn(work) == std::vector<std::wstring>{L"copied.png"}) && (namesIn(elsewhere) == std::vector<std::wstring>{L"saved.png"}));
    CHECK(later.kept[3] == own + L"\\saved.png" && later.failed.empty());
}

// Windows' own tool once wrote a smaller picture over a larger one and left the rest of that behind it.
void leavesNothingOfALargerFile(const test::OwnFolder& test) {
    const fs::path work = test / L"smaller";
    fs::create_directories(work);
    Report report;
    SnipFiles files((test / L"own11").wstring(), report.events());
    Image noise(600, 400);
    std::uint32_t next = 1;
    for (std::byte& each : noise.pixels()) {
        next = next * 1664525 + 1013904223;
        each = static_cast<std::byte>(next >> 24);
    }
    files.add(1, std::make_shared<const Image>(noise), L"a", Moment::now(), folderAt(work));
    CHECK(test::waitFor([&] { const std::scoped_lock lock(report.mutex); return report.saved.contains(1); }, test::sleepBriefly));
    const auto large = readWhole(report.saved[1].place);
    const auto little = toPng(*picture(7, 20, 10));
    const std::wstring drawn = (test / L"own11" / L"drawn.png").wstring();
    CHECK(writeNew(drawn, little) == ERROR_SUCCESS);
    files.saveAgain(1, 0, drawn, report.saved[1], Moment::now());
    CHECK(files.finish(10s));
    CHECK(large && large->size() > 100 * little.size() && readWhole(report.saved[1].place) == little && sizeOf(report.saved[1].place) == little.size());
}

void savesWhereItIsTold(const test::OwnFolder& test) {
    const fs::path work = test / L"save as";
    const fs::path elsewhere = test / L"save as, elsewhere";
    fs::create_directories(work);
    fs::create_directories(elsewhere);
    const auto drawn = [&](std::uint8_t shade) {
        const std::wstring path = (test / L"own12" / L"drawn.png").wstring();
        CHECK(writeNew(path, toPng(*picture(shade))) == ERROR_SUCCESS);
        return path;
    };
    const auto isLike = [](const fs::path& path, std::uint8_t shade) { return readWhole(path.wstring()) == toPng(*picture(shade)); };
    Report report;
    SnipFiles files((test / L"own12").wstring(), report.events());
    const auto saveAs = [&](std::uint8_t shade, const fs::path& place) {
        files.saveAs(1, 0, drawn(shade), place.wstring(), Moment::now());
        files.settle(10s);
        const std::scoped_lock lock(report.mutex);
        return report.saved[1].place == place.wstring() && isLike(place, shade);
    };
    files.add(1, picture(1), L"a", Moment::now(), folderAt(work));
    files.settle(10s);
    CHECK(saveAs(2, elsewhere / L"My name.png"));
    CHECK(isLike(work / L"a.png", 1));  // what it was saved as before stays
    CHECK(writeNew((elsewhere / L"There.png").wstring(), toPng(*picture(9))) == ERROR_SUCCESS);
    CHECK(saveAs(3, elsewhere / L"There.png"));  // Windows has asked about that one
    CHECK(isLike(elsewhere / L"My name.png", 2) && namesIn(elsewhere).size() == 2);

    // A folder that isn't there. It waits, and gets there with the name that was chosen.
    const fs::path gone = test / L"save as, gone";
    files.saveAs(1, 0, drawn(4), (gone / L"Later.png").wstring(), Moment::now());
    files.settle(10s);
    CHECK(report.failed.contains(1) && !fs::exists(gone));
    fs::create_directories(gone);
    files.save({.snip = 1, .folder = folderAt(gone)});
    CHECK(files.finish(10s));
    CHECK(isLike(gone / L"Later.png", 4) && isLike(elsewhere / L"There.png", 3));
}

void movesNothingWithoutACopy(const test::OwnFolder& test) {
    const fs::path work = test / L"no copy";
    const fs::path elsewhere = test / L"no copy, moved";
    fs::create_directories(work);
    fs::create_directories(elsewhere);
    Report report;
    SnipFiles files((test / L"own10").wstring(), report.events());
    files.add(1, picture(1), L"a", Moment::now(), folderAt(work));
    files.dropOwn(1);
    files.move(1, folderAt(elsewhere));
    CHECK(files.finish(10s));
    CHECK(namesIn(work).size() == 1 && namesIn(elsewhere).empty());
}

// The child: three snips, and the end of the process right before or after one certain write.
int writeUntil(const fs::path& own, const fs::path& work, int last, bool after) {
    Report report;
    int writes = 0;
    const auto end = [] { TerminateProcess(GetCurrentProcess(), 7); };
    SnipFiles files(own.wstring(), report.events(), [&](const std::wstring& path, std::span<const std::byte> bytes) {
        const bool isLast = ++writes == last;
        if (isLast && !after) {
            (void)writeNew(path, bytes.first(bytes.size() / 2));
            end();
        }
        const DWORD error = writeNew(path, bytes);
        if (isLast) {
            end();
        }
        return error;
    });
    for (SnipNumber snip = 1; snip <= 3; ++snip) {
        files.add(snip, picture(static_cast<std::uint8_t>(snip)), L"snip " + std::to_wstring(snip), Moment::now(), folderAt(work));
    }
    return files.finish(10s) ? 0 : 1;
}

void losesNothingAtTheWorstMoment(const test::OwnFolder& test, const wchar_t* program) {
    int crashes = 0;
    for (int last = 1; last <= 10; ++last) {
        for (const wchar_t* moment : {L"before", L"after"}) {
            const std::wstring round = std::to_wstring(last) + L" " + moment;
            const fs::path own = test / (L"worst own " + round).c_str();
            const fs::path work = test / (L"worst work " + round).c_str();
            fs::create_directories(work);
            const Handle child =
                test::startAgain(program, L"worst \"" + own.wstring() + L"\" \"" + work.wstring() + L"\" " + round);
            CHECK(WaitForSingleObject(child.get(), test::Patience) == WAIT_OBJECT_0);
            crashes += test::exitCodeOf(child) == 7 ? 1 : 0;

            Report report;
            {
                SnipFiles files(own.wstring(), report.events());
                for (const auto& each : files.leftFromBefore()) {
                    files.save({.snip = each.snip, .folder = each.folder});
                }
                CHECK(files.finish(10s));
            }
            // What had got into our own folder is in theirs now, once and whole, and nothing else.
            CHECK(namesIn(own) == namesIn(work));
            for (const std::wstring& name : namesIn(work)) {
                CHECK(isWholePng(work / name));
            }
        }
    }
    std::printf("ended at %d different moments\n", crashes);
    CHECK(crashes >= 18);  // three writes for each snip: note, own copy, chosen folder
}

// The child: snips without end, until it is ended.
int writeUntilEnded(const fs::path& own, const fs::path& work) {
    Report report;
    // Slow in the chosen folder, so that the end comes in the middle of a file.
    SnipFiles files(own.wstring(), report.events(), [&](const std::wstring& path, std::span<const std::byte> bytes) {
        if (path.starts_with(work.wstring())) {
            (void)writeNew(path, bytes.first(bytes.size() / 2));
            Sleep(15);
        }
        return writeNew(path, bytes);
    });
    FileNames names;
    for (SnipNumber snip = 1; snip <= 5000; ++snip) {
        const Moment now = Moment::now();
        files.add(snip, picture(static_cast<std::uint8_t>(snip), 400, 300), names.next(FileKind::Snip, now.wall), now,
                  folderAt(work));
        Sleep(1);
    }
    return 0;
}

void losesNothingInACrash(const test::OwnFolder& test, const wchar_t* program) {
    std::size_t waited = 0;
    for (const DWORD after : {40, 97, 151, 253}) {
        const fs::path own = test / (L"crash own " + std::to_wstring(after)).c_str();
        const fs::path work = test / (L"crash work " + std::to_wstring(after)).c_str();
        fs::create_directories(work);
        const Handle child = test::startAgain(program, L"child \"" + own.wstring() + L"\" \"" + work.wstring() + L"\"");
        // Counted from its first snip. On a busy PC a process can take longer than this to start.
        // The note for a snip comes before the snip itself.
        CHECK(test::waitFor([&] { return std::ranges::any_of(namesIn(own), [](const std::wstring& name) { return name.ends_with(L".png"); }); },
                            test::sleepBriefly));
        Sleep(after);
        TerminateProcess(child.get(), 1);
        WaitForSingleObject(child.get(), 5000);

        Report report;
        {
            SnipFiles files(own.wstring(), report.events());
            for (const auto& each : files.leftFromBefore()) {
                files.save({.snip = each.snip, .folder = each.folder});
            }
            CHECK(files.finish(10s));
        }
        // Every one that was in our own folder is in theirs now, once and whole.
        const auto ours = namesIn(own);
        const auto theirs = namesIn(work);
        std::printf("ended after %lu ms: %zu snips, %zu of them were still waiting\n", after, ours.size(), report.saved.size());
        waited += report.saved.size();
        CHECK(!ours.empty());
        for (const std::wstring& name : ours) {
            CHECK(name.ends_with(L".png") && std::ranges::find(theirs, name) != theirs.end());
        }
        std::size_t whole = 0;
        for (const std::wstring& name : theirs) {
            whole += name.ends_with(L".png") && isWholePng(work / name) ? 1 : 0;
            CHECK(!name.ends_with(L".png") || std::ranges::find(ours, name) != ours.end());
        }
        CHECK(whole == ours.size());
    }
    CHECK(waited > 0);  // or the end never came at a bad moment
}

// As a virus scanner does with a new file.
std::jthread holds(const std::wstring& path, DWORD ms) {
    const HANDLE held = CreateFileW(path.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(held != INVALID_HANDLE_VALUE);
    return std::jthread([held, ms] {
        Sleep(ms);
        CloseHandle(held);
    });
}

// It is over in a moment, and nothing may come of it.
void waitsForWhoeverHoldsAFile() {
    const test::OwnFolder folder(L"held");
    const std::wstring path = folder / L"a.png";
    const std::vector<std::byte> bytes(1000, std::byte{7});
    CHECK(writeNew(path, bytes) == ERROR_SUCCESS);
    const auto hold = [&](DWORD ms) { return holds(path, ms); };
    {
        const auto holder = hold(80);
        CHECK(readWhole(path) == bytes);
    }
    {
        const auto holder = hold(80);
        CHECK(writeOver(path, std::vector<std::byte>(500, std::byte{8}), Moment::now().fileTime, writeNew).error == ERROR_SUCCESS);
    }
    CHECK(readWhole(path) == std::vector<std::byte>(500, std::byte{8}));
    // What an editor or the recorder hands over is moved into our own folder, and from there it is saved.
    const test::OwnFolder own(L"held own");
    fs::create_directories(folder / L"work");
    Report report;
    {
        SnipFiles files((own / L"kept").wstring(), report.events());
        const auto holder = hold(80);
        files.addFile(1, 0, path, L"handed over", Moment::now(), folderAt(folder / L"work"));
        CHECK(files.finish(10s));
    }
    CHECK(report.refused.empty() && namesIn(folder / L"work") == std::vector<std::wstring>{L"handed over.png"} && !fs::exists(path));

    CHECK(writeNew(path, bytes) == ERROR_SUCCESS);
    // Until the end of this, which is too long for anybody to wait.
    const Handle held(CreateFileW(path.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr));
    CHECK(held && held.get() != INVALID_HANDLE_VALUE);
    CHECK(!readWhole(path) && moveFile(path, folder / L"b.png") == ERROR_SHARING_VIOLATION && fs::exists(path) && !fs::exists(folder / L"b.png"));
}

void saysHowQuickItIs() {
    // Like a real screen: flat areas, text-like detail and a part with noise, as a photo has.
    Image screen(1920, 1080);
    auto* const pixels = reinterpret_cast<std::uint32_t*>(screen.pixels().data());
    std::uint32_t noise = 1;
    for (std::uint32_t y = 0; y < 1080; ++y) {
        for (std::uint32_t x = 0; x < 1920; ++x) {
            noise = noise * 1664525 + 1013904223;
            const bool letters = (x / 3 + y / 2 * 7) % 5 == 0 && y % 20 < 12;
            const bool photo = x > 1300 && y > 600;
            pixels[y * 1920 + x] = 0xFF000000u | (photo ? (noise >> 8 & 0x3F3F3F) + 0x404040 : letters ? 0x202020 : 0xF3F3F3);
        }
    }
    std::vector<double> times;
    std::size_t size = 0;
    for (int i = 0; i < 5; ++i) {
        const auto start = std::chrono::steady_clock::now();
        size = toPng(screen).size();
        times.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
    }
    std::ranges::sort(times);
    std::printf("packing 1920 x 1080: %.0f ms, %zu KB\n", times[2], size / 1024);
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc == 4 && std::wstring(argv[1]) == L"child") {
        return writeUntilEnded(argv[2], argv[3]);
    }
    if (argc == 6 && std::wstring(argv[1]) == L"worst") {
        return writeUntil(argv[2], argv[3], std::stoi(argv[4]), std::wstring(argv[5]) == L"after");
    }
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {
        return 1;
    }
    const test::OwnFolder test;
    savesAFastSeries(test);
    waitsForAFolder(test);
    neverTouchesOtherFiles(test);
    saysWhatIsWrong(test);
    survivesAFullDisk(test);
    writesOverOnlyTheSameFile(test);
    keepsTheWholeOneBesideAPart(test);
    keepsTheFormatThatWasChosen(test);
    leavesTheirsAloneAfterAFailure(test);
    movesAndCopies(test);
    putsAQuickChangeOverTheFirst(test);
    copiesLeaveTheRestAlone(test);
    cleansUp(test);
    givesCopiesAway(test);
    followsNoLink(test);
    remembersTheRecentOnes(test);
    movesNothingWithoutACopy(test);
    savesWhereItIsTold(test);
    leavesNothingOfALargerFile(test);
    losesNothingInACrash(test, argv[0]);
    losesNothingAtTheWorstMoment(test, argv[0]);
    waitsForWhoeverHoldsAFile();
    saysHowQuickItIs();
    return snip::test::checkResult();
}

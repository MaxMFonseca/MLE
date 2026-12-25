#include "Package.h"

#include <stb_image.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <limits>
#include <span>
#include <utility>

#include "Assert.h"
#include "Logger.h"
#include "Words.h"
#include "mle/utils/String.h"

namespace mle {
namespace {
/// Names that every system can have, that everybody can type and that no tool changes.
bool isGoodName(std::string_view name) {
    return !name.empty() && !name.ends_with('.') && std::ranges::all_of(name, [](char c) { return isNameChar(c) || c == '-' || c == '.'; });
}

std::string badNameText(std::string_view path) {
    return fmt::format("{} cannot be used, names of files may only have a-z, A-Z, 0-9, _ - and .", path);
}

/// Everything but plain letters becomes a question mark. So it always works, also with names that are no valid Unicode.
std::string toPlain(std::string name) {
    std::ranges::replace_if(name, [](char c) { return c <= 0 || c >= 0x7F; }, '?');
    return name;
}

/// Returns why it could not look at everything in there, or nothing.
std::error_code listFolder(const Path& dir, const std::string& prefix, Package& out) {
    std::error_code ec;
    const auto check = [&](std::string_view path, const std::error_code& error) {
        if (error && error != std::errc::no_such_file_or_directory) {
            out.unread = fmt::format("{} cannot be opened: {}", path, error.message());
            out.problems.push_back(out.unread);
        }
    };
    // Not a range-for: its ++ throws on an error, and MLE has no exceptions.
    for (std::filesystem::directory_iterator it{dir, ec}; !ec && it != decltype(it){}; it.increment(ec)) {
        const auto name = toPlain(toText(it->path().filename()));
        const auto path = prefix + name;
        std::error_code file_ec;  // The file may be gone by now.
        if (isForeign(name)) {
            continue;
        }
        if (!isGoodName(name)) {
            out.problems.push_back(badNameText(path));
        } else if (it->symlink_status(file_ec).type() == std::filesystem::file_type::directory) {
            check(path + '/', listFolder(it->path(), path + '/', out));
        } else if (!file_ec && it->is_directory(file_ec)) {
            out.problems.push_back(fmt::format("{} is a link to a folder, and MLE does not follow links", path));
        } else if (it->is_regular_file(file_ec)) {
            const auto time = it->last_write_time(file_ec);
            const auto size = file_ec ? 0 : it->file_size(file_ec);
            if (!file_ec) {
                out.files.push_back({.path = path, .stamp = as<u64>(time.time_since_epoch().count()), .size = size});
            }
        }
        check(path, file_ec);
    }
    return ec;
}

/// Zip files have the lowest byte of a number first, like every processor we run on.
template <typename T>
T numberAt(std::span<const u8> bytes, usize at) {
    T ret{};
    std::memcpy(&ret, bytes.data() + at, sizeof(T));
    return ret;
}

// What a zip file consists of. Each part begins with one of these numbers.
constexpr u32 HEADER_BEGIN = 0x04034B50;  // In front of the content of a file
constexpr u32 ENTRY_BEGIN = 0x02014B50;   // Of a file in the list
constexpr u32 END_BEGIN = 0x06054B50;     // Behind the list
constexpr usize HEADER_SIZE = 30;         // Without the name and other texts behind it, like the next one
constexpr usize ENTRY_SIZE = 46;
constexpr usize END_SIZE = 22;

template <typename T>
void addNumber(std::string& to, T number) {
    to.append(rAs<const char*>(&number), sizeof(T));
}

const char* const BROKEN_ZIP = "this is no zip file, or only a part of one";
const char* const LARGE_ZIP = "zip files of 4 GB and more do not work, make several smaller ones";
constexpr u64 IN_64_BITS = std::numeric_limits<u32>::max();  // Then the real number is somewhere else, because it is too large.

/// The list of all files in a zip file. It is at the end, and only the very last thing in there says where it begins.
std::expected<Bytes, std::string> readZipList(OpenFile& zip) {
    constexpr u64 MAX_COMMENT = 65'535;  // Nothing else may come after the end.

    Bytes tail(as<usize>(std::min<u64>(zip.size(), END_SIZE + MAX_COMMENT)));
    if (!zip.read(zip.size() - tail.size(), tail)) {
        return std::unexpected(BROKEN_ZIP);
    }
    const usize end = std::string_view{rAs<const char*>(tail.data()), tail.size()}.rfind("PK\5\6");
    if (end == std::string_view::npos || end + END_SIZE > tail.size()) {
        return std::unexpected(BROKEN_ZIP);
    }
    const u64 size = numberAt<u32>(tail, end + 12);
    const u64 offset = numberAt<u32>(tail, end + 16);
    if (offset == IN_64_BITS) {
        return std::unexpected(LARGE_ZIP);
    }
    if (offset + size > zip.size()) {
        return std::unexpected(BROKEN_ZIP);
    }
    Bytes list(as<usize>(size));
    if (!zip.read(offset, list)) {
        return std::unexpected(BROKEN_ZIP);
    }
    return list;
}

/// One file in the list
struct ZipEntry {
    std::string path;
    std::span<const u8> facts;
};

/// Fills in where a file is and how to read it. Returns what is wrong with it.
std::string readZipEntry(std::span<const u8> entry, u64 zip_size, PackedFile& file) {
    constexpr u64 MAX_SIZE = std::numeric_limits<i32>::max();  // Of one packed file. The library that unpacks it uses int.
    constexpr u64 MAX_RATIO = 1032;                            // Nothing packs better than this.

    const auto flags = numberAt<u16>(entry, 8);
    const auto method = numberAt<u16>(entry, 10);
    file.stamp = numberAt<u32>(entry, 16);
    file.packed_size = numberAt<u32>(entry, 20);
    file.size = numberAt<u32>(entry, 24);
    file.offset = numberAt<u32>(entry, 42);
    file.how = method == 0 ? PackedFile::How::STORED : PackedFile::How::DEFLATED;

    const bool is_encrypted = (flags & 1U) != 0;
    if (is_encrypted || (method != 0 && method != 8)) {
        return fmt::format("{} is encrypted or packed in a rare way, make a normal zip file", file.path);
    }
    if (file.packed_size == IN_64_BITS || file.size == IN_64_BITS || file.offset == IN_64_BITS) {
        return LARGE_ZIP;
    }
    const bool is_possible = file.how == PackedFile::How::STORED
                                 ? file.size == file.packed_size
                                 : std::max(file.size, file.packed_size) <= MAX_SIZE && file.size <= file.packed_size * MAX_RATIO;
    return is_possible && file.offset + file.packed_size <= zip_size ? "" : BROKEN_ZIP;
}

/// Without folders, and without what belongs to other programs
std::expected<std::vector<ZipEntry>, std::string> splitZipList(std::span<const u8> list) {
    std::vector<ZipEntry> ret;
    while (!list.empty()) {
        if (list.size() < ENTRY_SIZE || numberAt<u32>(list, 0) != ENTRY_BEGIN) {
            return std::unexpected(BROKEN_ZIP);
        }
        const usize name_size = numberAt<u16>(list, 28);
        const usize size = ENTRY_SIZE + name_size + numberAt<u16>(list, 30) + numberAt<u16>(list, 32);
        if (list.size() < size) {
            return std::unexpected(BROKEN_ZIP);
        }
        ZipEntry entry{.path{rAs<const char*>(list.data()) + ENTRY_SIZE, name_size}, .facts = list.first(size)};
        list = list.subspan(size);
        std::ranges::replace(entry.path, '\\', '/');  // Old versions of PowerShell
        if (entry.path.starts_with("./")) {
            entry.path.erase(0, 2);  // tar
        }
        if (!entry.path.ends_with('/') && !entry.path.empty() && std::ranges::none_of(split(entry.path, '/'), isForeign)) {
            ret.push_back(std::move(entry));
        }
    }
    return ret;
}

/// Whoever packs the folder of a mod gets this folder in the zip file: "Frost Weapons/". It does not count, so it may have any name.
std::string folderAroundAll(const std::vector<ZipEntry>& entries) {
    const auto folder = entries.empty() ? std::string{} : entries[0].path.substr(0, entries[0].path.find('/') + 1);
    const bool is_mod = std::ranges::contains(entries, fmt::format("{}{}", folder, Words::MOD_FILE), &ZipEntry::path);
    const bool is_around_all = std::ranges::all_of(entries, [&](const ZipEntry& entry) { return entry.path.starts_with(folder); });
    return is_mod && is_around_all ? folder : std::string{};
}

std::expected<Package, std::string> listZip(const Path& path) {
    // OpenFile would say it in the log, and that at every look for changes.
    auto zip_r = std::ifstream{path}.is_open() ? OpenFile::open(path) : std::unexpected(Result::FAILED_TO_OPEN);
    if (!zip_r) {
        return std::unexpected("this file cannot be opened");
    }
    const auto list_r = readZipList(*zip_r);
    if (!list_r) {
        return std::unexpected(list_r.error());
    }
    const auto entries_r = splitZipList(*list_r);
    if (!entries_r) {
        return std::unexpected(entries_r.error());
    }

    Package ret;
    const auto folder = folderAroundAll(*entries_r);
    for (const auto& entry : *entries_r) {
        PackedFile file{.path = entry.path.substr(folder.size())};
        if (!std::ranges::all_of(split(file.path, '/'), isGoodName)) {
            ret.problems.push_back(badNameText(toPlain(file.path)));
            continue;
        }
        if (auto problem = readZipEntry(entry.facts, zip_r->size(), file); !problem.empty()) {
            return std::unexpected(std::move(problem));
        }
        ret.files.push_back(std::move(file));
    }
    return ret;
}

/// The checksum of zip files, CRC-32
u32 checksum(std::span<const u8> bytes) {
    static constexpr auto TABLE = [] {
        std::array<u32, 256> table{};
        for (u32 i = 0; i < table.size(); ++i) {
            table[i] = i;
            for (int bit = 0; bit < 8; ++bit) {
                table[i] = (table[i] >> 1U) ^ ((table[i] & 1U) != 0 ? 0xEDB88320U : 0U);
            }
        }
        return table;
    }();
    u32 sum = ~0U;
    for (const u8 byte : bytes) {
        sum = (sum >> 8U) ^ TABLE[(sum ^ byte) & 0xFFU];
    }
    return ~sum;
}

std::unexpected<Result> hasChanged(const Path& package, std::string_view file = {}) {
    MLE_E("{} is broken or has changed since the start of the program{}{}", package, file.empty() ? "" : ": ", file);
    return std::unexpected(Result::CORRUPTED);
}

/// The bytes of a file as they are in the zip file.
Expected<OpenFile> openZipEntry(const Path& zip, const PackedFile& file) {
    auto zip_r = OpenFile::open(zip);
    if (!zip_r) {
        return zip_r;
    }
    // In front of the content is a header with the name and more, whose size is only known there.
    std::array<u8, HEADER_SIZE> header{};
    const auto size_r = zip_r->read(file.offset, header);
    if (!size_r || *size_r != header.size() || numberAt<u32>(header, 0) != HEADER_BEGIN) {
        return hasChanged(zip);
    }
    const auto sum = numberAt<u32>(header, 14);  // 0 when the program that made it did not know it yet
    if (sum != 0 && sum != file.stamp) {
        return hasChanged(zip, file.path);  // Somebody else's content, and whoever reads it in parts would not notice.
    }
    zip_r->cut(file.offset + header.size() + numberAt<u16>(header, 26) + numberAt<u16>(header, 28), file.packed_size);
    return zip_r;
}
}  // namespace

bool isForeign(std::string_view name) {
    return (name.starts_with('.') && name != "." && name != "..") || name == "__MACOSX";
}

std::expected<Package, std::string> listPackage(const Path& package) {
    std::error_code ec;
    std::expected<Package, std::string> ret;
    if (std::filesystem::is_directory(package, ec)) {
        if (ec = listFolder(package, {}, *ret); ec) {
            ret = std::unexpected(fmt::format("this folder cannot be opened: {}", ec.message()));
        }
    } else if (std::filesystem::is_regular_file(package, ec)) {  // Not a pipe, which would never end
        ret = listZip(package);
    } else {
        ret = std::unexpected("there is no such folder or zip file");
    }
    if (ret) {
        // Only a broken program puts two files with one name into a zip file. The first one counts.
        std::ranges::stable_sort(ret->files, {}, &PackedFile::path);
        const auto twice = std::ranges::unique(ret->files, {}, &PackedFile::path);
        ret->files.erase(twice.begin(), twice.end());
        std::ranges::sort(ret->problems);  // A folder has its files in no order.
    }
    return ret;
}

Expected<OpenFile> openPackedFile(const Path& package, const PackedFile& file) {
    switch (file.how) {
        case PackedFile::How::LOOSE:
            return OpenFile::open(package / file.path);
        case PackedFile::How::STORED:
            return openZipEntry(package, file);
        case PackedFile::How::DEFLATED:
            break;
    }
    return readPackedFile(package, file).transform([](Bytes content) { return OpenFile{std::move(content)}; });
}

Expected<Bytes> readPackedFile(const Path& package, const PackedFile& file) {
    if (file.how == PackedFile::How::LOOSE) {
        return readFileBytes(package / file.path);
    }
    auto packed_r = openZipEntry(package, file);
    if (!packed_r) {
        return std::unexpected(packed_r.error());
    }
    Bytes bytes(as<usize>(packed_r->size()));
    if (!packed_r->read(0, bytes)) {
        return std::unexpected(Result::CORRUPTED);
    }
    if (file.how == PackedFile::How::DEFLATED) {
        Bytes content(as<usize>(file.size));
        const int size =
            stbi_zlib_decode_noheader_buffer(rAs<char*>(content.data()), as<int>(content.size()), rAs<const char*>(bytes.data()), as<int>(bytes.size()));
        content.resize(as<usize>(std::max(size, 0)));
        bytes = std::move(content);
    }
    if (bytes.size() != file.size || checksum(bytes) != file.stamp) {
        return hasChanged(package, file.path);
    }
    return bytes;
}

void ZipWriter::add(const std::string& path, std::span<const u8> content) {
    MLE_CHECK(sizeWith(path, content.size()) <= MAX_SIZE, "{} does not fit into this zip file", path);
    // Those that the header and the entry in the list have both
    std::string facts;
    addNumber<u16>(facts, 20);          // The version of the format
    addNumber<u16>(facts, 0);           // No flags
    addNumber<u16>(facts, 0);           // Not compressed
    addNumber<u32>(facts, 33U << 16U);  // The first day of 1980, so that the same files always give the same zip file
    addNumber(facts, checksum(content));
    addNumber(facts, as<u32>(content.size()));
    addNumber(facts, as<u32>(content.size()));
    addNumber(facts, as<u16>(path.size()));
    addNumber<u16>(facts, 0);  // No other texts

    addNumber(list_, ENTRY_BEGIN);
    addNumber<u16>(list_, 20);
    list_ += facts + std::string(10, '\0');  // No comment, the first disk, and no rights
    addNumber(list_, as<u32>(size_));
    list_ += path;
    ++count_;

    std::string header;
    addNumber(header, HEADER_BEGIN);
    header += facts + path;
    write({rAs<const u8*>(header.data()), header.size()});
    write(content);
}

Result ZipWriter::finish() {
    const u64 list_begin = size_;
    std::string end = std::move(list_);
    const auto list_size = as<u32>(end.size());
    addNumber(end, END_BEGIN);
    addNumber<u32>(end, 0);  // The first disk
    addNumber(end, count_);
    addNumber(end, count_);
    addNumber(end, list_size);
    addNumber(end, as<u32>(list_begin));
    addNumber<u16>(end, 0);  // No comment
    write({rAs<const u8*>(end.data()), end.size()});
    file_.close();
    return file_ ? Result::OK : Result::FAILED_TO_WRITE;
}

u64 ZipWriter::sizeWith(std::string_view path, u64 content_size) const {
    const u64 size = size_ + HEADER_SIZE + path.size() + content_size + list_.size() + ENTRY_SIZE + path.size() + END_SIZE;
    return count_ < max<u16>() ? size : max<u64>();
}

void ZipWriter::write(std::span<const u8> bytes) {
    file_.write(rAs<const char*>(bytes.data()), as<std::streamsize>(bytes.size()));
    size_ += bytes.size();
}
}  // namespace mle

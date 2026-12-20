#include "SessionFile.h"

#include <cstring>
#include <utility>

#include "mle/core/Logger.h"
#include "mle/game/GameClock.h"
#include "mle/utils/Archive.h"

namespace mle {
namespace {
constexpr u32 MAGIC = 0x53'45'4C'4D;  // "MLES"
constexpr u32 VERSION = 1;
constexpr usize MAX_EVENTS = 1'000'000;  // In one step. A damaged file may say anything.

/// Every part of the file has its size in front, and one more, because a file system fills what it has lost with zeros.
std::optional<std::span<const u8>> nextPart(std::span<const u8> file, usize& place) {
    u32 size = 0;
    if (file.size() - place < sizeof(size)) {
        return std::nullopt;
    }
    std::memcpy(&size, &file[place], sizeof(size));
    if (size == 0 || file.size() - place - sizeof(size) < size - 1) {
        return std::nullopt;
    }
    --size;
    const auto ret = file.subspan(place + sizeof(size), size);
    place += sizeof(size) + size;
    return ret;
}
}  // namespace

Expected<SessionWriter> SessionWriter::open(const Path& path, std::span<const u8> start) {
    auto file_r = createFile(path);
    if (!file_r.has_value()) {
        return std::unexpected(file_r.error());
    }
    SessionWriter ret{std::move(*file_r)};
    Writer head;
    head(MAGIC, VERSION);
    ret.write(head.bytes());
    ret.write(start);
    if (!ret.file_ || std::fflush(ret.file_.get()) != 0) {
        return std::unexpected(Result::FAILED_TO_WRITE);
    }
    return ret;
}

void SessionWriter::write(std::span<const u8> bytes) {
    const auto size = as<u32>(bytes.size() + 1);
    if (file_ && (std::fwrite(&size, sizeof(size), 1, file_.get()) != 1 || std::fwrite(bytes.data(), 1, bytes.size(), file_.get()) != bytes.size())) {
        giveUp();
    }
}

void SessionWriter::giveUp() {
    MLE_E("The recording of this session ends here, because its file cannot be written");
    file_.reset();
}

void SessionWriter::step(std::span<const NetEvent> events) {
    if (events.empty()) {
        write({});
    } else {
        Writer writer;
        std::ranges::for_each(events, [&](const NetEvent& event) { writer(event); });
        write(writer.bytes());
    }
    if (file_ && ++steps_ % GameClock::STEPS_PER_SECOND == 0 && std::fflush(file_.get()) != 0) {
        giveUp();  // The next steps could not be read without these.
    }
}

Expected<SessionReader> SessionReader::open(const Path& path) {
    SessionReader ret;
    auto bytes_r = readFileBytes(path);
    if (!bytes_r.has_value()) {
        return std::unexpected(bytes_r.error());
    }
    ret.file_ = std::move(*bytes_r);
    const auto head = nextPart(ret.file_, ret.place_);
    Reader reader{head.value_or(std::span<const u8>{})};
    u32 magic = 0;
    u32 version = 0;
    reader(magic, version);
    if (magic != MAGIC) {
        MLE_E("{} is not the recording of a session", path);
        return std::unexpected(Result::PARSE_ERROR);
    }
    if (version != VERSION) {
        MLE_E("{} is from another version of the game", path);
        return std::unexpected(Result::VERSION_MISMATCH);
    }
    const auto start = nextPart(ret.file_, ret.place_);
    if (!start) {
        MLE_E("{} has no start", path);
        return std::unexpected(Result::CORRUPTED);
    }
    ret.start_.assign(start->begin(), start->end());
    return ret;
}

std::optional<std::span<const NetEvent>> SessionReader::step() {
    const auto part = nextPart(file_, place_);
    if (!part) {
        return std::nullopt;
    }
    events_.clear();
    Reader reader{*part};
    while (reader.ok() && !reader.rest().empty() && events_.size() < MAX_EVENTS) {
        reader(events_.emplace_back());
    }
    if (!reader.done()) {
        MLE_E("The recording of this session is damaged from here on");
        place_ = file_.size();
        return std::nullopt;
    }
    return events_;
}
}  // namespace mle

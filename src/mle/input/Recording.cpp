#include "Recording.h"

#include <bit>
#include <cmath>
#include <cstring>
#include <expected>
#include <filesystem>
#include <limits>
#include <system_error>
#include <utility>

#include "mle/core/SaveFile.h"
#include "mle/utils/Utils.h"

namespace mle::input {
namespace {
constexpr u32 VERSION = 1;
constexpr f32 MAX_DT = 3600.0F;

/// Writes values one after the other, or reads them in the same order.
struct Archive {
    Bytes bytes{};
    bool reads = false;
    usize pos = 0;
    bool ok = true;

    void operator()(u32& v) {
        if (!reads) {
            bytes.resize(pos + sizeof(v));
            std::memcpy(bytes.data() + pos, &v, sizeof(v));
        } else if (ok = ok && bytes.size() - pos >= sizeof(v); ok) {
            std::memcpy(&v, bytes.data() + pos, sizeof(v));
        }
        pos += sizeof(v);
    }
    void operator()(f32& v) {
        u32 bits = std::bit_cast<u32>(v);
        (*this)(bits);
        v = std::bit_cast<f32>(bits);
        ok = ok && std::isfinite(v);
    }
    void operator()(vec2f& v) {
        (*this)(v.x);
        (*this)(v.y);
    }
    /// Everything that can be a number, up to this one.
    template <typename T>
    void operator()(T& v, u32 max) {
        u32 n = as<u32>(v);
        (*this)(n);
        ok = ok && n <= max;
        v = as<T>(ok ? n : 0);
    }
    template <typename List, typename Fn>
    void list(List& v, const Fn& fn) {
        u32 size = as<u32>(v.size());
        (*this)(size);
        for (u32 i = 0; i < size && ok; ++i) {
            if (reads) {
                v.resize(i + 1);
            }
            fn(v[i]);
        }
    }
};

void transfer(Archive& a, Recording& recording) {
    a(recording.window_size.x);
    a(recording.window_size.y);
    a(recording.cursor);
    a(recording.cursor_inside, 1);
    a.list(recording.updates, [&a](Recording::Update& update) {
        a(update.dt);
        a.ok = a.ok && update.dt >= 0.0F && update.dt < MAX_DT;
        a.list(update.events, [&a](Event& event) {
            u8 mods = event.mods.get();
            a(event.type, std::to_underlying(EventType::COMPOSITION));
            a(event.inside, 1);
            a(mods, std::numeric_limits<u8>::max());
            a(event.source, std::numeric_limits<u32>::max());
            a(event.letter, std::numeric_limits<u32>::max());
            a(event.cursor);
            a(event.value);
            a.list(event.text, [&a](char& c) {
                u8 byte = as<u8>(c);
                a(byte, std::numeric_limits<u8>::max());
                c = as<char>(byte);
            });
            event.mods = KeyModFlags{mods};
        });
    });
}
}  // namespace

Result Recording::save(const Path& path) {
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);  // Writing says what is wrong.
    Archive archive;
    transfer(archive, *this);
    return SaveFile::write(path, VERSION, archive.bytes);
}

Expected<Recording> Recording::load(const Path& path) {
    auto file_r = SaveFile::read(path);
    if (!file_r.has_value()) {
        return std::unexpected(file_r.error());
    }
    if (file_r->version != VERSION) {
        return std::unexpected(Result::VERSION_MISMATCH);
    }
    Recording ret;
    Archive archive{.bytes = std::move(file_r->bytes), .reads = true};
    transfer(archive, ret);
    // The backup of a save file would be another recording.
    if (file_r->from_backup || !archive.ok || archive.pos != archive.bytes.size()) {
        return std::unexpected(Result::CORRUPTED);
    }
    return ret;
}
}  // namespace mle::input

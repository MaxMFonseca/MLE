#include "Cook.h"

#include <algorithm>
#include <span>
#include <vector>

#include "Builder.h"
#include "Model.h"
#include "Texture.h"
#include "mle/core/Words.h"
#include "mle/utils/Archive.h"
#include "mle/utils/Hash.h"
#include "mle/utils/String.h"

namespace mle::cook {
namespace {
enum class Type : u8 { NONE, MODEL, PICTURE };

Type typeOf(std::string_view name) {
    const auto lower = toLower(name);
    const auto ends = [&](const char* ending) { return lower.ends_with(ending); };
    return ends(".glb") || ends(".gltf") ? Type::MODEL : ends(".png") || ends(".jpg") || ends(".jpeg") ? Type::PICTURE : Type::NONE;
}

/// Everything that decides what cook() makes
u64 hashOf(const Options& options, const std::vector<File::Source>& sources) {
    Writer writer;
    for (usize i = 0; i < KIND_VERSIONS.size(); ++i) {
        const bool counts = typeOf(sources[0].name) == Type::MODEL || as<Kind>(i) == Kind::TEXTURE;
        writer(counts ? KIND_VERSIONS.at(i) : u16{0});
    }
    writer(options, sources);
    return hash64(writer.bytes());
}

std::expected<void, std::string> cookPicture(const std::string& name, std::span<const u8> bytes, const Options& options, Quality quality, Builder& out) {
    const auto picture_r = readPicture(bytes);
    if (!picture_r) {
        return std::unexpected(fmt::format("{} {}", name, picture_r.error()));
    }
    auto [info, data] = cookTexture(*picture_r, options, quality);
    out.add("", info, std::move(data));
    return {};
}
}  // namespace

bool canCook(std::string_view name) {
    return typeOf(name) != Type::NONE;
}

std::expected<Bytes, std::string> cook(const std::string& name, const ReadFn& read, const Rules& rules, Quality quality, const ShareFn& share) {
    std::vector<File::Source> sources;
    const ReadFn read_source = [&](const std::string& file) {
        auto bytes_r = read(file);
        if (!std::ranges::contains(sources, file, &File::Source::name)) {
            sources.push_back({.name = file, .hash = bytes_r ? hashOfSource(*bytes_r) : 0});
        }
        return bytes_r;
    };
    if (!canCook(name)) {
        return std::unexpected(fmt::format("{}: only .glb, .gltf, .png, .jpg and .jpeg can be cooked", name));
    }
    auto bytes_r = read_source(name);
    if (!bytes_r) {
        return std::unexpected(fmt::format("{}: {}", name, bytes_r.error() == Result::NOT_FOUND ? "there is no such file" : "this file cannot be read"));
    }

    FileSettings settings;
    const auto settings_name = fmt::format("{}{}", name, Words::LUA);
    if (const auto settings_bytes_r = read_source(settings_name)) {
        auto settings_r = FileSettings::parse(settings_name, {rAs<const char*>(settings_bytes_r->data()), settings_bytes_r->size()});
        if (!settings_r) {
            return std::unexpected(settings_r.error());
        }
        settings = std::move(*settings_r);
    } else if (settings_bytes_r.error() != Result::NOT_FOUND) {
        return std::unexpected(fmt::format("{}: this file cannot be read", settings_name));
    }
    if (typeOf(name) == Type::PICTURE && !(settings.clips.empty() && settings.sockets.empty())) {
        return std::unexpected(fmt::format("{}: a picture has no clips and no sockets", settings_name));
    }
    const auto from_rules = rules.of(name);
    auto options = from_rules;
    settings.applyTo(options);

    Builder builder;
    const auto done_r = typeOf(name) == Type::MODEL ? cookModel(name, std::move(*bytes_r), settings, options, quality, read_source, builder)
                                                    : cookPicture(name, *bytes_r, options, quality, builder);
    if (!done_r) {
        return std::unexpected(done_r.error());
    }
    return builder.finish(hashOf(from_rules, sources), quality, sources, typeOf(name) == Type::MODEL ? share : ShareFn{});
}

u64 hashOfSource(std::span<const u8> content) {
    return std::max<u64>(hash64(content), 1);
}

bool isCurrent(const File& file, const HashFn& hash, const Rules& rules, Quality quality) {
    if (file.sources().empty() || file.quality() < quality) {
        return false;
    }
    std::vector<File::Source> sources;
    for (const auto& source : file.sources()) {
        sources.push_back({.name = source.name, .hash = hash(source.name)});
    }
    return file.sourceHash() == hashOf(rules.of(sources[0].name), sources);
}
}  // namespace mle::cook

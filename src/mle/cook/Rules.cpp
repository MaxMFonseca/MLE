#include "Rules.h"

#include <algorithm>
#include <ranges>

#include "mle/lua/KeyIndex.h"
#include "mle/lua/TableReader.h"

namespace mle::cook {
namespace {
enum class Format : u8 { COMPRESSED, RGBA8 };

template <typename T>
std::expected<T, std::string> parseFile(const std::string& file, std::string_view code) {
    Lua lua;
    lua.initAlone();
    T ret{};
    if (const auto table_r = lua.runFile(file, code)) {
        ret = lua::read<T>(*table_r).value_or(T{});
    }
    std::string text;
    for (const auto& error : lua.errors()) {
        const auto message = error.substr(0, error.find("\nstack traceback"));
        // A mistake in the whole table has no line and no key.
        const auto place = message.starts_with(file) ? "" : file + ": ";
        text += fmt::format("{}{}{}", text.empty() ? "" : "\n", place, message);
    }
    return text.empty() ? std::expected<T, std::string>{std::move(ret)} : std::unexpected(text);
}

/// A message about a value that Lua has read without a mistake
std::string messageAbout(const std::vector<std::string>& place, const std::string& file, std::string_view code, std::string_view text) {
    const auto path = std::ranges::fold_left(place, std::string{}, lua::joinPath);
    const auto line = lua::KeyIndex{code, {}}.find(path);
    return fmt::format("{}{}: {}: {}", file, line ? fmt::format(":{}", *line) : "", path, text);
}
}  // namespace

void Settings::read(lua::TableReader& r) {
    r.opt("triangles", triangles, {.min = 1});
    r.opt("lods", lods, {.min = 1, .max = MeshInfo::MAX_LODS});
    r.opt("max_texture", max_texture, {.min = 1, .max = TextureInfo::MAX_SIZE});
    r.opt("mips", mips);
    std::optional<Format> format;
    r.opt("format", format);
    if (format) {
        compressed = format == Format::COMPRESSED;
    }
    r.opt("use", use);
    r.opt("premultiplied", premultiplied);
}

void Settings::applyTo(Options& options) const {
    const auto apply = [](const auto& from, auto& to) { to = from.value_or(to); };
    apply(triangles, options.triangles);
    apply(lods, options.lods);
    apply(max_texture, options.max_texture);
    apply(mips, options.mips);
    apply(compressed, options.compressed);
    apply(use, options.use);
    apply(premultiplied, options.premultiplied);
}

void FileSettings::Event::read(lua::TableReader& r) {
    r.req("[1]", time, {.min = 0});
    r.req("[2]", name);
}

void FileSettings::Clip::read(lua::TableReader& r) {
    r.opt("loop", loop);
    r.opt("events", events);
}

void FileSettings::Socket::read(lua::TableReader& r) {
    r.opt("joint", joint);
    r.opt("position", position);
    r.opt("rotation", rotation, {.min = -360, .max = 360});
    r.opt("scale", scale);
}

void FileSettings::read(lua::TableReader& r) {
    Settings::read(r);
    r.opt("clips", clips);
    r.opt("sockets", sockets);
    r.opt("materials", materials);
}

std::expected<FileSettings, std::string> FileSettings::parse(const std::string& file, std::string_view code) {
    return parseFile<FileSettings>(file, code).transform([&](FileSettings settings) {
        settings.file_ = file;
        settings.code_ = code;
        return settings;
    });
}

std::string FileSettings::mistake(const std::vector<std::string>& place, std::string_view text) const {
    return messageAbout(place, file_, code_, text);
}

void Rules::Rule::read(lua::TableReader& r) {
    r.req("match", match);
    Settings::read(r);
}

std::expected<Rules, std::string> Rules::parse(const std::string& file, std::string_view code) {
    return parseFile<std::vector<Rule>>(file, code).transform([&](std::vector<Rule> rules) {
        Rules ret;
        ret.rules_ = std::move(rules);
        ret.file_ = file;
        ret.code_ = code;
        return ret;
    });
}

Options Rules::of(std::string_view name) const {
    Options ret;
    for (const auto& rule : rules_ | std::views::reverse) {  // So the first one wins.
        if (matches(rule.match, name)) {
            rule.applyTo(ret);
        }
    }
    return ret;
}

std::vector<std::string> Rules::unused(std::span<const std::string> names) const {
    std::vector<std::string> ret;
    for (usize i = 0; i < rules_.size(); ++i) {
        const auto& match = rules_[i].match;
        if (std::ranges::none_of(names, [&](const auto& name) { return matches(match, name); })) {
            ret.push_back(messageAbout({fmt::format("[{}]", i + 1), "match"}, file_, code_, fmt::format("no file matches \"{}\"", match)));
        }
    }
    return ret;
}

bool matches(std::string_view pattern, std::string_view name) {
    // reached[i]: what is done of the pattern can be the first i letters of the name.
    std::vector<bool> reached(name.size() + 1);
    reached[0] = true;
    while (!pattern.empty()) {
        const bool deep = pattern.starts_with("**");
        // enemies/**/a.glb is also enemies/a.glb.
        const bool folders = pattern.starts_with("**/");
        const char c = pattern.front();
        pattern.remove_prefix(folders ? 3 : deep ? 2 : 1);
        std::vector<bool> next(reached.size());
        bool before = false;
        for (usize i = 0; i < reached.size(); ++i) {
            const char last = i > 0 ? name[i - 1] : '/';
            if (c == '*') {
                before = reached[i] || (before && (deep || last != '/'));
                next[i] = folders ? reached[i] || (before && last == '/') : before;
            } else {
                next[i] = i > 0 && reached[i - 1] && (c == last || (c == '?' && last != '/'));
            }
        }
        reached = std::move(next);
    }
    return reached.back();
}
}  // namespace mle::cook

#include "MaterialReader.h"

#include <spdlog/fmt/ranges.h>

#include <algorithm>
#include <optional>
#include <utility>

#include "mle/cook/Cook.h"
#include "mle/core/FileName.h"
#include "mle/core/Logger.h"
#include "mle/core/Words.h"
#include "mle/lua/TableReader.h"

namespace mle::assets {
namespace {
std::string luaFile(std::string_view name) {
    return fmt::format("{}{}", name, Words::LUA);
}

/// "mods/bob/materials/boss.lua". The file may go away at any time, also while its Lua code runs.
std::string labelOf(const std::string& file) {
    const auto files = Files::i().find(file);
    return files.empty() ? file : files.front().label;
}

/// The name of another file in a material
struct Link {
    std::string name;

    static std::expected<Link, std::string> fromLua(const sol::object& v) {
        return lua::to<std::string>(v).and_then([](std::string name) -> std::expected<Link, std::string> {
            auto mistake = MaterialReader::mistakeIn(name);
            return mistake.empty() ? std::expected<Link, std::string>{Link{std::move(name)}} : std::unexpected(std::move(mistake));
        });
    }
};

/// What has to be known before the rest can be read
struct Links {
    std::optional<Link> from;
    std::optional<Link> surface;

    void read(lua::TableReader& r) {
        const auto read_link = [&](std::string_view key, std::optional<Link>& link) {
            if (r.has(key)) {  // One that is wrong would only lead to more mistakes.
                r.req(key, link);
            }
        };
        read_link("from", from);
        read_link("surface", surface);
        r.allowOtherKeys();
    }
};
}  // namespace

MaterialReader::MaterialReader(Fronts& fronts) :
    fronts_(fronts) {
}
MaterialReader::~MaterialReader() = default;

bool MaterialReader::isInModel(std::string_view name) {
    return cook::canCook(name.substr(0, name.find('#')));
}

std::string MaterialReader::mistakeIn(const std::string& name) {
    const auto file = isInModel(name) ? std::string{FileName{name}.file()} : luaFile(name);
    return Files::i().has(file) ? std::string{} : Files::i().whyMissing(file);
}

MaterialReader::Found MaterialReader::read(const std::string& name) {
    const std::scoped_lock lock{mutex_};
    if (lua_) {
        lua_->adopt();
    }
    Found ret;
    std::vector<std::string> way;
    ret.look = lookOf(name, {}, way, ret);
    return ret;
}

std::vector<std::string> MaterialReader::reload(const std::vector<std::string>& files) {
    const std::scoped_lock lock{mutex_};
    if (!lua_) {
        return {};
    }
    lua_->adopt();
    return lua_->reload(files);
}

std::shared_ptr<const MaterialLook> MaterialReader::lookOf(const std::string& name, const std::string& place, std::vector<std::string>& way, Found& found) {
    if (isInModel(name)) {
        const FileName file{name};
        found.files.emplace_back(file.file());
        const auto front = fronts_.get(found.files.back());
        if (!front) {
            found.to_cook = found.files.back();
            return nullptr;
        }
        fronts_.check(front);
        if (const auto* const part = front->find(file.part(), cook::Kind::MATERIAL)) {
            return std::make_shared<MaterialLook>(MaterialLook::of(*front, std::get<cook::MaterialInfo>(part->info)));
        }
        if (front->error.empty()) {  // Otherwise it has been reported already.
            found.error = place + front->mistakeIn(file.part(), cook::Kind::MATERIAL);
            found.is_gone = way.empty();
        }
        return nullptr;
    }

    const auto file = luaFile(name);
    found.files.push_back(file);
    const bool is_circle = std::ranges::contains(way, name);
    way.push_back(name);
    if (is_circle) {
        found.error = fmt::format("{}a material comes from itself: {}", place, fmt::join(way, " -> "));
        return nullptr;
    }
    if (found.error = mistakeIn(name); !found.error.empty()) {
        return nullptr;
    }
    if (!lua_) {
        lua_ = std::make_unique<Lua>();
        lua_->init();
    }
    const auto table_r = require(name, found);
    const auto links_r = table_r ? lua::read<Links>(*table_r) : std::unexpected(table_r.error());
    if (!links_r) {
        return nullptr;  // Lua has said why.
    }
    MaterialLook start;
    if (links_r->from) {
        const auto parent = lookOf(links_r->from->name, lua_->whereIs("from", labelOf(file)) + ": from: ", way, found);
        if (!parent) {
            return nullptr;
        }
        start = *parent;
    }
    if (links_r->surface) {
        const bool is_other = !start.surface || start.surface->name != links_r->surface->name;
        start.surface = surfaceOf(links_r->surface->name, found);
        if (!start.surface) {
            return nullptr;
        }
        if (is_other) {
            start.values = start.surface->values;
            start.surface_pictures = start.surface->pictures;
        }
    }
    auto look = lua::TableReader{*table_r, {}}.read([&] { return start; });
    return look ? std::make_shared<const MaterialLook>(std::move(*look)) : nullptr;
}

Expected<sol::object> MaterialReader::require(const std::string& name, Found& found) {
    auto ret = lua_->require(name);
    if (ret && lua::typeOf(*ret) != sol::type::table) {
        found.error = fmt::format("{}: expected a table, got {}", labelOf(luaFile(name)), lua::describe(*ret));
        return std::unexpected(Result::LUA_ERROR);
    }
    return ret;
}

std::shared_ptr<const Surface> MaterialReader::surfaceOf(const std::string& name, Found& found) {
    found.files.push_back(luaFile(name));
    const auto table_r = require(name, found);
    auto surface_r = table_r ? lua::read<Surface>(*table_r) : std::unexpected(table_r.error());
    if (!surface_r) {
        return nullptr;
    }
    surface_r->name = name;
    return std::make_shared<const Surface>(std::move(*surface_r));
}
}  // namespace mle::assets

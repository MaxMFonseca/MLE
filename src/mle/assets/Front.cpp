#include "Front.h"

#include <algorithm>
#include <utility>

#include "OwnCook.h"
#include "mle/cook/Cook.h"
#include "mle/core/Words.h"
#include "mle/utils/String.h"

namespace mle::assets {
std::shared_ptr<Front> Front::read(const std::string& name) {
    auto ret = std::make_shared<Front>();
    ret->name = name;
    ret->asked = {name};
    const auto [cooked, raw] = formsOf(name);
    if (!cooked && !raw) {
        ret->error = Files::i().whyMissing(name);
        return ret;
    }
    if (cooked) {
        ret->source = *cooked;
        auto open_r = Files::i().open(ret->source);
        if (open_r && ret->take(*open_r)) {
            return ret;
        }
        ret->error = open_r ? fmt::format("{}: {}", cooked->label, ret->error) : fmt::format("{} cannot be read", cooked->label);
    }
    if (raw) {  // Nobody has cooked it, or another version of the engine has.
        ret->source = *raw;
        ret->is_raw = cook::canCook(name);
        ret->error = fmt::format("{}: only .glb, .gltf, .png, .jpg and .jpeg can be a model, a clip or a picture", raw->label);
    }
    return ret;
}

bool Front::take(OpenFile& cooked) {
    auto bytes_r = cook::File::readFront(cooked);
    if (!bytes_r) {
        error = "it cannot be read";
        return false;
    }
    bytes = std::move(*bytes_r);
    auto file_r = cook::File::open(bytes);
    if (!file_r) {
        error = file_r.error();
        return false;
    }
    file = std::move(*file_r);
    if (bytes.size() < file.size()) {
        bytes = Bytes{};
    }
    error.clear();
    return true;
}

std::string_view Front::sourceLabel() const {
    const std::string_view label = source.label;
    return label.substr(0, label.size() - (label.ends_with(Words::COOKED) ? Words::COOKED.size() : 0));
}

std::string Front::mistakeIn(std::string_view part, cook::Kind kind) const {
    if (is_raw) {
        return {};  // Nobody knows yet.
    }
    if (!error.empty() || file.find(part, kind) != nullptr) {
        return error;
    }
    return fmt::format("{}: {}", sourceLabel(),
                       part.empty() ? fmt::format("there is no {} in this file", toLower(enumName(kind))) : file.whyMissing(part, kind));
}

std::expected<Bytes, std::string> Front::readData(const cook::Part& part) const {
    const auto fail = [&](std::string_view what, std::string_view why) { return std::unexpected(fmt::format("{} {}", what, why)); };
    std::string label = own.empty() ? source.label : toText(own);
    Bytes ret;
    if (const auto data = file.data(part); !data.empty()) {
        ret.assign(data.begin(), data.end());
    } else if (part.isShared()) {
        const auto files = Files::i().find(part.sharedName());
        if (files.empty()) {
            return fail(label, fmt::format("needs {}, which is not there. Cook it again", part.sharedName()));
        }
        label = files.front().label;
        auto bytes_r = Files::i().read(files.front());
        if (!bytes_r) {
            return fail(label, "cannot be read");
        }
        ret = std::move(*bytes_r);
    } else {
        auto open_r = own.empty() ? Files::i().open(source) : OpenFile::open(own);
        if (open_r && open_r->size() != file.size()) {
            return fail(label, "is damaged");
        }
        ret.resize(as<usize>(part.size));
        if (!open_r || !open_r->read(part.offset, ret)) {
            return fail(label, "cannot be read");
        }
    }
    return file.isIntact(part, ret) ? std::expected<Bytes, std::string>{std::move(ret)} : fail(label, "is damaged");
}

bool Front::comesFrom(std::span<const std::string> files) const {
    const auto is_changed = [&](std::string_view file) { return std::ranges::contains(files, file); };
    return is_changed(name) || is_changed(Words::COOK_RULES) || std::ranges::any_of(asked, is_changed) ||
           std::ranges::any_of(file.sources(), is_changed, &cook::File::Source::name) ||
           std::ranges::any_of(file.parts(), [&](const cook::Part& part) { return part.isShared() && is_changed(part.sharedName()); });
}

bool Front::isLike(const Front& other) const {
    const auto same = [](const cook::Part& a, const cook::Part& b) { return a.name == b.name && a.hash == b.hash && a.kind() == b.kind(); };
    return error == other.error && std::ranges::equal(file.parts(), other.file.parts(), same);
}
}  // namespace mle::assets

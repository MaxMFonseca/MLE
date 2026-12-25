#include "Files.h"

#include <spdlog/fmt/ranges.h>

#include <algorithm>
#include <array>
#include <iterator>
#include <ranges>
#include <tuple>

#include "Logger.h"
#include "Threads.h"
#include "Words.h"
#include "mle/utils/Stopwatch.h"
#include "mle/utils/String.h"

namespace mle {
namespace {
/// A tool makes ui/rect.frag.spv from ui/rect.frag. Both are the file ui/rect.frag, in another form. The one who loads it knows them by
/// their first bytes.
constexpr std::array<std::string_view, 2> MADE_BY_TOOLS{".spv", Words::COOKED};

std::string_view withoutToolEnding(std::string_view path) {
    for (const auto ending : MADE_BY_TOOLS) {
        if (path.ends_with(ending)) {
            path.remove_suffix(ending.size());
        }
    }
    return path;
}

std::string_view folderOf(std::string_view name) {
    return name.substr(0, name.rfind('/') + 1);
}

/// By name. Of those with the same name, the one that counts comes first: that of the highest layer, and in there the one that a tool has
/// made, which has the longer path. The ~ turns the order around.
constexpr auto ORDER = [](const Files::File& f) { return std::tuple{std::string_view{f.name}, ~f.layer, ~f.packed.path.size()}; };
}  // namespace

std::vector<Files::Layer> Files::readLayers(const Path& file) {
    std::error_code ec;
    if (!std::filesystem::exists(file, ec)) {
        MLE_E("There is no {}. It says where the files of the game are", file);
        return {};
    }
    std::vector<Layer> layers;
    const auto text_r = readFileString(file);
    for (const auto& [line, name, value] : parseSettings(text_r ? *text_r : std::string_view{})) {
        const auto path = Path{std::u8string{value.begin(), value.end()}};
        if (name.empty()) {
            MLE_E("{}:{}: expected a line like \"game = res\", got \"{}\"", file, line, value);
        } else if (std::filesystem::exists(file.parent_path() / path, ec)) {
            layers.push_back({.name = std::string{name}, .path = file.parent_path() / path, .watched = path.is_absolute()});
        } else if (name.starts_with(Words::DLC)) {
            MLE_I("{} is not there", name);
        } else {
            MLE_E("The files of the game are not complete: {} is missing", file.parent_path() / path);
        }
    }
    return layers;
}

void Files::init(std::vector<Layer> layers) {
    const Stopwatch time;
    layers_ = std::move(layers);
    Look now;
    for (const auto& layer : layers_) {
        auto package_r = listPackage(layer.path);
        now.push_back(package_r ? std::move(*package_r) : Package{.files = {}, .problems = {package_r.error()}});
    }
    tree_ = makeTree(layers_, now);
    for (const auto& problem : tree_->problems) {
        MLE_W("{}", problem);
    }
    MLE_I("Files: {} in {} layers, after {:.1f} ms", tree_->files.size(), layers_.size(), time.elapsedMSFloat());

    developing_ = std::ranges::any_of(layers_, [](const Layer& layer) { return layer.watched && !layer.name.starts_with(Words::MODS); });
    if (std::ranges::any_of(layers_, &Layer::watched)) {
        watch_ = std::make_unique<Watch>();
        watch_->used = now;
        watch_->last = std::move(now);
    }
}

void Files::shutdown() {
    if (!job_.done()) {
        Jobs::i().wait(job_);
    }
}

std::shared_ptr<const Files::Tree> Files::makeTree(const std::vector<Layer>& layers, const Look& look) {
    auto tree = std::make_shared<Tree>();
    const auto engine_folder = fmt::format("{}/", Words::ENGINE);
    for (usize i = 0; i < layers.size(); ++i) {
        const auto prefix = layers[i].name + '/';
        for (const auto& packed : look[i].files) {
            // The game may replace a file of the engine. Then messages have to say which one of them they mean.
            const bool is_plain = layers[i].name == Words::ENGINE || (layers[i].name == Words::GAME && !packed.path.starts_with(engine_folder));
            tree->files.push_back(
                {.name = std::string{withoutToolEnding(packed.path)}, .label = is_plain ? packed.path : prefix + packed.path, .layer = i, .packed = packed});
        }
        for (const auto& problem : look[i].problems) {
            tree->problems.push_back(fmt::format("{}: {}", layers[i].name, problem));
        }
    }
    std::ranges::sort(tree->files, {}, ORDER);
    return tree;
}

std::shared_ptr<const Files::Tree> Files::tree() const {
    const std::scoped_lock lock{mutex_};
    return tree_;
}

std::vector<Files::File> Files::find(std::string_view name) const {
    const auto tree = this->tree();
    const auto found = std::ranges::equal_range(tree->files, name, {}, &File::name);
    return {found.begin(), found.end()};
}

Expected<Bytes> Files::read(std::string_view name) const {
    const auto files = find(name);
    if (files.empty()) {
        MLE_E("{}", whyMissing(name));
        return std::unexpected(Result::NOT_FOUND);
    }
    return read(files.front());
}

Expected<Bytes> Files::read(const File& file) const {
    return readPackedFile(layers_[file.layer].path, file.packed);
}

Expected<std::string> Files::readText(std::string_view name) const {
    return read(name).transform([](const Bytes& bytes) { return std::string{bytes.begin(), bytes.end()}; });
}

Expected<OpenFile> Files::open(std::string_view name) const {
    const auto files = find(name);
    if (files.empty()) {
        MLE_E("{}", whyMissing(name));
        return std::unexpected(Result::NOT_FOUND);
    }
    return open(files.front());
}

Expected<OpenFile> Files::open(const File& file) const {
    return openPackedFile(layers_[file.layer].path, file.packed);
}

std::vector<std::string> Files::list(std::string_view folder, std::string_view ending, usize below) const {
    const auto prefix = folder.empty() ? std::string{} : fmt::format("{}/", folder);
    const auto tree = this->tree();
    std::vector<std::string> names;
    for (auto it = std::ranges::lower_bound(tree->files, prefix, {}, &File::name); it != tree->files.end() && it->name.starts_with(prefix); ++it) {
        if (it->layer < below && it->name.ends_with(ending) && (names.empty() || names.back() != it->name)) {
            names.push_back(it->name);
        }
    }
    return names;
}

std::string Files::whyMissing(std::string_view name, usize below) const {
    // Somebody who mistypes a name has either the folder right or the file.
    const auto folder = folderOf(name);
    const auto file = toLower(name.substr(folder.size()));
    const auto lower = toLower(name);
    const bool is_lua = name.ends_with(Words::LUA);
    std::vector<std::string> in_folder;
    std::string match;
    usize match_layer = below;  // The lowest one, because a mod may have it in a wrong folder too.
    const auto tree = this->tree();
    for (const auto& other : tree->files) {
        if (other.layer >= below || other.name.ends_with(Words::LUA) != is_lua) {
            continue;  // When bow.png is missing, nobody has meant bow.lua next to it.
        }
        const auto its_folder = folderOf(other.name);
        if (other.name.size() == lower.size() && toLower(other.name) == lower) {
            match = other.name;
            break;
        }
        const auto its_file = other.name.substr(its_folder.size());
        if (its_file.size() == file.size() && other.layer < match_layer && toLower(its_file) == file) {
            match = other.name;
            match_layer = other.layer;
        } else if (its_folder == folder) {
            in_folder.push_back(its_file);
        }
    }
    if (const auto closest = closestMatch(file, in_folder); match.empty() && !closest.empty()) {
        match = fmt::format("{}{}", folder, closest);
    }
    return fmt::format("there is no file \"{}\"{}", name, match.empty() ? "" : fmt::format(", did you mean \"{}\"?", match));
}

/// What counts from now on. A file that does not look the same twice in a row is still being written, so it stays as it was.
Package Files::settled(const Package& used, const Package& last, const Package& now) {
    const auto in = [](const Package& package, const PackedFile& file) -> const PackedFile* {
        const auto it = std::ranges::lower_bound(package.files, file.path, {}, &PackedFile::path);
        return it != package.files.end() && it->path == file.path ? &*it : nullptr;
    };
    Package ret{.files = {}, .problems = now.problems == last.problems ? now.problems : used.problems};
    for (const auto& file : now.files) {
        const auto* const before = in(last, file);
        const auto* const known = in(used, file);
        if (before != nullptr && *before == file) {
            ret.files.push_back(file);
        } else if (known != nullptr) {
            ret.files.push_back(*known);
        }
    }
    // Some programs delete a file before they write it again. So it is only gone when it is gone twice.
    std::ranges::copy_if(used.files, std::back_inserter(ret.files),
                         [&](const PackedFile& file) { return in(now, file) == nullptr && in(last, file) != nullptr; });
    std::ranges::sort(ret.files, {}, &PackedFile::path);
    return ret;
}

std::vector<std::string> Files::differences(const Tree& before, const Tree& after) {
    const auto content = [](const File& f) { return std::tuple{ORDER(f), f.packed.stamp, f.packed.size, f.packed.offset}; };
    std::vector<File> changed;
    std::ranges::set_symmetric_difference(before.files, after.files, std::back_inserter(changed), {}, content, content);
    std::vector<std::string> names;
    std::ranges::transform(changed, std::back_inserter(names), &File::name);
    names.erase(std::ranges::unique(names).begin(), names.end());
    return names;
}

void Files::Watch::look(const std::vector<Layer>& layers, const Tree& before) {
    const auto start = std::chrono::steady_clock::now();
    Look newer = used;
    for (usize i = 0; i < layers.size(); ++i) {
        if (!layers[i].watched) {
            continue;
        }
        if (auto now_r = listPackage(layers[i].path)) {
            newer[i] = settled(used[i], last[i], *now_r);
            last[i] = std::move(*now_r);
        } else {
            newer[i].problems = {std::move(now_r.error())};  // Its files stay as they were, for example while somebody copies a zip file.
        }
    }
    if (newer != used) {
        tree = makeTree(layers, newer);
        changed = differences(before, *tree);
        used = std::move(newer);
    }
    // More files take longer, but this never needs more than a tenth of a core.
    const auto end = std::chrono::steady_clock::now();
    next = end + std::max<std::chrono::steady_clock::duration>(200ms, (end - start) * 10);
}

std::vector<std::string> Files::takeChanged() {
    MLE_ASSERT_THREAD(MAIN);
    if (!watch_ || !(developing_ || live_reload_.get()) || !job_.done()) {
        return {};
    }
    if (const auto after = std::exchange(watch_->tree, nullptr)) {
        const auto before = tree();
        {
            const std::scoped_lock lock{mutex_};
            tree_ = after;
        }
        for (const auto& problem : after->problems) {
            if (!std::ranges::contains(before->problems, problem)) {
                MLE_W("{}", problem);
            }
        }
    }
    auto changed = std::exchange(watch_->changed, {});
    if (std::chrono::steady_clock::now() >= watch_->next) {
        job_ = Jobs::i().run({.name = "Look for changed files"}, [this, before = tree()] { watch_->look(layers_, *before); });
    }
    return changed;
}

void Files::print(std::string_view text) const {
    bool found = false;
    for (const auto& name : list({})) {
        const auto files = find(name);
        const bool all_count = name.ends_with(Words::PATCH) || name == Words::MOD_FILE;
        if (std::ranges::any_of(files, [&](const File& file) { return file.label.contains(text); })) {
            const auto labels = files | std::views::transform(&File::label);
            MLE_I("{}", fmt::join(labels, all_count ? " and " : " instead of "));
            found = true;
        }
    }
    if (!found) {
        MLE_I("{}", whyMissing(text));
    }
}
}  // namespace mle

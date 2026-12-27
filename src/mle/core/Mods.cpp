#include "Mods.h"

#include <spdlog/fmt/ranges.h>

#include <algorithm>
#include <array>
#include <expected>
#include <iterator>
#include <ranges>
#include <utility>

#include "Console.h"
#include "CrashHandler.h"
#include "Logger.h"
#include "Threads.h"
#include "Words.h"
#include "mle/utils/String.h"

namespace mle {
namespace {
constexpr auto MOD_FILE = Words::MOD_FILE;

/// 1.10 is higher than 1.9, and 1.4 the same as 1.4.0.
using Version = std::array<u32, 4>;
Expected<Version> toVersion(std::string_view text) {
    Version ret{};
    const auto parts = split(text, '.');
    for (usize i = 0; i < parts.size(); ++i) {
        const auto number_r = strTo<u32>(parts[i]);
        if (!number_r || i == ret.size()) {
            return std::unexpected(Result::PARSE_ERROR);
        }
        ret[i] = *number_r;
    }
    return ret;
}
bool isOlder(std::string_view version, std::string_view than) {
    return toVersion(version).value_or(Version{}) < toVersion(than).value_or(Version{});
}

bool isId(std::string_view text) {
    return !text.empty() && std::ranges::all_of(text, isNameChar) && toLower(text) == text;
}

/// Fills a mod with what its mod.txt says. Returns the first mistake.
std::string parse(std::string_view text, Mod& mod) {
    const std::map<std::string, std::string*, std::less<>> texts{{"id", &mod.id},         {"name", &mod.name},   {"version", &mod.version},
                                                                 {"author", &mod.author}, {"about", &mod.about}, {"game", &mod.game}};
    for (const auto& [line, name, value] : parseSettings(text)) {
        if (const auto it = texts.find(name); it != texts.end()) {
            *it->second = value;
            continue;
        }
        if (name != "needs" && name != "after") {
            const std::vector<std::string> names{"id", "name", "version", "author", "about", "game", "needs", "after"};
            const auto match = closestMatch(name, names);
            return fmt::format("{}:{}: expected a line like \"{} = ...\", got \"{}\"", MOD_FILE, line, match.empty() ? "name" : match,
                               name.empty() ? value : name);
        }
        for (const auto entry : split(value, ',', false)) {
            const auto words = split(trim(entry), ' ', false);
            if (words.empty() || words.size() > 2 || !isId(words[0]) || (words.size() == 2 && !toVersion(words[1]))) {
                return fmt::format("{}:{}: expected a line like \"needs = alice_bows 2.0, bob_frost\", got \"{}\"", MOD_FILE, line, value);
            }
            if (name == "after") {
                mod.after.emplace_back(words[0]);
            } else {
                mod.needs.emplace(words[0], words.size() == 2 ? words[1] : "0");
            }
        }
    }
    if (!isId(mod.id)) {
        mod.id.clear();
        return fmt::format("{} needs a line like \"id = bob_frost\", with letters from a to z, digits and _", MOD_FILE);
    }
    return mod.version.empty() || toVersion(mod.version) ? "" : fmt::format("{}: a version has only numbers and dots, like 1.2", MOD_FILE);
}

bool isZip(const Path& path) {
    std::error_code ec;
    return toLower(fmt::format("{}", path.extension())) == ".zip" && std::filesystem::is_regular_file(path, ec);
}

/// Windows would find a Mod.txt too, but then the mod only works there.
bool hasModFile(const Path& folder) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(folder / MOD_FILE, ec)) {
        return false;
    }
    const auto files_r = getEntriesInDirectory(folder);
    return files_r && std::ranges::contains(*files_r, Path{MOD_FILE}, &Path::filename);
}

/// For a package without a mod.txt at the right place, which has a "Mod.txt" or a "Frost Weapons/mod.txt". Windows hides the end of mod.txt.txt.
std::string nearlyModFile(const Package& package) {
    const auto is_meant = [](const PackedFile& file) {
        const auto name = toLower(file.path.substr(file.path.rfind('/') + 1));
        return name == MOD_FILE || name == fmt::format("{}.txt", MOD_FILE);
    };
    const auto it = std::ranges::find_if(package.files, is_meant);
    return it != package.files.end() ? fmt::format(". There is only a \"{}\"", it->path) : std::string{};
}

std::expected<std::string, std::string> readModFile(const Path& package) {
    constexpr u64 MAX_SIZE = 65'536;  // A small zip file may have gigabytes of anything under this name.
    std::error_code ec;
    PackedFile file{.path = std::string{MOD_FILE}, .size = std::filesystem::file_size(package / MOD_FILE, ec)};
    if (isZip(package)) {
        const auto package_r = listPackage(package);
        if (!package_r) {
            return std::unexpected(package_r.error());
        }
        const auto it = std::ranges::find(package_r->files, MOD_FILE, &PackedFile::path);
        if (it == package_r->files.end()) {
            return std::unexpected(fmt::format("there is no {} in it{}", MOD_FILE, nearlyModFile(*package_r)));
        }
        file = *it;
    }
    const auto bytes_r = file.size <= MAX_SIZE ? readPackedFile(package, file) : std::unexpected(Result::CORRUPTED);
    if (!bytes_r) {
        return std::unexpected(fmt::format("its {} is broken", MOD_FILE));
    }
    return std::string{bytes_r->begin(), bytes_r->end()};
}

std::string_view withoutEnding(std::string_view name, std::string_view ending) {
    return name.substr(0, name.size() - ending.size());
}

std::string_view endingOf(std::string_view name) {
    const usize point = name.rfind('.');
    return point == std::string_view::npos ? std::string_view{} : name.substr(point);
}

/// weapons/bow.glb for weapons/bow.glb.lua, which has the settings for it, and nothing for other files. No module has a dot in its name.
std::string_view ownerOf(std::string_view name) {
    const auto owner = name.ends_with(Words::LUA) ? withoutEnding(name, Words::LUA) : std::string_view{};
    return owner.substr(owner.rfind('/') + 1).contains('.') ? owner : std::string_view{};
}

/// "weapons/bob_frost_bow.lua" and "bob_frost/ice.png" are new files of bob_frost.
bool isMarkedAsNew(std::string_view name, std::string_view id) {
    return std::ranges::any_of(split(name, '/'), [&](std::string_view part) {
        return part.starts_with(id) && (part.size() == id.size() || part[id.size()] == '_' || part[id.size()] == '.');
    });
}

/// Why another mod cannot run that needs this one, or nothing.
std::string problemWith(const Mod* needed, std::string_view id, std::string_view version) {
    if (needed == nullptr || needed->path.empty()) {
        return fmt::format("it needs {}, which is not there", id);
    }
    if (!needed->on) {
        return fmt::format("it needs {}, which is off", id);
    }
    if (!needed->problem.empty()) {
        return fmt::format("it needs {}, which cannot run itself", id);
    }
    const auto its_version = needed->version.empty() ? std::string{"one without a version"} : needed->version;
    return isOlder(needed->version, version) ? fmt::format("it needs {} {}, but {} is there", id, version, its_version) : std::string{};
}
}  // namespace

void Mods::init(const CI& ci) {
    game_version_ = ci.game_version;
    marker_ = ci.marker;
    mod_files_ = ci.mod_files;
    std::ranges::for_each(ci.folders, [this](const Path& folder) { findIn(folder, mods_.size(), true); });

    std::error_code ec;
    if (std::filesystem::exists(marker_, ec)) {
        const auto text = readFileString(marker_).value_or("");
        const auto file = text.substr(0, text.find('\n'));
        safe_start_ =
            fmt::format("The last start with mods has not worked, so they are off now{}{}", file.empty() ? "" : ". The last file that ran was ", file);
        MLE_W("{}", safe_start_);
        std::ignore = enabled_.set(false);
        std::ignore = Console::i().saveSettings();  // Now, because this start may not work either.
        std::filesystem::remove(marker_, ec);
    }

    update();
    if (enabled_.get()) {
        for (const auto& mod : mods_ | std::views::filter(&Mod::on)) {
            if (!mod.problem.empty()) {
                MLE_W("The mod {} is not used: {}", mod.id, mod.problem);
                continue;
            }
            // Whoever works on a mod has it in the player's folder, which is the first one.
            const bool is_own = mod.path.native().starts_with((ci.folders.front() / "").native());
            layers_.push_back({.name = fmt::format("{}{}", Words::MODS, mod.id), .path = mod.path, .watched = is_own});
        }
    }
    if (!layers_.empty() && !marker_.empty()) {
        marker_file_.open(marker_, std::ios::binary);  // Otherwise Windows makes \r\n of a \n.
    }
    used_ = next_;
    const auto* const none = enabled_.get() ? "none" : "none, because mods.enabled is off. It stays off until somebody switches it on";
    MLE_I("Mods: {}", used_.empty() ? none : used_);
}

void Mods::findIn(const Path& folder, usize first, bool deeper) {
    std::error_code ec;
    if (!std::filesystem::is_directory(folder, ec)) {
        return;
    }
    auto entries = getEntriesInDirectory(folder).value_or(std::vector<Path>{});
    std::ranges::sort(entries);
    for (const auto& path : entries) {
        if (isForeign(toText(path.filename()))) {
            continue;
        }
        if (isZip(path) || hasModFile(path)) {
            add(path, first);
            continue;
        }
        const usize count = mods_.size() + problems_.size();
        if (deeper) {
            findIn(path, first, false);  // Whoever unpacks a zip file often gets a folder in a folder.
        }
        if (deeper && mods_.size() + problems_.size() == count) {
            const auto package = std::filesystem::is_directory(path, ec) ? listPackage(path).value_or(Package{}) : Package{};
            addProblem(fmt::format("{} is no mod. A mod is a folder or a zip file with a {} in it{}", path, MOD_FILE, nearlyModFile(package)));
        }
    }
}

void Mods::add(const Path& path, usize first) {
    Mod mod;
    mod.path = path;
    const auto text_r = readModFile(path);
    if (const auto problem = text_r ? parse(*text_r, mod) : text_r.error(); !problem.empty()) {
        addProblem(fmt::format("{} is not used: {}", path, problem));
        return;
    }
    mod.name = mod.name.empty() ? mod.id : mod.name;
    const auto other = std::ranges::find(mods_, mod.id, &Mod::id);
    if (other == mods_.end()) {
        mods_.push_back(std::move(mod));
        return;
    }
    // The player's own folder comes first. So the author of a mod can work on it although it is there from the Workshop too.
    if (as<usize>(other - mods_.begin()) >= first && isOlder(other->version, mod.version)) {
        std::swap(*other, mod);
    }
    addProblem(fmt::format("The mod {} is there twice: {} is used, {} is not", mod.id, other->path, mod.path));
}

void Mods::update() {
    const auto text = list_.get();
    const auto list = split(text, ' ', false);
    for (const auto entry : list) {
        const auto id = entry.substr(entry.starts_with('-') ? 1 : 0);
        if (find(id) == nullptr) {
            mods_.push_back({.id = std::string{id}, .name = std::string{id}, .problem = "it is not there"});
        }
    }
    const auto place = [&](const Mod& mod) { return std::ranges::find_if(list, [&](auto id) { return id == mod.id || id == "-" + mod.id; }) - list.begin(); };
    std::ranges::stable_sort(mods_, {}, place);
    for (auto& mod : mods_) {
        mod.on = !std::ranges::contains(list, "-" + mod.id);
        mod.is_new = as<usize>(place(mod)) == list.size();
        mod.problem = mod.path.empty() ? mod.problem : "";
    }
    sort();
    markProblems();

    next_.clear();
    for (auto& mod : mods_) {
        if (!enabled_.get() && mod.on && mod.problem.empty()) {
            mod.problem = "all mods are off";
        }
        if (mod.on && mod.problem.empty()) {
            next_ += fmt::format("{}{}{}{}", next_.empty() ? "" : ", ", mod.id, mod.version.empty() ? "" : " ", mod.version);
        }
    }
}

void Mods::sort() {
    // Every mod lies above the ones it names. Apart from that, the list of the player stays as it is.
    const auto lies_above = [](const Mod& mod, const Mod& other) { return mod.needs.contains(other.id) || std::ranges::contains(mod.after, other.id); };
    std::vector<Mod> sorted;
    while (!mods_.empty()) {
        auto it = std::ranges::find_if(
            mods_, [&](const Mod& mod) { return std::ranges::none_of(mods_, [&](const Mod& other) { return &mod != &other && lies_above(mod, other); }); });
        if (it == mods_.end()) {
            // The first mod may only wait for a circle. Whoever goes down often enough is in one, and then comes past all of its mods.
            auto lower = mods_.begin();
            for (usize i = 0; i < 2 * mods_.size(); ++i) {
                it = i < mods_.size() ? lower : std::min(it, lower);
                lower = std::ranges::find_if(mods_, [&](const Mod& other) { return &*lower != &other && lies_above(*lower, other); });
            }
            addProblem(fmt::format("The mods {} want to lie above each other, so the list of the player decides",
                                   fmt::join(mods_ | std::views::transform(&Mod::id), ", ")));
        }
        sorted.push_back(std::move(*it));
        mods_.erase(it);
    }
    mods_ = std::move(sorted);
}

void Mods::markProblems() {
    // A mod that does not run may stop another one, so this goes on until nothing changes.
    for (bool changed = true; std::exchange(changed, false);) {
        for (auto& mod : mods_) {
            for (const auto& [id, version] : mod.needs) {
                const auto problem = problemWith(find(id), id, version);
                if (mod.problem.empty() && !problem.empty()) {
                    mod.problem = problem;
                    changed = true;
                }
            }
        }
    }
}

void Mods::setOn(std::string_view id, bool on) {
    if (const auto it = std::ranges::find(mods_, id, &Mod::id); it != mods_.end()) {
        it->on = on;
        save();
    }
}

void Mods::move(std::string_view id, usize place) {
    if (const auto it = std::ranges::find(mods_, id, &Mod::id); it != mods_.end()) {
        auto mod = std::move(*it);
        mods_.erase(it);
        mods_.insert(mods_.begin() + as<isize>(std::min(place, mods_.size())), std::move(mod));
        save();
    }
}

void Mods::save() {
    MLE_ASSERT_THREAD(MAIN);
    std::ignore = list_.set(fmt::format("{}", fmt::join(mods_ | std::views::transform([](const Mod& mod) { return (mod.on ? "" : "-") + mod.id; }), " ")));
    std::ignore = enabled_.set(true);
    update();
}

const Mod* Mods::find(std::string_view id) const {
    const auto it = std::ranges::find(mods_, id, &Mod::id);
    return it != mods_.end() ? &*it : nullptr;
}

const Mod* Mods::modOf(const Files::File& file) const {
    const std::string_view layer = Files::i().layers()[file.layer].name;
    return layer.starts_with(Words::MODS) ? find(layer.substr(Words::MODS.size())) : nullptr;
}

void Mods::check(std::span<const std::string> names) {
    Known known;
    for (const auto& name : Files::i().list({}, {}, Files::i().layers().size() - layers_.size())) {
        known.folders.insert(name.substr(0, name.find('/')));
        if (const auto ending = endingOf(name); ending != ".txt") {  // Those are for people, like the license of a font. Mods have them everywhere.
            known.endings.emplace(ending);
        }
    }
    std::set<std::string> all{names.begin(), names.end()};
    for (const auto& name : names) {
        if (name.ends_with(Words::LUA) && !name.ends_with(Words::PATCH)) {  // It may be gone, and then its patch has nothing to change.
            all.insert(fmt::format("{}{}", withoutEnding(name, Words::LUA), Words::PATCH));
        }
    }
    std::map<std::string, std::vector<std::string>> texts;  // By folder
    for (const auto& name : all) {
        const auto files = Files::i().find(name);
        for (usize i = 0; i < files.size(); ++i) {
            const auto folder = files[i].label.substr(0, files[i].label.rfind('/'));
            if (auto text = checkFile(files, i, known, !texts.contains(folder)); !text.empty()) {
                texts[folder].push_back(std::move(text));
            }
        }
    }
    for (const auto& list : texts | std::views::values) {
        addProblem(list.size() == 1 ? list[0] : fmt::format("{} (and {} more like this in the same folder)", list[0], list.size() - 1));
    }
}

std::string Mods::checkFile(std::span<const Files::File> files, usize i, const Known& known, bool is_first) const {
    const auto& file = files[i];
    const auto* const mod = modOf(file);
    const auto is_missing = [&](std::string_view id) { return !std::ranges::contains(layers_, fmt::format("{}{}", Words::MODS, id), &Files::Layer::name); };
    if (mod != nullptr && std::ranges::any_of(mod->after, [&](const auto& id) { return is_missing(id) && isMarkedAsNew(file.name, id); })) {
        return {};  // It is for a mod that is not there today.
    }
    if (file.name.ends_with(Words::PATCH)) {
        const auto target = fmt::format("{}{}", withoutEnding(file.name, Words::PATCH), Words::LUA);
        return Files::i().has(target) ? std::string{} : fmt::format("{}: {}", file.label, Files::i().whyMissing(target, file.layer));
    }
    if (mod == nullptr || file.name == Words::COOK_RULES || (!file.name.contains('/') && !file.name.ends_with(Words::LUA))) {
        return {};  // Nobody looks at mod.txt, a picture for the menu or something to read.
    }
    if (file.isMadeByTool() && file.name.starts_with(Words::SHARED)) {
        return {};  // The cooker has made up this name.
    }
    if (const auto owner = ownerOf(file.name); !owner.empty()) {
        return Files::i().has(owner) ? std::string{} : fmt::format("{}: {}", file.label, Files::i().whyMissing(owner));
    }
    if (std::ranges::contains(mod_files_, file.name)) {
        return {};  // The game reads that of every mod.
    }
    return files.size() > 1 ? checkReplacement(files, i, *mod) : checkNewFile(file, *mod, known, is_first);
}

std::string Mods::checkReplacement(std::span<const Files::File> files, usize i, const Mod& mod) const {
    if (i > 0) {
        const auto* const winner = modOf(files[0]);
        const bool is_meant = winner == nullptr || winner == &mod || winner->needs.contains(mod.id) || std::ranges::contains(winner->after, mod.id);
        return is_meant ? std::string{} : fmt::format("{} is not used, because {} lies above it", files[i].label, files[0].label);
    }
    const bool is_for_another_version = !game_version_.empty() && !mod.game.empty() && toVersion(mod.game) != toVersion(game_version_);
    return is_for_another_version && files[i].name.ends_with(Words::LUA)
               ? fmt::format("{} replaces a file and was made for version {} of the game, but this is {}", files[i].label, mod.game, game_version_)
               : std::string{};
}

std::string Mods::checkNewFile(const Files::File& file, const Mod& mod, const Known& known, bool is_first) {
    const auto folder = file.name.substr(0, file.name.find('/'));
    const bool is_marked = isMarkedAsNew(file.name, mod.id);
    const std::string ending{endingOf(file.name)};
    // Windows hides the .txt that its editor adds.
    const auto right = file.name.ends_with(".lua.txt") ? std::string{Words::LUA} : known.endings.contains(ending) ? ending : toLower(ending);
    if (!known.endings.contains(right)) {
        return {};
    }
    if (right != ending) {
        return fmt::format("{}: the ending has to be \"{}\", not \"{}\"", file.label, right, ending);
    }
    if (is_marked && (known.folders.contains(folder) || isMarkedAsNew(folder, mod.id))) {
        return {};
    }
    if (is_marked) {
        const std::vector<std::string> folders{known.folders.begin(), known.folders.end()};
        const auto rest = file.name.substr(folder.size() + 1);  // Maybe somebody has copied the folder "game" of a release.
        const auto match = known.folders.contains(rest.substr(0, rest.find('/'))) ? rest : closestMatch(folder, folders);
        return fmt::format("{}: the game has no folder \"{}\"{}", file.label, folder, match.empty() ? "" : fmt::format(", did you mean \"{}\"?", match));
    }
    if (!is_first) {
        return file.label;  // Nobody sees this text, and looking for a similar name takes long.
    }
    const auto text = fmt::format("{}: {}", file.label, Files::i().whyMissing(file.name, file.layer));
    const usize begin = file.name.rfind('/') + 1;  // 0 without a folder
    return fmt::format("{}{} A new file needs the id of the mod in its name, like {}{}_{}", text, text.ends_with('?') ? "" : ".", file.name.substr(0, begin),
                       mod.id, file.name.substr(begin));
}

void Mods::addProblem(std::string text) {
    if (!std::ranges::contains(problems_, text)) {
        MLE_W("{}", text);
        problems_.push_back(std::move(text));
    }
}

void Mods::setRunning(const std::string& label) {
    if (!label.starts_with(Words::MODS)) {
        return;
    }
    if (CrashHandler::running()) {
        CrashHandler::i().setInfo("Last file of a mod", label);
    }
    const std::scoped_lock lock{marker_mutex_};
    if (marker_file_.is_open()) {
        marker_file_.seekp(0);
        marker_file_ << label << '\n' << std::flush;
    }
}

void Mods::startHasWorked() {
    const std::scoped_lock lock{marker_mutex_};
    if (marker_file_.is_open()) {
        marker_file_.close();
        std::error_code ec;
        std::filesystem::remove(marker_, ec);
    }
}
}  // namespace mle

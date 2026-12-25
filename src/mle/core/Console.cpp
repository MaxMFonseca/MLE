#include "Console.h"

#include <algorithm>

#include "Logger.h"

namespace mle {
namespace detail {
std::optional<bool> parseBool(std::string_view text) {
    const auto v = toLower(text);
    if (matchAny(v, "1", "true", "y", "yes", "on")) {
        return true;
    }
    if (matchAny(v, "0", "false", "n", "no", "off")) {
        return false;
    }
    return std::nullopt;
}
}  // namespace detail

void CVarBase::add() {
    Console::i().add(this);
}

void CVarBase::remove() {
    Console::i().remove(this);
}

ConCmd::ConCmd(std::string name, std::string description, Callback cb) :
    name_(std::move(name)),
    description_(std::move(description)),
    cb_(std::move(cb)) {
    Console::i().add(this);
}

ConCmd::~ConCmd() {
    Console::i().remove(this);
}

ConArgs::ConArgs(std::string_view text) :
    text_(trim(text)) {
    std::string arg;
    bool quoted = false;
    bool any = false;
    for (const char c : text_) {
        if (c == '"') {
            quoted = !quoted;
            any = true;  // "" is an argument too
        } else if (isSpace(c) && !quoted) {
            if (any) {
                args_.push_back(std::move(arg));
                arg.clear();
                any = false;
            }
        } else {
            arg += c;
            any = true;
        }
    }
    if (any) {
        args_.push_back(std::move(arg));
    }
}

void Console::parseArgs(int argc, char** argv) {
    std::scoped_lock lock(mutex_);

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (!arg.starts_with("--") || arg.size() == 2) {
            MLE_W("Command line: '{}' is not used. Names start with --", arg);
            continue;
        }

        std::string name{arg.substr(2)};
        std::optional<std::string> value;
        if (const auto eq = name.find('='); eq != std::string::npos) {
            value = name.substr(eq + 1);
            name.resize(eq);
        } else if (i + 1 < argc && !std::string_view{argv[i + 1]}.starts_with("--")) {
            ++i;
            value = argv[i];
        }
        MLE_I("Command line: {} {}", name, value.value_or(""));
        args_[name] = value;
    }

    for (auto& [name, var] : vars_) {
        if (args_.contains(name)) {
            applyStored(*var);
        }
    }
    for (const auto& [name, _] : cmds_) {
        if (const auto it = args_.find(name); it != args_.end()) {
            queued_.push_back(name + " " + it->second.value_or(""));
            args_.erase(it);
        }
    }
}

Result Console::run(std::string_view line) {
    line = trim(line);
    if (line.empty()) {
        return Result::OK;
    }
    const auto space = std::ranges::find_if(line, isSpace) - line.begin();
    const auto name = line.substr(0, as<usize>(space));
    const auto rest = trim(line.substr(as<usize>(space)));

    if (name == "help") {
        list(rest);
        return Result::OK;
    }

    // Commands and CVars are destroyed on the main thread, which is this one, so they outlive the lock.
    ConCmd* cmd = nullptr;
    CVarBase* var_ref = nullptr;
    {
        std::scoped_lock lock(mutex_);
        if (const auto it = cmds_.find(name); it != cmds_.end()) {
            cmd = it->second;
        } else if (const auto vit = vars_.find(name); vit != vars_.end()) {
            var_ref = vit->second;
        }
    }
    if (cmd != nullptr) {
        cmd->cb_(ConArgs{rest});
        return Result::OK;
    }
    if (var_ref == nullptr) {
        MLE_W("Unknown command: {}. Type 'help' for a list.", name);
        return Result::NOT_FOUND;
    }

    auto& var = *var_ref;
    if (rest.empty()) {
        MLE_I("{} = {} (default: {}). {}", var.name(), var.toString(), var.defaultToString(), var.description());
        return Result::OK;
    }
    if (const auto r = var.setFromString(rest); isError(r)) {
        MLE_W("{} cannot be '{}': {}. {}", var.name(), rest, r, var.description());
        return r;
    }
    MLE_I("{} = {}", var.name(), var.toString());
    return Result::OK;
}

void Console::dispatchChanges() {
    // By name, because a callback may create or destroy CVars.
    std::vector<std::string> changed;
    {
        std::scoped_lock lock(mutex_);
        for (const auto& [name, var] : vars_) {
            if (var->changed_.exchange(false, std::memory_order_acquire) && var->on_change_) {
                changed.push_back(name);
            }
        }
    }

    for (const auto& name : changed) {
        CVarBase* var = nullptr;
        {
            std::scoped_lock lock(mutex_);
            if (const auto it = vars_.find(name); it != vars_.end()) {
                var = it->second;
            }
        }
        if (var != nullptr && var->on_change_) {
            var->on_change_();
        }
    }
}

void Console::runCommandLine() {
    std::vector<std::string> queued;
    {
        std::scoped_lock lock(mutex_);
        queued.swap(queued_);
    }
    for (const auto& line : queued) {
        (void)run(line);
    }
}

void Console::loadSettings(const Path& path) {
    std::scoped_lock lock(mutex_);
    settings_path_ = path;
    settings_.clear();
    settings_in_file_.clear();

    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) {
        MLE_I("Settings: {} does not exist yet, using defaults.", path);
        return;
    }
    const auto text_r = readFileString(path);
    if (!text_r.has_value()) {
        MLE_E("Settings: this run uses the defaults and saves nothing, so that {} is not lost.", path);
        settings_path_.clear();
        return;
    }

    for (const auto& [line, name, value] : parseSettings(text_r.value())) {
        if (name.empty()) {
            MLE_W("Settings: {}:{}: expected 'name = value', got '{}'", path, line, value);
        } else {
            settings_[std::string{name}] = value;
        }
    }
    settings_in_file_ = settings_;

    for (auto& [name, var] : vars_) {
        applyStored(*var);
    }
    MLE_I("Settings: loaded {}", path);
}

Result Console::saveSettings() {
    std::scoped_lock lock(mutex_);
    if (settings_path_.empty()) {
        return Result::DISABLED;
    }

    for (const auto& [_, var] : vars_) {
        storeSetting(*var);
    }

    std::error_code ec;
    if (settings_ == settings_in_file_ && (settings_.empty() || std::filesystem::exists(settings_path_, ec))) {
        return Result::OK;
    }

    std::string text = "# Settings. Changed by the game, or by hand while it is not running.\n";
    for (const auto& [name, value] : settings_) {
        text += fmt::format("{} = {}\n", name, value);
    }
    MLE_TRY(writeFileAtomic(settings_path_, text));
    settings_in_file_ = settings_;
    MLE_I("Settings: saved {}", settings_path_);
    return Result::OK;
}

void Console::reset() {
    std::scoped_lock lock(mutex_);
    settings_.clear();
    settings_in_file_.clear();
    settings_path_.clear();
    args_.clear();
    args_result_.clear();
    queued_.clear();
}

std::vector<std::string> Console::search(std::string_view query) const {
    std::scoped_lock lock(mutex_);
    std::vector<std::string> names;
    names.reserve(vars_.size() + cmds_.size());
    for (const auto& [name, _] : vars_) {
        names.push_back(name);
    }
    for (const auto& [name, _] : cmds_) {
        names.push_back(name);
    }
    std::ranges::sort(names);
    return searchPartialWords(names, query);
}

void Console::add(CVarBase* var) {
    std::scoped_lock lock(mutex_);
    if (cmds_.contains(var->name()) || !vars_.try_emplace(var->name(), var).second) {
        MLE_E("Console: {} exists already, so the new one cannot be reached by name.", var->name());
        return;
    }
    applyStored(*var);
}

void Console::remove(CVarBase* var) {
    std::scoped_lock lock(mutex_);
    if (const auto it = vars_.find(var->name()); it != vars_.end() && it->second == var) {
        // What the player has chosen stays, even if it is the default. The next one with this name may have another default.
        if (const auto stored = settings_.find(var->name()); stored == settings_.end() || stored->second != var->toString()) {
            storeSetting(*var);
        }
        vars_.erase(it);
    }
}

void Console::add(ConCmd* cmd) {
    std::scoped_lock lock(mutex_);
    if (vars_.contains(cmd->name()) || !cmds_.try_emplace(cmd->name(), cmd).second) {
        MLE_E("Console: {} exists already, so the new one cannot be reached by name.", cmd->name());
        return;
    }
    if (const auto it = args_.find(cmd->name()); it != args_.end()) {
        queued_.push_back(cmd->name() + " " + it->second.value_or(""));
        args_.erase(it);
    }
}

void Console::remove(ConCmd* cmd) {
    std::scoped_lock lock(mutex_);
    if (const auto it = cmds_.find(cmd->name()); it != cmds_.end() && it->second == cmd) {
        cmds_.erase(it);
    }
}

void Console::applyStored(CVarBase& var) {
    const auto apply = [&](const std::string& value, const char* source) {
        if (const auto r = var.setFromString(value); isError(r)) {
            MLE_W("{}: {} cannot be '{}': {}. {}", source, var.name(), value, r, var.description());
        }
    };
    if (const auto it = settings_.find(var.name()); it != settings_.end()) {
        apply(it->second, "Settings");
    }
    if (const auto it = args_.find(var.name()); it != args_.end()) {
        apply(it->second.value_or("1"), "Command line");
        args_result_[var.name()] = var.toString();
    }
}

void Console::storeSetting(const CVarBase& var) {
    if (!var.saved()) {
        return;
    }
    const auto value = var.toString();
    if (const auto it = args_result_.find(var.name()); it != args_result_.end() && it->second == value) {
        return;  // Only chosen for this run.
    }
    // Defaults stay out, so a better default in a later version reaches everybody who never chose a value.
    if (value == var.defaultToString()) {
        settings_.erase(var.name());
    } else {
        settings_[var.name()] = value;
    }
}

void Console::list(std::string_view query) const {
    const auto names = search(query);
    std::scoped_lock lock(mutex_);
    for (const auto& name : names) {
        if (const auto var = vars_.find(name); var != vars_.end()) {
            MLE_I("{} = {}. {}", name, var->second->toString(), var->second->description());
        } else if (const auto cmd = cmds_.find(name); cmd != cmds_.end()) {
            MLE_I("{}. {}", name, cmd->second->description());
        }
    }
}
}  // namespace mle

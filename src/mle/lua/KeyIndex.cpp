#include "KeyIndex.h"

#include <spdlog/fmt/fmt.h>

#include <algorithm>
#include <array>
#include <map>
#include <utility>

#include "mle/core/Words.h"
#include "mle/utils/String.h"
#include "mle/utils/Utils.h"

namespace mle::lua {
namespace {
/// Whether this is a key that nobody knows, because it is calculated or because a loop goes over all of them.
bool isAny(std::string_view name) {
    return name.starts_with("[?");
}

constexpr usize MAX_STEPS = 100;  // See entriesOf()

constexpr auto WORDS = std::to_array<std::string_view>(
    {"and", "break", "do", "else", "elseif", "end", "for", "function", "goto", "if", "in", "local", "not", "or", "repeat", "return", "then", "until", "while"});
constexpr auto VALUES = std::to_array<std::string_view>({"nil", "true", "false"});
constexpr auto LONG_SIGNS = std::to_array<std::string_view>({"==", "~=", "<=", ">=", "..", "::"});
constexpr auto OPERATORS = std::to_array<std::string_view>({"+", "-", "*", "/", "%", "^", "..", "==", "~=", "<", ">", "<=", ">=", "and", "or"});

struct Token {
    enum class Type : u8 { NAME, TEXT, VALUE, OTHER };
    Type type = Type::OTHER;  // For signs and for words like local. A VALUE is a number, nil, true, false or ...
    std::string_view text{};  // Without the quotes
    usize line = 0;
};

/// Cuts Lua code into words.
class Lexer final {
  public:
    explicit Lexer(std::string_view source) :
        rest_(source.substr(source.starts_with("\xEF\xBB\xBF") ? 3 : 0)) {}  // Some editors on Windows start a file with this.

    std::vector<Token> run() {
        std::vector<Token> tokens;
        while (!rest_.empty()) {
            if (isSpace(rest_[0])) {
                take(1);
            } else if (rest_.starts_with("--")) {
                takeComment();
            } else {
                const usize line = line_;  // A long text ends in another one.
                tokens.push_back(takeToken());
                tokens.back().line = line;
            }
        }
        return tokens;
    }

  private:
    static bool isDigit(char c) { return c >= '0' && c <= '9'; }
    static bool isNamePart(char c) { return isNameChar(c) || as<u8>(c) >= 0x80; }

    std::string_view take(usize count) {
        const auto ret = rest_.substr(0, count);
        line_ += as<usize>(std::ranges::count(ret, '\n'));
        rest_.remove_prefix(ret.size());
        return ret;
    }

    void takeComment() {
        take(2);
        if (longBracket() != 0) {
            takeLongText();
        } else {
            take(rest_.find('\n'));
        }
    }

    Token takeToken() {
        const char c = rest_[0];
        if (longBracket() != 0) {
            return {.type = Token::Type::TEXT, .text = takeLongText()};
        }
        if (c == '"' || c == '\'') {
            return {.type = Token::Type::TEXT, .text = takeText()};
        }
        if (isDigit(c) || (c == '.' && rest_.size() > 1 && isDigit(rest_[1]))) {
            return {.type = Token::Type::VALUE, .text = takeNumber()};
        }
        if (isNamePart(c)) {
            const auto word = take(as<usize>(std::ranges::find_if_not(rest_, isNamePart) - rest_.begin()));
            const auto type = std::ranges::contains(WORDS, word)    ? Token::Type::OTHER
                              : std::ranges::contains(VALUES, word) ? Token::Type::VALUE
                                                                    : Token::Type::NAME;
            return {.type = type, .text = word};
        }
        if (rest_.starts_with("...")) {
            return {.type = Token::Type::VALUE, .text = take(3)};
        }
        return {.text = take(std::ranges::contains(LONG_SIGNS, rest_.substr(0, 2)) ? 2 : 1)};
    }

    /// 1.5e-3 or 0xFF
    std::string_view takeNumber() {
        usize end = 1;
        while (end < rest_.size() &&
               (isNamePart(rest_[end]) || rest_[end] == '.' || (matchAny(rest_.substr(end, 1), "-", "+") && toLower(rest_.substr(end - 1, 1)) == "e"))) {
            ++end;
        }
        return take(end);
    }

    /// Length of a [[ or [==[ right here, or 0.
    [[nodiscard]] usize longBracket() const {
        if (!rest_.starts_with('[')) {
            return 0;
        }
        const usize end = rest_.find_first_not_of('=', 1);
        return end != std::string_view::npos && rest_[end] == '[' ? end + 1 : 0;
    }

    std::string_view takeLongText() {
        const usize bracket = longBracket();
        std::string closing(bracket, '=');
        closing.front() = closing.back() = ']';
        take(bracket);
        const auto text = take(rest_.find(closing));
        take(bracket);
        return text;
    }

    std::string_view takeText() {
        const char quote = rest_[0];
        take(1);
        usize end = 0;
        while (end < rest_.size() && rest_[end] != quote && rest_[end] != '\n') {
            end += rest_[end] == '\\' ? 2 : 1;
        }
        const auto text = take(end);
        take(1);
        return text;
    }

    std::string_view rest_;
    usize line_ = 1;
};
}  // namespace

/// Goes through a file and writes down what is put into tables. A path is empty when nobody knows where a table belongs, for example inside of a
/// function.
class KeyIndex::Parser final {
  public:
    /// Without an index it only looks for double keys, which is faster.
    Parser(std::string_view source, std::string_view module, KeyIndex* index) :
        tokens_(Lexer{source}.run()),
        module_(module),
        index_(index) {}

    std::vector<DoubleKey> run() {
        while (!done()) {
            statement();
        }
        return std::move(double_keys_);
    }

  private:
    using Type = Token::Type;
    static constexpr usize MAX_DEPTH = 200;  // Lua allows as many

    struct Variable {
        std::string_view name;
        Path path{};
        std::string key{};  // When it is the key in a loop over pairs()
    };

    [[nodiscard]] bool done() const { return i_ >= tokens_.size(); }
    [[nodiscard]] bool isType(Type type, usize ahead = 0) const { return i_ + ahead < tokens_.size() && tokens_[i_ + ahead].type == type; }
    [[nodiscard]] bool is(std::string_view sign, usize ahead = 0) const { return isType(Type::OTHER, ahead) && tokens_[i_ + ahead].text == sign; }
    [[nodiscard]] bool isOperator() const { return isType(Type::OTHER) && std::ranges::contains(OPERATORS, tokens_[i_].text); }
    [[nodiscard]] bool isCall() const { return is("(") || is("{") || is(":") || isType(Type::TEXT); }
    [[nodiscard]] usize line() const { return done() ? 0 : tokens_[i_].line; }
    void next() { ++i_; }

    /// Never the same one again
    [[nodiscard]] std::string anyKey() const { return fmt::format("[?{}]", i_); }

    static void add(Path& path, std::string_view name) {
        if (!path.empty()) {
            path.emplace_back(name);
        }
    }

    void enter(const Path& path, usize line, const Path& source = {}) {
        if (index_ != nullptr && !path.empty() && path != source) {
            const bool is_certain = blocks_.empty() && unclear_ == 0 && std::ranges::none_of(path, isAny);
            index_->entries_.push_back({.path = path, .source = source, .line = line, .is_certain = is_certain});
        }
    }

    void checkIsNew(std::map<std::string, usize>& lines, const std::string& name, usize line) {
        const auto [first, is_new] = lines.emplace(name, line);
        if (!is_new) {
            double_keys_.push_back({.name = name, .line = line, .first_line = first->second});
        }
    }

    /// Reads one, or only a word when that is a part of one.
    void statement() {
        if (is("local") && !is("function", 1)) {
            local();
        } else if (is("function")) {
            next();
            if (isType(Type::NAME)) {
                namedFunction();
            }
            function();
        } else if (is("for")) {
            loop();
        } else if (is("if") || is("do") || is("repeat")) {
            blocks_.push_back(variables_.size());
            next();
        } else if (is("end") || is("until")) {
            closeBlock();
        } else if (is("return")) {
            result();
        } else if (isType(Type::NAME)) {
            assignment();
        } else if (is("{")) {
            table({});
        } else {
            next();
        }
    }

    void closeBlock() {
        if (!blocks_.empty()) {
            variables_.erase(variables_.begin() + as<isize>(blocks_.back()), variables_.end());
            blocks_.pop_back();
        }
        next();
    }

    /// Reads the names behind the word local or for.
    std::vector<Variable> newVariables() {
        std::vector<Variable> variables;
        do {
            next();
            variables.push_back({.name = done() ? "" : tokens_[i_].text});
            next();
        } while (is(","));
        return variables;
    }

    /// local bow = { ... }, and also local a, b = 1, 2
    void local() {
        auto variables = newVariables();
        for (usize i = 0; i < variables.size() && is(i == 0 ? "=" : ","); ++i) {
            next();
            variables[i].path = valueOfVariable();
        }
        std::ranges::move(variables, std::back_inserter(variables_));
    }

    /// Returns the path of its table from now on.
    Path valueOfVariable() {
        if (auto same = tableWithName(); !same.empty()) {
            return same;
        }
        // The number makes it another one than those that the same name has at other times. Nobody asks for the tables in a function.
        const Path path = result_.empty() ? Path{} : Path{fmt::format("variable {}", i_)};
        enter(path, line());
        expression(path);
        return path;
    }

    /// function M.on_hit(...) puts something into M too.
    void namedFunction() {
        const usize at = line();
        auto path = place();
        if (is(":") && isType(Type::NAME, 1)) {
            add(path, tokens_[i_ + 1].text);
        }
        enter(path, at);
    }

    /// From behind the word function to behind its end. Nobody knows whether and when it runs, so it does not know any variables.
    void function() {
        const usize unclear = unclear_;
        auto variables = std::exchange(variables_, {});
        auto result = std::exchange(result_, {});
        auto blocks = std::exchange(blocks_, {0});
        i_ = ++depth_ > MAX_DEPTH ? tokens_.size() : i_;
        while (!done() && !blocks_.empty()) {
            statement();
        }
        --depth_;
        unclear_ = unclear;
        variables_ = std::move(variables);
        result_ = std::move(result);
        blocks_ = std::move(blocks);
    }

    /// for name, bow in pairs(bows) do
    void loop() {
        blocks_.push_back(variables_.size());
        const auto key = anyKey();
        auto variables = newVariables();
        while (!done() && !is("do")) {
            const bool is_pairs = isType(Type::NAME) && matchAny(tokens_[i_].text, "pairs", "ipairs") && is("(", 1);
            i_ += is_pairs ? 2 : 1;
            if (is_pairs) {
                variables[0].key = key;
            }
            if (is_pairs && isType(Type::NAME) && variables.size() > 1) {
                variables[1].path = place();
                add(variables[1].path, key);
            }
        }
        std::ranges::move(variables, std::back_inserter(variables_));
        next();
    }

    void result() {
        next();
        const usize at = line();
        const auto same = tableWithName();
        // A patch may return the table that it has changed.
        if (same.empty() || same != result_) {
            enter(result_, at);
            enter(result_, at, same);
        }
        if (same.empty()) {
            expression(result_);
        }
        unclear_ += blocks_.empty() ? 0 : 1;  // Everything behind this may never run.
    }

    /// Data.weapon.bow = { ... }, or a call
    void assignment() {
        const usize begin = i_;
        const usize at = line();
        const auto variable = findVariable();
        const auto path = place();
        const bool is_variable = i_ == begin + 1;
        if (!is("=")) {
            return;
        }
        next();
        if (is_variable) {
            const auto new_path = valueOfVariable();
            if (variable) {
                variables_[*variable] = {.name = tokens_[begin].text, .path = blocks_.empty() ? new_path : Path{}};  // Behind an if, it may have either.
            }
            return;
        }
        enter(path, at);
        if (is("{") && path.size() == 3 && path[0].empty() && blocks_.empty()) {
            checkIsNew(things_, joinPath(path[1], path[2]), at);
        }
        expression(path);
    }

    /// Reads a value that `path` gets. When it is not a single table, any table in it may end up there: make({ ... }), a and { ... } or { ... }
    void expression(const Path& path) {
        const auto unclear = unclear_;
        operand(path);
        while (isOperator()) {
            next();
            ++unclear_;
            operand(path);
        }
        unclear_ = unclear;
    }

    void operand(const Path& path) {
        i_ = ++depth_ > MAX_DEPTH ? tokens_.size() : i_;
        while (is("-") || is("#") || is("not")) {
            next();
        }
        if (is("{")) {
            table(path);
        } else if (is("function")) {
            next();
            function();
        } else if (isType(Type::NAME) || is("(")) {
            call(path);
        } else if (!done() && !isType(Type::OTHER)) {
            next();
        }
        --depth_;
    }

    /// bow, make({ ... }) or bow:with({ ... }).model
    void call(const Path& path) {
        const usize at = line();
        const auto source = is("(") ? Path{} : place();
        if (!isCall()) {
            if (!source.empty()) {
                enter(path, at, source);
            }
            return;
        }
        ++unclear_;
        while (isCall() || is(".") || is("[")) {
            if (is("(")) {
                next();
                while (!done() && !is(")")) {
                    expression(path);
                    i_ += is(")") ? 0 : 1;
                }
                next();
            } else if (is("{")) {
                table(path);
            } else if (is("[")) {
                index();
            } else {
                i_ += isType(Type::TEXT) ? 1 : 2;
            }
        }
        --unclear_;
    }

    /// From { to behind the matching }
    void table(const Path& path) {
        next();
        const usize number = index_ != nullptr ? index_->tables_.size() : 0;
        if (index_ != nullptr) {
            index_->tables_.emplace_back();  // In front of those that are in it
        }
        std::map<std::string, usize> lines;
        std::vector<usize> positions;  // The lines of what has no name
        while (!done() && !is("}")) {
            const usize at = line();
            std::optional<std::string> name;
            if (isType(Type::NAME) && is("=", 1)) {
                name = tokens_[i_].text;
                i_ += 2;
            } else if (is("[")) {
                name = index();
                i_ += is("=") ? 1 : 0;
            } else {
                positions.push_back(at);
            }
            if (name && !isAny(*name)) {
                checkIsNew(lines, *name, at);
            }
            Path key;
            if (index_ != nullptr && !path.empty()) {
                key = path;
                key.push_back(name ? std::move(*name) : fmt::format("[{}]", positions.size()));
            }
            enter(key, at);
            expression(key);
            while (!done() && !is(",") && !is(";") && !is("}")) {
                next();  // This is no valid Lua.
            }
            i_ += is("}") ? 0 : 1;
        }
        next();
        if (index_ != nullptr) {
            for (usize i = 0; i < positions.size(); ++i) {
                lines.emplace(fmt::format("[{}]", i + 1), positions[i]);
            }
            index_->tables_[number] = std::move(lines);
        }
    }

    /// From [ to behind the matching ]. Returns the key.
    std::string index() {
        next();
        auto ret = anyKey();
        const auto variable = isType(Type::NAME) ? findVariable() : std::nullopt;
        if (is("]", 1) && variable && !variables_[*variable].key.empty()) {
            ret = variables_[*variable].key;
        } else if (is("]", 1) && (isType(Type::TEXT) || isType(Type::VALUE))) {
            ret = isType(Type::TEXT) ? std::string{tokens_[i_].text} : fmt::format("[{}]", tokens_[i_].text);
        }
        expression({});
        while (!done() && !is("]") && !is("}")) {
            next();
        }
        i_ += is("]") ? 1 : 0;
        return ret;
    }

    [[nodiscard]] std::optional<usize> findVariable() const {
        const auto it = std::ranges::find(variables_.rbegin(), variables_.rend(), tokens_[i_].text, &Variable::name);
        return it != variables_.rend() ? std::optional{as<usize>(variables_.rend() - it) - 1} : std::nullopt;
    }

    /// Reads Data.weapon["bow"][1] and returns its path.
    Path place() {
        Path path;
        const usize module = i_ + (is("(", 1) ? 2 : 1);
        if (tokens_[i_].text == "require" && module < tokens_.size() && tokens_[module].type == Type::TEXT) {
            path = tokens_[module].text == module_ ? Path{""} : Path{};  // This is what a patch changes.
            i_ = module + (module - i_);
        } else {
            const auto variable = findVariable();
            path = variable ? variables_[*variable].path : Path{};
            next();
        }
        while (is(".") || is("[")) {
            if (is("[")) {
                add(path, index());
            } else {
                add(path, i_ + 1 < tokens_.size() ? tokens_[i_ + 1].text : anyKey());
                i_ += 2;
            }
        }
        return path;
    }

    /// The path of a value that is nothing but a table with a name. Goes behind it, or nowhere when it is something else.
    Path tableWithName() {
        const usize begin = i_;
        auto path = isType(Type::NAME) ? place() : Path{};
        if (path.empty() || isCall() || isOperator()) {
            i_ = begin;
            return {};
        }
        return path;
    }

    std::vector<Token> tokens_;
    std::string_view module_;
    KeyIndex* index_;
    usize i_ = 0;

    Path result_{""};                                                       // What the file returns
    std::vector<Variable> variables_{{.name = Words::DATA, .path = {""}}};  // The inner ones come last.
    std::vector<usize> blocks_;                                             // How many variables there were in front of each block that is still open
    usize unclear_ = 0;                                                     // More than 0 when nobody knows whether a table ends up where it is written
    usize depth_ = 0;

    std::map<std::string, usize> things_;  // The lines of Data.weapon.bow = { ... }
    std::vector<DoubleKey> double_keys_;
};

KeyIndex::KeyIndex(std::string_view source, std::string_view module) {
    Parser{source, module, this}.run();
}

std::vector<KeyIndex::DoubleKey> KeyIndex::findDoubleKeys(std::string_view source) {
    return Parser{source, {}, nullptr}.run();
}

std::optional<usize> KeyIndex::find(std::string_view path) const {
    auto names = splitPath(path);
    names.insert(names.begin(), "");
    for (; names.size() > 1; names.pop_back()) {
        usize steps = MAX_STEPS;
        std::set<usize> lines;
        for (const usize place : entriesOf(names, steps)) {
            lines.insert(entries_[place].line);
        }
        if (lines.size() == 1 && steps > 0) {
            return *lines.begin();
        }
    }
    // Nobody writes the table Data.weapon itself. It begins with the first thing in there.
    const auto thing =
        std::ranges::find_if(entries_, [&](const Entry& entry) { return entry.path.size() == 3 && entry.path[0].empty() && entry.path[1] == path; });
    return thing != entries_.end() ? std::optional{thing->line} : std::nullopt;
}

std::optional<usize> KeyIndex::placeOf(std::string_view path) const {
    auto names = splitPath(path);
    names.insert(names.begin(), "");
    usize steps = MAX_STEPS;
    const auto places = entriesOf(names, steps);
    return places.empty() ? std::nullopt : std::optional{*places.begin()};
}

std::set<usize> KeyIndex::entriesOf(std::span<const std::string> path, usize& steps) const {
    std::set<usize> ret;
    const auto fits = [](const std::string& name, const std::string& wanted) { return name == wanted || isAny(name); };
    for (usize place = 0; place < entries_.size(); ++place) {
        const auto& entry = entries_[place];
        if (entry.path.size() > path.size() || !std::ranges::equal(entry.path, path.first(entry.path.size()), fits)) {
            continue;
        }
        const auto rest = path.subspan(entry.path.size());
        if (entry.source.empty()) {
            if (entry.is_certain) {
                ret.clear();  // What was there before is gone.
            }
            if (rest.empty()) {
                ret.insert(place);
            }
        } else if (!rest.empty() && steps > 0) {
            --steps;
            auto source = entry.source;
            for (auto& name : source) {
                // Data.weapon[name] = bow: in a loop over pairs(bows), it is the same name on both sides.
                const auto same = isAny(name) ? std::ranges::find(entry.path, name) : entry.path.end();
                name = same != entry.path.end() ? path[as<usize>(same - entry.path.begin())] : name;
            }
            source.insert(source.end(), rest.begin(), rest.end());
            ret.merge(entriesOf(source, steps));
        }
    }
    return ret;
}

std::vector<TextInCode> findTexts(std::string_view source) {
    const auto tokens = Lexer{source}.run();
    const auto is_join = [&](usize i) { return i < tokens.size() && tokens[i].type == Token::Type::OTHER && tokens[i].text == ".."; };
    std::vector<TextInCode> ret;
    for (usize i = 0; i < tokens.size(); ++i) {
        if (tokens[i].type == Token::Type::TEXT) {
            ret.push_back({.text = std::string{tokens[i].text}, .line = tokens[i].line, .is_begin = is_join(i + 1), .is_end = i > 0 && is_join(i - 1)});
        }
    }
    return ret;
}

std::optional<KeyIndex::InTable> KeyIndex::findInTables(const std::string& key, const std::set<std::string>& names, usize first_line, usize last_line) const {
    std::optional<InTable> best;
    for (const auto& lines : tables_) {
        const auto it = lines.find(key);
        if (it == lines.end() || it->second < first_line || it->second > last_line) {
            continue;
        }
        const auto common = std::ranges::count_if(lines, [&](const auto& other) { return names.contains(other.first); });
        const isize fits = (2 * common) - as<isize>(lines.size());  // What only the file has speaks against it.
        if (!best || fits > best->fits) {
            best = {.line = it->second, .fits = fits};
        } else if (fits == best->fits && best->line != it->second) {
            best->other_line = it->second;
        }
    }
    return best;
}

std::vector<std::string> splitPath(std::string_view path) {
    std::vector<std::string> names;
    while (!path.empty()) {
        if (path.starts_with('[')) {
            const bool is_quoted = path.starts_with("[\"");
            const std::string_view end = is_quoted ? "\"]" : "]";
            const usize size = std::min(path.find(end), path.size());
            names.emplace_back(is_quoted ? path.substr(2, size - 2) : path.substr(0, size + 1));
            path.remove_prefix(std::min(size + end.size(), path.size()));
        } else {
            path.remove_prefix(path.starts_with('.') ? 1 : 0);
            names.emplace_back(path.substr(0, path.find_first_of(".[")));
            path.remove_prefix(names.back().size());
        }
    }
    return names;
}

std::string joinPath(std::string_view path, std::string_view name) {
    if (name.starts_with('[')) {
        return fmt::format("{}{}", path, name);
    }
    if (name.empty() || !std::ranges::all_of(name, isNameChar)) {
        return fmt::format("{}[\"{}\"]", path, name);
    }
    return fmt::format("{}{}{}", path, path.empty() ? "" : ".", name);
}
}  // namespace mle::lua

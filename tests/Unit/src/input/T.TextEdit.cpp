#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_init.h>

#include <algorithm>
#include <array>
#include <random>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>

#include "SourceOf.h"
#include "TestUtils.h"
#include "mle/input/TextEdit.h"
#include "mle/utils/String.h"

using input::Event;
using input::EventType;
using input::KeyModFlagBits;
using input::Reaction;
using input::Source;
using input::TextEdit;

namespace {
constexpr std::string_view ACCENT = "\u0301";

/// Characters as people see them, each of several Unicode characters.
constexpr std::array CLUSTERS = {
    "e\u0301",                                     // An accent that is a character of its own.
    "и\u0306",                                     // The same in Cyrillic.
    "a\u0301\u0323\u0302",                         // Three of them.
    "\U0001F44D\U0001F3FD",                        // A thumb with a skin color.
    "\U0001F468\u200D\U0001F469\u200D\U0001F467",  // A family.
    "\u2764\uFE0F",                                // A red heart.
    "\U0001F1EB\U0001F1F7",                        // The flag of France.
    "\u1112\u1161\u11AB",                          // One syllable in Korean, out of three letters.
    "\u0E19\u0E49\u0E33",                          // Thai.
    "a\u200B\u202E",                               // Characters that nobody sees.
};

/// A text with its caret "|" and the other end of the selection "^".
TextEdit makeEdit(std::string_view state, TextEdit::CI ci = {.multi_line = true}) {
    TextEdit edit{std::move(ci)};
    std::string text{state};
    std::erase_if(text, [](char c) { return c == '|' || c == '^'; });
    edit.setText(text);

    const usize caret = state.find('|');
    const usize anchor = std::min(state.find('^'), state.size());
    if (anchor < state.size()) {
        edit.setCaret(anchor - (caret < anchor ? 1 : 0));
    }
    edit.setCaret(caret - (anchor < caret ? 1 : 0), anchor < state.size());
    return edit;
}

std::string show(const TextEdit& edit) {
    std::string text = edit.text();
    if (edit.caret() == edit.anchor()) {
        return text.insert(edit.caret(), "|");
    }
    text.insert(std::max(edit.caret(), edit.anchor()), edit.caret() > edit.anchor() ? "|" : "^");
    return text.insert(std::min(edit.caret(), edit.anchor()), edit.caret() > edit.anchor() ? "^" : "|");
}

/// "ctrl+shift+left"
Event key(std::string_view keys, EventType type = EventType::PRESS) {
    const auto names = split(keys, '+');
    Event event{.type = type, .source = sourceOf(names.back()), .letter = names.back().size() == 1 ? as<char32>(names.back()[0]) : 0};
    for (const auto& [name, mod] : {std::pair{"ctrl", KeyModFlagBits::CTRL}, {"shift", KeyModFlagBits::SHIFT}, {"alt", KeyModFlagBits::ALT}}) {
        event.mods.set(mod, std::ranges::contains(names, name));
    }
    return event;
}

Reaction type(TextEdit& edit, std::string_view text) {
    return edit.handle({.type = EventType::TEXT, .text = std::string{text}});
}

void typeLetters(TextEdit& edit, std::string_view text) {
    for (const char32 c : toUtf32(text)) {
        EXPECT_EQ(type(edit, toUtf8({&c, 1})), Reaction::CHANGED);
    }
}

/// How a text looks after some keys, separated by spaces.
std::string after(std::string_view state, std::string_view keys, TextEdit::CI ci = {.multi_line = true}) {
    TextEdit edit = makeEdit(state, std::move(ci));
    for (const auto k : split(keys, ' ')) {
        edit.handle(key(k));
    }
    return show(edit);
}
}  // namespace

TEST(TextEdit, NeverStopsInsideOfACharacter) {
    for (const std::string c : CLUSTERS) {
        EXPECT_EQ(after("|" + c + "x", "right"), c + "|x");
        EXPECT_EQ(after("x" + c + "|", "left"), "x|" + c);
        EXPECT_EQ(after("x" + c + "|", "backspace"), "x|");
        EXPECT_EQ(after("|" + c + "x", "delete"), "|x");
        TextEdit edit = makeEdit("|" + c);
        for (usize i = 1; i <= c.size(); ++i) {
            edit.setCaret(i);
            EXPECT_EQ(edit.caret(), c.size()) << c << " at " << i;
        }
    }
    // Four letters of flags are two flags.
    EXPECT_EQ(after("\U0001F1EB\U0001F1F7\U0001F1E9\U0001F1EA|", "left"), "\U0001F1EB\U0001F1F7|\U0001F1E9\U0001F1EA");
}

TEST(TextEdit, StaysBetweenCharactersThatAnEditHasJoined) {
    EXPECT_EQ(after(fmt::format("e\n|{}y", ACCENT), "backspace"), fmt::format("e{}|y", ACCENT));
    TextEdit edit = makeEdit(fmt::format("|{}y", ACCENT));
    type(edit, "e");
    EXPECT_EQ(show(edit), fmt::format("e{}|y", ACCENT));
}

TEST(TextEdit, MovesByWords) {
    EXPECT_EQ(after("|one, two", "ctrl+right"), "one|, two");
    EXPECT_EQ(after("one|, two", "ctrl+right"), "one, |two");
    EXPECT_EQ(after("one, |two", "ctrl+right"), "one, two|");
    EXPECT_EQ(after("one, two|", "ctrl+left"), "one, |two");
    EXPECT_EQ(after("one, |two", "ctrl+left"), "one|, two");
    EXPECT_EQ(after("  |one", "ctrl+left"), "|  one");
    EXPECT_EQ(after("при|вет мир", "ctrl+right"), "привет |мир");
    EXPECT_EQ(after(fmt::format("cafe{} bar|", ACCENT), "ctrl+left ctrl+left"), fmt::format("|cafe{} bar", ACCENT));
    EXPECT_EQ(after("one\n|two", "ctrl+left"), "|one\ntwo");
    EXPECT_EQ(after("|snake_case x", "ctrl+delete"), "|x");
    EXPECT_EQ(after("one two |three", "ctrl+backspace"), "one |three");
    EXPECT_EQ(after("I \u2764\uFE0Fyou|", "ctrl+backspace"), "I \u2764\uFE0F|");  // A red heart
    EXPECT_EQ(after("1\uFE0F\u20E3 go|", "ctrl+backspace"), "1\uFE0F\u20E3 |");
    EXPECT_EQ(after("你好，世界。|", "ctrl+left ctrl+left ctrl+left"), "你好|，世界。");
}

TEST(TextEdit, HomeAndEndStayInTheirLine) {
    EXPECT_EQ(after("one\ntw|o\nthree", "home"), "one\n|two\nthree");
    EXPECT_EQ(after("one\ntw|o\nthree", "end"), "one\ntwo|\nthree");
    EXPECT_EQ(after("one\n|\nthree", "home end"), "one\n|\nthree");
    EXPECT_EQ(after("one\ntw|o\nthree", "ctrl+home"), "|one\ntwo\nthree");
    EXPECT_EQ(after("one\ntw|o\nthree", "ctrl+end"), "one\ntwo\nthree|");
}

TEST(TextEdit, UpAndDownKeepTheColumn) {
    EXPECT_EQ(after("abcd|e\nx\nabcde", "down"), "abcde\nx|\nabcde");
    EXPECT_EQ(after("abcd|e\nx\nabcde", "down down"), "abcde\nx\nabcd|e");
    EXPECT_EQ(after("abcd|e\nx\nabcde", "down down up up"), "abcd|e\nx\nabcde");
    EXPECT_EQ(after("abcd|e\nx\nabcde", "down left down"), "abcde\nx\n|abcde");
    // Columns are characters and not bytes.
    EXPECT_EQ(after(fmt::format("пе{}с|на\nabcde", ACCENT), "down"), fmt::format("пе{}сна\nabc|de", ACCENT));
    EXPECT_EQ(after("ab|c", "up"), "|abc");
    EXPECT_EQ(after("ab|c", "down"), "abc|");
    EXPECT_EQ(after("ab\ncd|", "shift+up"), "ab|\ncd^");
}

TEST(TextEdit, ShiftSelects) {
    EXPECT_EQ(after("hel|lo", "shift+left shift+left"), "h|el^lo");
    EXPECT_EQ(after("hel|lo", "shift+home shift+end"), "hel^lo|");
    EXPECT_EQ(after("one |two", "ctrl+shift+left"), "|one ^two");
    EXPECT_EQ(after("hel|lo", "ctrl+a"), "^hello|");
    // Without it the caret goes to that end of the selection.
    EXPECT_EQ(after("h^ell|o", "left"), "h|ello");
    EXPECT_EQ(after("h|ell^o", "right"), "hell|o");
}

TEST(TextEdit, WritingReplacesTheSelection) {
    TextEdit edit = makeEdit("h^ell|o");
    EXPECT_EQ(type(edit, "a"), Reaction::CHANGED);
    EXPECT_EQ(show(edit), "ha|o");
    EXPECT_EQ(after("h^ell|o", "backspace"), "h|o");
    EXPECT_EQ(after("h|ell^o", "delete"), "h|o");
    EXPECT_EQ(after("h^ell|o x", "ctrl+delete"), "h|o x");
    EXPECT_EQ(after("h^ell|o", "enter"), "h\n|o");
}

TEST(TextEdit, SelectsTheWordUnderTheMouse) {
    const auto select = [](std::string_view state) {
        TextEdit edit = makeEdit(state);
        edit.selectWord(edit.caret());
        return show(edit);
    };
    EXPECT_EQ(select("one tw|o three"), "one ^two| three");
    EXPECT_EQ(select("one two| three"), "one ^two| three");  // The right half of the last letter.
    EXPECT_EQ(select("one |two three"), "one ^two| three");
    EXPECT_EQ(select("a  |  b"), "a^    |b");
    EXPECT_EQ(select("(|)"), "^()|");
    EXPECT_EQ(select("|e\u0301te\u0301!"), "^e\u0301te\u0301|!");
    EXPECT_EQ(select("|أهلا، بك"), "^أهلا|، بك");
    EXPECT_EQ(select("|"), "|");
}

TEST(TextEdit, UndoGoesBackWordByWord) {
    TextEdit edit = makeEdit("|");
    typeLetters(edit, "one two  three");
    for (const std::string_view text : {"one two  ", "one ", ""}) {
        EXPECT_EQ(edit.handle(key("ctrl+z")), Reaction::CHANGED);
        EXPECT_EQ(edit.text(), text);
    }
    EXPECT_EQ(edit.handle(key("ctrl+z")), Reaction::USED);
    for (const std::string_view text : {"one ", "one two  ", "one two  three"}) {
        EXPECT_EQ(edit.handle(key("ctrl+y")), Reaction::CHANGED);
        EXPECT_EQ(edit.text(), text);
    }
    EXPECT_EQ(edit.handle(key("ctrl+shift+z")), Reaction::USED);
}

TEST(TextEdit, UndoTakesBackOneWordOfAnInputMethod) {
    TextEdit edit = makeEdit("|");
    for (const std::string_view text : {"你好", "世界", "再见"}) {
        edit.handle({.type = EventType::COMPOSITION, .value = {1.0F, 0.0F}, .text = "x"});
        edit.handle({.type = EventType::COMPOSITION});
        type(edit, text);
    }
    for (const std::string_view text : {"你好世界", "你好", ""}) {
        edit.handle(key("ctrl+z"));
        EXPECT_EQ(edit.text(), text);
    }
}

TEST(TextEdit, MovingTheCaretBeginsANewStep) {
    TextEdit edit = makeEdit("|");
    typeLetters(edit, "ab");
    edit.handle(key("left"));
    edit.handle(key("right"));
    typeLetters(edit, "cd");
    edit.handle(key("ctrl+z"));
    EXPECT_EQ(show(edit), "ab|");
}

TEST(TextEdit, ErasingIsOneStep) {
    EXPECT_EQ(after("one two|", "backspace backspace backspace ctrl+z"), "one two|");
    EXPECT_EQ(after("|one two", "delete delete delete ctrl+z"), "|one two");
    EXPECT_EQ(after("one| two", "backspace backspace delete delete ctrl+z"), "o| two");
}

TEST(TextEdit, UndoBringsBackTheSelection) {
    TextEdit edit = makeEdit("o^ne tw|o");
    typeLetters(edit, "xy");
    EXPECT_EQ(show(edit), "oxy|o");
    edit.handle(key("ctrl+z"));
    EXPECT_EQ(show(edit), "o^ne tw|o");
    edit.handle(key("ctrl+y"));
    EXPECT_EQ(show(edit), "oxy|o");
}

TEST(TextEdit, WritingAfterUndoForgetsWhatWasUndone) {
    TextEdit edit = makeEdit("|");
    typeLetters(edit, "one two");
    edit.handle(key("ctrl+z"));
    typeLetters(edit, "x");
    EXPECT_EQ(edit.handle(key("ctrl+y")), Reaction::USED);
    EXPECT_EQ(edit.text(), "one x");
    edit.setText("new");
    EXPECT_EQ(edit.handle(key("ctrl+z")), Reaction::USED);
    EXPECT_EQ(show(edit), "new|");
}

TEST(TextEdit, ALimitCountsWhatIsLeftOfTheText) {
    TextEdit edit = makeEdit("ab^cde|", {.max_chars = 5});
    EXPECT_TRUE(edit.insert("12345"));
    EXPECT_EQ(show(edit), "ab123|");
    EXPECT_EQ(type(edit, "x"), Reaction::USED);
    EXPECT_EQ(edit.text(), "ab123");
    edit.setText("123456789");
    EXPECT_EQ(edit.text(), "12345");
}

TEST(TextEdit, ALimitNeverCutsACharacter) {
    for (const std::string c : CLUSTERS) {
        const usize chars = toUtf32(c).size();
        TextEdit edit{{.max_chars = chars}};
        EXPECT_TRUE(edit.insert("x" + c));
        EXPECT_EQ(edit.text(), "x") << c;
        edit.setText(c);
        EXPECT_EQ(edit.text(), c);
    }
}

TEST(TextEdit, AFieldCanRefuseCharacters) {
    TextEdit edit = makeEdit("1^2|", {.accepts = [](char32 c) { return c >= '0' && c <= '9'; }});
    EXPECT_EQ(type(edit, "a"), Reaction::USED);
    EXPECT_EQ(show(edit), "1^2|");
    EXPECT_TRUE(edit.insert(" 3 000\n"));
    EXPECT_EQ(show(edit), "13000|");
}

TEST(TextEdit, CleansWhatComesFromOutside) {
    const auto insert = [](std::string_view text, bool multi_line) {
        TextEdit edit{{.multi_line = multi_line}};
        edit.insert(text);
        return edit.text();
    };
    EXPECT_EQ(insert("a\r\nb\rc\nd\u2028e", false), "a b c d e");
    EXPECT_EQ(insert("a\r\nb\rc\nd\u2028e\n\n", true), "a\nb\nc\nd\ne\n\n");
    EXPECT_EQ(insert("\uFEFFa\tb\x01\x7F", true), "a b");
    EXPECT_EQ(insert(std::string_view{"a\0b", 3}, true), "ab");
    EXPECT_EQ(insert("a\xF0\x9F\x98", true), "a\uFFFD");  // Half of an emoji.
    EXPECT_EQ(insert("\x01", true), "");
}

TEST(TextEdit, EnterSubmitsOrBeginsALine) {
    TextEdit line = makeEdit("on|e", {});
    EXPECT_EQ(line.handle(key("enter")), Reaction::SUBMITTED);
    EXPECT_EQ(line.handle(key("enter", EventType::REPEAT)), Reaction::USED);
    EXPECT_EQ(line.handle(key("kp_enter")), Reaction::SUBMITTED);
    EXPECT_EQ(show(line), "on|e");

    TextEdit lines = makeEdit("on|e");
    EXPECT_EQ(lines.handle(key("enter")), Reaction::CHANGED);
    EXPECT_EQ(lines.handle(key("enter", EventType::REPEAT)), Reaction::CHANGED);
    EXPECT_EQ(show(lines), "on\n\n|e");
    EXPECT_EQ(lines.handle(key("ctrl+enter")), Reaction::SUBMITTED);
    EXPECT_EQ(show(lines), "on\n\n|e");
    EXPECT_EQ(lines.handle(key("escape")), Reaction::CANCELLED);
}

TEST(TextEdit, TakesOnlyTheEventsOfAField) {
    TextEdit edit = makeEdit("|abc", {});
    for (const std::string_view keys : {"tab", "f3", "up", "down", "page_up", "ctrl+s", "alt+enter", "alt+x", "print_screen", "kp_5", "application"}) {
        EXPECT_EQ(edit.handle(key(keys)), Reaction::NOTHING) << keys;
    }
    for (const std::string_view keys : {"x", "shift+x", "left", "backspace", "left_shift", "ctrl+alt+e", "ctrl+z"}) {
        EXPECT_EQ(edit.handle(key(keys)), Reaction::USED) << keys;
    }
    // They only change what is typed. grave is an accent on a German keyboard, the last two are on those of Japan and Korea.
    for (const std::string_view keys : {"caps_lock", "num_lock", "grave", "iso_backslash", "international_1", "language_1"}) {
        EXPECT_EQ(edit.handle(key(keys)), Reaction::USED) << keys;
    }
    EXPECT_EQ(edit.handle(key("x", EventType::RELEASE)), Reaction::NOTHING);
    EXPECT_EQ(edit.handle(key("mouse_left")), Reaction::NOTHING);
    EXPECT_EQ(edit.handle(key("pad:a")), Reaction::NOTHING);
    EXPECT_EQ(edit.handle({.type = EventType::AXIS, .source = Source::WHEEL, .value = {1.0F, 0.0F}}), Reaction::NOTHING);
    EXPECT_EQ(edit.handle(key("right")), Reaction::MOVED);
    EXPECT_EQ(show(edit), "a|bc");
}

TEST(TextEdit, TheKeypadMovesTheCaretWithoutNumLock) {
    EXPECT_EQ(after("ab\nc|d", "kp_7"), "ab\n|cd");
    EXPECT_EQ(after("ab\nc|d", "kp_8 kp_4"), "|ab\ncd");
    EXPECT_EQ(after("ab\nc|d", "kp_period"), "ab\nc|");
    TextEdit edit = makeEdit("a|b");
    Event digit = key("kp_7");
    digit.letter = '7';
    EXPECT_EQ(edit.handle(digit), Reaction::USED);  // The text comes on its own.
    EXPECT_EQ(show(edit), "a|b");
}

TEST(TextEdit, ACompositionIsNotInTheText) {
    TextEdit edit = makeEdit("a^b|c");
    const auto compose = [&edit](std::string text, f32 caret) {
        return edit.handle({.type = EventType::COMPOSITION, .value = {caret, 0.0F}, .text = std::move(text)});
    };
    EXPECT_EQ(compose("にほ", 1.0F), Reaction::MOVED);
    EXPECT_EQ(show(edit), "a^b|c");
    EXPECT_EQ(edit.composition(), "にほ");
    EXPECT_EQ(edit.compositionCaret(), std::string_view{"に"}.size());
    EXPECT_EQ(compose("にほん", -1.0F), Reaction::MOVED);
    EXPECT_EQ(edit.compositionCaret(), edit.composition().size());
    EXPECT_EQ(compose("に", 7.0F), Reaction::MOVED);
    EXPECT_EQ(edit.compositionCaret(), edit.composition().size());

    // The keys belong to the input method now.
    for (const std::string_view keys : {"left", "backspace", "enter", "escape", "ctrl+z"}) {
        EXPECT_EQ(edit.handle(key(keys)), Reaction::USED) << keys;
    }
    EXPECT_EQ(show(edit), "a^b|c");

    EXPECT_EQ(type(edit, "日本"), Reaction::CHANGED);
    EXPECT_EQ(edit.composition(), "");
    EXPECT_EQ(show(edit), "a日本|c");
    EXPECT_EQ(compose("", 0.0F), Reaction::USED);

    compose("x", 1.0F);
    EXPECT_EQ(compose("", 0.0F), Reaction::MOVED);
    EXPECT_EQ(edit.handle(key("left")), Reaction::MOVED);
    EXPECT_EQ(show(edit), "a日|本c");
}

TEST(TextEdit, ACompositionShowsWhatIsChangingInIt) {
    TextEdit edit = makeEdit("|");
    edit.handle({.type = EventType::COMPOSITION, .value = {1.0F, 2.0F}, .text = "橋は灘"});
    EXPECT_EQ(edit.compositionCaret(), std::string_view{"橋"}.size());
    EXPECT_EQ(edit.compositionMark(), std::string_view{"橋は灘"}.size());
    edit.handle({.type = EventType::COMPOSITION, .value = {1.0F, 0.0F}, .text = "橋"});
    EXPECT_EQ(edit.compositionMark(), edit.compositionCaret());
}

TEST(TextEdit, AHalfWordStaysInTheFieldThatIsLeft) {
    TextEdit edit = makeEdit("한|");
    EXPECT_FALSE(edit.keepComposition());
    edit.handle({.type = EventType::COMPOSITION, .value = {1.0F, 0.0F}, .text = "ㄷ"});
    EXPECT_TRUE(edit.keepComposition());
    EXPECT_EQ(show(edit), "한ㄷ|");
    EXPECT_EQ(edit.composition(), "");
}

TEST(TextEdit, ARefusedCompositionDisappears) {
    TextEdit edit = makeEdit("ab|", {.max_chars = 2});
    edit.handle({.type = EventType::COMPOSITION, .text = "に"});
    EXPECT_EQ(type(edit, "日"), Reaction::MOVED);
    EXPECT_EQ(edit.composition(), "");
    EXPECT_EQ(edit.text(), "ab");
}

TEST(TextEdit, NothingIsLeftOfACompositionThatIsOver) {
    TextEdit edit;
    const auto compose = [&edit] { edit.handle({.type = EventType::COMPOSITION, .value = {-1.0F, 0.0F}, .text = "にほ"}); };
    compose();
    edit.handle({.type = EventType::TEXT, .text = "日本"});
    EXPECT_EQ(edit.compositionCaret(), 0U);
    compose();
    edit.keepComposition();
    EXPECT_EQ(edit.compositionCaret(), 0U);
    compose();
    edit.setText("");
    EXPECT_EQ(edit.compositionCaret(), 0U);
    EXPECT_EQ(edit.compositionMark(), 0U);
}

TEST(TextEdit, ItsOwnTextCanBeSetAgain) {
    TextEdit edit;
    edit.setText("hello");
    edit.setText(edit.text());
    EXPECT_EQ(edit.text(), "hello");
}

TEST(TextEdit, UsesTheClipboardOfTheSystem) {
    TextEdit edit = makeEdit("o^n|e");
    EXPECT_EQ(edit.handle(key("ctrl+v")), Reaction::USED);  // There is none without a window.
    EXPECT_EQ(show(edit), "o^n|e");

    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
    ASSERT_TRUE(SDL_Init(SDL_INIT_VIDEO)) << SDL_GetError();
    EXPECT_EQ(edit.handle(key("ctrl+c")), Reaction::USED);
    TextEdit other = makeEdit("|");
    EXPECT_EQ(other.handle(key("ctrl+c")), Reaction::USED);  // Nothing is selected, so the clipboard stays.
    EXPECT_EQ(other.handle(key("ctrl+x")), Reaction::USED);
    EXPECT_EQ(other.handle(key("ctrl+v")), Reaction::CHANGED);
    EXPECT_EQ(show(other), "n|");

    EXPECT_EQ(other.handle(key("shift+left")), Reaction::MOVED);
    EXPECT_EQ(other.handle(key("ctrl+x")), Reaction::CHANGED);
    EXPECT_EQ(show(other), "|");
    EXPECT_EQ(other.handle(key("ctrl+z")), Reaction::CHANGED);
    EXPECT_EQ(show(other), "|n^");
    SDL_Quit();
}

namespace {
/// Whether a position cuts one of the characters of the test below, or the text is broken. This knows only them, but it is simple.
bool cutsCharacter(std::string_view text, usize position) {
    const std::u32string before = toUtf32(text.substr(0, position));
    const std::u32string from = toUtf32(text.substr(position));
    if (toUtf8(before) + toUtf8(from) != text) {
        return true;
    }
    if (before.empty() || from.empty() || before.back() == U'\n') {
        return false;
    }
    const auto is_flag_letter = [](char32 c) { return c >= U'\U0001F1E6' && c <= U'\U0001F1FF'; };
    const auto flag_letters = std::ranges::distance(before | std::views::reverse | std::views::take_while(is_flag_letter));
    return from[0] == U'\u0301' || from[0] == U'\u200D' || from[0] == U'\U0001F3FD' || (before.back() == U'\u200D' && from[0] >= U'\U0001F400') ||
           (is_flag_letter(from[0]) && flag_letters % 2 == 1);
}
}  // namespace

TEST(TextEdit, RandomEditingKeepsTheTextValidAndCanBeUndone) {
    constexpr std::array PIECES = {"a",          "Z",       "ж",       "é",      " ",          "  ",         "\n",         ",",
                                   "_",          "漢",      "\u0301",  "\u200D", "\U0001F468", "\U0001F44D", "\U0001F3FD", "\U0001F1EB",
                                   "\U0001F1F7", "e\u0301", "one two", "\r\n",   "\xF0\x9F",   "\xFF"};
    const std::array keys = {key("left"),   key("right"), key("up"), key("down"), key("home"), key("end"), key("backspace"),
                             key("delete"), key("enter"), key("a"),  key("z"),    key("z"),    key("y")};
    const Event undo = key("ctrl+z");
    const Event redo = key("ctrl+y");
    std::mt19937 rng{42};  // NOLINT(bugprone-random-generator-seed) A mistake has to come again.
    const auto random = [&rng](usize n) { return rng() % n; };

    for (int round = 0; round < 500; ++round) {
        TextEdit edit{{.multi_line = random(3) != 0, .max_chars = random(2) == 0 ? 40U : 100'000U}};
        std::string first;
        for (usize n = random(20); n > 0; --n) {
            first += PIECES.at(random(PIECES.size()));
        }
        edit.setText(first);
        first = edit.text();

        for (int i = 0; i < 200; ++i) {
            const usize what = random(20);
            const std::string before = edit.text();
            if (what < 8) {
                type(edit, PIECES.at(random(PIECES.size())));
            } else if (what < 17) {
                Event event = keys.at(random(keys.size()));
                event.mods.set(KeyModFlagBits::CTRL, event.letter != 0 || random(4) == 0);
                event.mods.set(KeyModFlagBits::SHIFT, random(3) == 0);
                const Reaction reaction = edit.handle(event);
                ASSERT_TRUE(reaction == Reaction::CHANGED || edit.text() == before) << input::name(event.source);
            } else if (what == 17) {
                edit.setCaret(random(edit.text().size() + 3), random(2) == 0);
            } else if (what == 18) {
                edit.selectWord(random(edit.text().size() + 3));
            } else {
                edit.insert(std::string{edit.selectedText()} + PIECES.at(random(PIECES.size())));
            }
            ASSERT_FALSE(cutsCharacter(edit.text(), edit.caret())) << show(edit);
            ASSERT_FALSE(edit.anchor() != edit.caret() && cutsCharacter(edit.text(), edit.anchor())) << show(edit);
        }

        const std::string last = edit.text();
        int steps = 0;
        while (edit.handle(undo) == Reaction::CHANGED) {
            ++steps;
        }
        ASSERT_EQ(edit.text(), first);
        while (edit.handle(redo) == Reaction::CHANGED) {
            --steps;
        }
        // The last operations can have been undone themselves.
        ASSERT_LE(steps, 0);
        while (steps++ < 0) {
            edit.handle(undo);
        }
        ASSERT_EQ(edit.text(), last);
    }
}

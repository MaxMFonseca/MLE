#include <fstream>
#include <limits>
#include <memory>
#include <optional>
#include <thread>
#include <vector>

#include "TestUtils.h"
#include "mle/core/CVar.h"
#include "mle/core/ConCmd.h"
#include "mle/core/Console.h"
#include "mle/core/Logger.h"

namespace mle {
enum class TestQuality : u8 { LOW, HIGH, VERY_HIGH };
}

namespace {
class ConsoleTest : public ::testing::Test {
  protected:
    void SetUp() override { Console::i().reset(); }
    void TearDown() override { Console::i().reset(); }

    static void parseArgs(std::vector<std::string> args) {
        args.insert(args.begin(), "program");
        std::vector<char*> argv;
        argv.reserve(args.size());
        for (auto& arg : args) {
            argv.push_back(arg.data());
        }
        Console::i().parseArgs(as<int>(argv.size()), argv.data());
    }

    static void write(const Path& path, std::string_view text) { std::ofstream{path, std::ios::binary} << text; }
};

using CVarTest = ConsoleTest;
using SettingsTest = ConsoleTest;
using CommandLineTest = ConsoleTest;
}  // namespace

TEST_F(CVarTest, RefusesValuesOutsideItsLimits) {
    CVar<int> v{"test.v", 5, "", {.min = 1, .max = 10}};
    EXPECT_EQ(v.set(1), Result::OK);
    EXPECT_EQ(v.set(10), Result::OK);
    EXPECT_EQ(v.set(0), Result::OUT_OF_RANGE);
    EXPECT_EQ(v.set(11), Result::OUT_OF_RANGE);
    EXPECT_EQ(v.get(), 10);
}

TEST_F(CVarTest, RefusesNumbersThatAreNone) {
    CVar<f32> v{"test.v", 1.0F, ""};
    EXPECT_EQ(v.set(std::numeric_limits<f32>::quiet_NaN()), Result::OUT_OF_RANGE);
    EXPECT_EQ(v.setFromString("inf"), Result::OUT_OF_RANGE);
    EXPECT_EQ(v.setFromString("nan"), Result::OUT_OF_RANGE);
    EXPECT_EQ(v.get(), 1.0F);
}

TEST_F(CVarTest, ReadsText) {
    CVar<bool> flag{"test.flag", false, ""};
    for (const auto* text : {"1", "true", "ON", "Yes", "y"}) {
        ASSERT_EQ(flag.set(false), Result::OK);
        EXPECT_EQ(flag.setFromString(text), Result::OK) << text;
        EXPECT_TRUE(flag.get()) << text;
    }
    for (const auto* text : {"0", "false", "OFF", "No", "n"}) {
        ASSERT_EQ(flag.set(true), Result::OK);
        EXPECT_EQ(flag.setFromString(text), Result::OK) << text;
        EXPECT_FALSE(flag.get()) << text;
    }
    EXPECT_EQ(flag.setFromString("2"), Result::PARSE_ERROR);
    EXPECT_EQ(flag.setFromString(""), Result::PARSE_ERROR);

    CVar<u8> small{"test.small", 0, ""};
    EXPECT_EQ(small.setFromString("255"), Result::OK);
    EXPECT_EQ(small.setFromString("256"), Result::OUT_OF_RANGE);
    EXPECT_EQ(small.setFromString("-1"), Result::PARSE_ERROR);
    EXPECT_EQ(small.setFromString("12x"), Result::PARSE_ERROR);
    EXPECT_EQ(small.setFromString(""), Result::PARSE_ERROR);
    EXPECT_EQ(small.get(), 255);

    CVar<std::string> name{"test.name", "Max", ""};
    EXPECT_EQ(name.setFromString("two words"), Result::OK);
    EXPECT_EQ(name.get(), "two words");
}

TEST_F(CVarTest, RefusesToSaveSeveralLines) {
    CVar<std::string> v{"test.v", "", "", {.saved = true}};
    EXPECT_EQ(v.set("Bob\nsound.volume = 0"), Result::INVALID_ARGUMENT);
    EXPECT_EQ(v.get(), "");
}

TEST_F(CVarTest, KnowsTheNamesOfEnums) {
    CVar<TestQuality> v{"test.quality", TestQuality::LOW, ""};
    EXPECT_EQ(v.setFromString("very_high"), Result::OK);
    EXPECT_EQ(v.get(), TestQuality::VERY_HIGH);
    EXPECT_EQ(v.toString(), "very_high");
    EXPECT_EQ(v.setFromString("HIGH"), Result::OK);
    EXPECT_EQ(v.get(), TestQuality::HIGH);
    EXPECT_EQ(v.setFromString("ultra"), Result::PARSE_ERROR);
    EXPECT_EQ(v.setFromString("1"), Result::PARSE_ERROR);
    EXPECT_EQ(v.get(), TestQuality::HIGH);
}

TEST_F(CVarTest, GoesBackToItsDefault) {
    CVar<int> v{"test.v", 5, ""};
    ASSERT_EQ(v.set(7), Result::OK);
    v.reset();
    EXPECT_EQ(v.get(), 5);
}

TEST_F(CVarTest, AnotherDefaultCountsUntilSomebodyChooses) {
    CVar<int> v{"test.v", 5, ""};
    v.setDefault(6);
    EXPECT_EQ(v.get(), 6);
    ASSERT_EQ(v.set(5), Result::OK);
    v.setDefault(7);
    EXPECT_EQ(v.get(), 5);
    EXPECT_EQ(v.defaultToString(), "7");
    v.reset();
    v.setDefault(8);
    EXPECT_EQ(v.get(), 8);
}

TEST_F(CVarTest, TellsWhatAPageOfSettingsNeeds) {
    const CVar<bool> flag{"test.flag", false, ""};
    EXPECT_EQ(flag.info().type, CVarInfo::Type::BOOL);
    EXPECT_FALSE(flag.info().step.has_value());

    const CVar<f32> volume{"test.volume", 1.0F, "", {.min = 0.1F, .max = 2.0F, .step = 0.25F}};
    EXPECT_EQ(volume.info().type, CVarInfo::Type::NUMBER);
    EXPECT_EQ(volume.info().min, 0.1);
    EXPECT_EQ(volume.info().max, 2.0);
    EXPECT_EQ(volume.info().step, 0.25);
    const CVar<u32> fps{"test.fps", 60, "", {.max = 1000}};
    EXPECT_FALSE(fps.info().min.has_value());
    EXPECT_EQ(fps.info().step, 1.0);

    using Names = std::vector<std::string>;
    const CVar<TestQuality> quality{"test.quality", TestQuality::LOW, ""};
    EXPECT_EQ(quality.info().type, CVarInfo::Type::ENUM);
    EXPECT_EQ(quality.info().choices, (Names{"low", "high", "very_high"}));

    CVar<std::string> language{"test.language", "en", "", {.choices = {"en"}}};
    EXPECT_EQ(language.info().type, CVarInfo::Type::TEXT);
    EXPECT_EQ(language.info().choices, Names{"en"});
    language.setChoices({"de", "en"});
    EXPECT_EQ(language.info().choices, (Names{"de", "en"}));
    const CVar<std::string> named{"test.named", "en", "", {.choices = {"en"}, .named = true}};
    EXPECT_EQ(named.info().type, CVarInfo::Type::ENUM);
}

TEST_F(CVarTest, OnePlaceHearsOfEveryChange) {
    CVar<int> a{"test.a", 1, ""};
    CVar<int> b{"test.b", 1, ""};
    std::vector<std::string> heard;
    b.onChange([&] { heard.emplace_back("own"); });
    Console::i().onAnyChange([&](const std::string& name) { heard.push_back(name); });
    ASSERT_EQ(b.set(2), Result::OK);
    ASSERT_EQ(b.set(3), Result::OK);
    a.reset();
    Console::i().dispatchChanges();
    EXPECT_EQ(heard, (std::vector<std::string>{"test.a", "own", "test.b"}));
    Console::i().dispatchChanges();
    EXPECT_EQ(heard.size(), 3U);
    Console::i().onAnyChange({});
    ASSERT_EQ(a.set(5), Result::OK);
    Console::i().dispatchChanges();
    EXPECT_EQ(heard.size(), 3U);
}

TEST_F(CVarTest, WritesNumbersSoTheyReadBackTheSame) {
    CVar<f32> v{"test.v", 0.0F, ""};
    for (const f32 value : {0.1F, 1.0F / 3.0F, 1e-20F, 16'777'216.0F, -2.5F}) {
        ASSERT_EQ(v.set(value), Result::OK);
        const auto text = v.toString();
        ASSERT_EQ(v.set(0.0F), Result::OK);
        ASSERT_EQ(v.setFromString(text), Result::OK) << text;
        EXPECT_EQ(v.get(), value) << text;
    }
}

TEST_F(CVarTest, TextCanChangeWhileAnotherThreadReadsIt) {
    CVar<std::string> v{"test.v", std::string(100, 'a'), ""};
    const std::jthread writer{[&] {
        for (int i = 0; i < 1000; ++i) {
            EXPECT_EQ(v.set(std::string(100, i % 2 == 0 ? 'b' : 'a')), Result::OK);
        }
    }};
    for (int i = 0; i < 1000; ++i) {
        const auto text = v.get();
        ASSERT_EQ(text, std::string(100, text.at(0)));
    }
}

TEST_F(CVarTest, CallsBackOnceAndOnlyFromTheMainThread) {
    CVar<int> v{"test.v", 0, ""};
    std::vector<int> seen;
    v.onChange([&] { seen.push_back(v.get()); });

    Console::i().dispatchChanges();
    EXPECT_TRUE(seen.empty());

    std::jthread{[&] {
        for (int i = 1; i <= 3; ++i) {
            EXPECT_EQ(v.set(i), Result::OK);
        }
    }}.join();
    EXPECT_TRUE(seen.empty());

    Console::i().dispatchChanges();
    Console::i().dispatchChanges();
    EXPECT_EQ(seen, std::vector<int>{3});
}

TEST_F(CVarTest, CallbackMayDestroyAndCreateOthers) {
    CVar<int> a{"test.a", 0, ""};
    auto b = std::make_unique<CVar<int>>("test.b", 0, "");
    std::unique_ptr<CVar<int>> c;
    bool b_called = false;
    a.onChange([&] {
        b.reset();
        c = std::make_unique<CVar<int>>("test.c", 0, "");
    });
    b->onChange([&] { b_called = true; });

    ASSERT_EQ(a.set(1), Result::OK);
    ASSERT_EQ(b->set(1), Result::OK);
    Console::i().dispatchChanges();
    EXPECT_FALSE(b_called);
    EXPECT_EQ(Console::i().run("test.b 1"), Result::NOT_FOUND);
    EXPECT_EQ(Console::i().run("test.c 1"), Result::OK);
}

TEST_F(ConsoleTest, RunChangesCVars) {
    CVar<int> v{"test.v", 5, "", {.max = 10}};
    EXPECT_EQ(Console::i().run("test.v 7"), Result::OK);
    EXPECT_EQ(v.get(), 7);
    EXPECT_EQ(Console::i().run("  test.v   8  "), Result::OK);
    EXPECT_EQ(v.get(), 8);
    EXPECT_EQ(Console::i().run("test.v"), Result::OK);  // Prints it
    EXPECT_EQ(v.get(), 8);
    EXPECT_EQ(Console::i().run("test.v 11"), Result::OUT_OF_RANGE);
    EXPECT_EQ(Console::i().run("test.v x"), Result::PARSE_ERROR);
    EXPECT_EQ(v.get(), 8);
    EXPECT_EQ(Console::i().run("test.other 1"), Result::NOT_FOUND);
    EXPECT_EQ(Console::i().run(""), Result::OK);
    EXPECT_EQ(Console::i().run("help"), Result::OK);
}

TEST_F(ConsoleTest, RunGivesCommandsTheirArguments) {
    std::vector<std::string> got;
    std::string text;
    const ConCmd cmd{"test.say", "", [&](const ConArgs& args) {
                         got.clear();
                         for (usize i = 0; i < args.size(); ++i) {
                             got.emplace_back(args.str(i));
                         }
                         text = args.text();
                     }};
    EXPECT_EQ(Console::i().run("test.say one \"two words\" \"\"  3"), Result::OK);
    EXPECT_EQ(got, (std::vector<std::string>{"one", "two words", "", "3"}));
    EXPECT_EQ(text, "one \"two words\" \"\"  3");
    EXPECT_EQ(Console::i().run("test.say"), Result::OK);
    EXPECT_TRUE(got.empty());
}

TEST_F(ConsoleTest, ArgumentsBecomeNumbers) {
    const ConArgs args{"1.5 x"};
    EXPECT_EQ(args.get<f32>(0), 1.5F);
    EXPECT_EQ(args.get<f32>(1).error(), Result::INVALID_ARGUMENT);
    EXPECT_EQ(args.get<f32>(2).error(), Result::NOT_FOUND);
    EXPECT_EQ(args.str(2), "");
}

TEST_F(ConsoleTest, CommandMayDestroyItself) {
    std::unique_ptr<ConCmd> cmd;
    int calls = 0;
    cmd = std::make_unique<ConCmd>("test.once", "", [&](const ConArgs&) {
        ++calls;
        cmd.reset();
    });
    EXPECT_EQ(Console::i().run("test.once"), Result::OK);
    EXPECT_EQ(Console::i().run("test.once"), Result::NOT_FOUND);
    EXPECT_EQ(calls, 1);
}

TEST_F(ConsoleTest, FirstOneKeepsAName) {
    CVar<int> first{"test.v", 1, ""};
    int calls = 0;
    const ConCmd first_cmd{"test.cmd", "", [&](const ConArgs&) { ++calls; }};
    {
        const CVar<int> second{"test.v", 2, ""};
        const CVar<int> third{"test.cmd", 3, ""};
        const ConCmd cmd{"test.v", "", [](const ConArgs&) { FAIL(); }};
        const ConCmd other_cmd{"test.cmd", "", [](const ConArgs&) { FAIL(); }};
        EXPECT_EQ(Console::i().run("test.v 5"), Result::OK);
        EXPECT_EQ(first.get(), 5);
        EXPECT_EQ(second.get(), 2);
        EXPECT_EQ(Console::i().search("test"), (std::vector<std::string>{"test.cmd", "test.v"}));
    }
    EXPECT_EQ(Console::i().run("test.v 6"), Result::OK);  // The others did not take the names along
    EXPECT_EQ(first.get(), 6);
    EXPECT_EQ(Console::i().run("test.cmd"), Result::OK);
    EXPECT_EQ(calls, 1);
}

TEST_F(ConsoleTest, SearchFindsPartsOfNames) {
    const CVar<int> a{"test.show", 1, ""};
    const CVar<int> b{"test.sun", 1, ""};
    const ConCmd c{"test.shadow_size", "", [](const ConArgs&) {}};
    EXPECT_EQ(Console::i().search("test.sh"), (std::vector<std::string>{"test.shadow_size", "test.show"}));
}

TEST_F(ConsoleTest, HelpListsWhatMatches) {
    const TempDir dir;
    const ServiceScope<Logger> logger{dir.path()};
    const CVar<int> v{"test.speed", 5, "How fast"};
    const ConCmd cmd{"test.stop", "Ends it", [](const ConArgs&) {}};
    const CVar<int> other{"window.speed", 5, "Not asked for"};
    EXPECT_EQ(Console::i().run("help test.s"), Result::OK);
    const auto lines = Logger::i().recentLines(2);
    ASSERT_EQ(lines.size(), 2U);
    EXPECT_NE(lines[0].find("test.speed = 5. How fast"), std::string::npos);
    EXPECT_NE(lines[1].find("test.stop. Ends it"), std::string::npos);
}

TEST_F(CommandLineTest, SetsCVarsThatExistAndThoseThatComeLater) {
    CVar<int> early{"test.early", 1, ""};
    CVar<bool> flag{"test.flag", false, ""};
    parseArgs({"--test.early", "-2", "--test.flag", "--test.late=two words", "ignored", "--"});
    EXPECT_EQ(early.get(), -2);
    EXPECT_TRUE(flag.get());

    const CVar<std::string> late{"test.late", "", ""};
    EXPECT_EQ(late.get(), "two words");
}

TEST_F(CommandLineTest, RunsCommandsOnce) {
    std::vector<std::string> ran;
    std::optional<ConCmd> early;
    std::optional<ConCmd> late;
    const auto make_early = [&] { early.emplace("test.early", "", [&](const ConArgs& args) { ran.push_back("early " + args.text()); }); };
    const auto make_late = [&] { late.emplace("test.late", "", [&](const ConArgs& args) { ran.push_back("late " + args.text()); }); };
    make_early();
    parseArgs({"--test.early", "1", "--test.late", "2"});
    make_late();
    EXPECT_TRUE(ran.empty());

    Console::i().dispatchChanges();
    EXPECT_TRUE(ran.empty());
    Console::i().runCommandLine();
    make_early();  // Another level, with the same commands
    make_late();
    Console::i().runCommandLine();
    EXPECT_EQ(ran, (std::vector<std::string>{"early 1", "late 2"}));
}

/// --files is the command files, and not "files 1".
TEST_F(CommandLineTest, ACommandWithoutAValueGetsNone) {
    std::vector<std::string> ran;
    const ConCmd early{"test.early", "", [&](const ConArgs& args) { ran.push_back(fmt::format("{} \"{}\"", args.size(), args.text())); }};
    parseArgs({"--test.early", "--test.late"});
    const ConCmd late{"test.late", "", [&](const ConArgs& args) { ran.push_back(fmt::format("{} \"{}\"", args.size(), args.text())); }};
    Console::i().runCommandLine();
    EXPECT_EQ(ran, (std::vector<std::string>{"0 \"\"", "0 \"\""}));
}

TEST_F(CommandLineTest, IgnoresValuesThatAreNotAllowed) {
    const CVar<int> v{"test.v", 5, "", {.max = 10}};
    parseArgs({"--test.v", "11"});
    EXPECT_EQ(v.get(), 5);
}

TEST_F(SettingsTest, ComeBack) {
    const TempDir dir;
    const auto path = dir / "settings.cfg";
    {
        CVar<int> number{"test.number", 1, "", {.saved = true}};
        CVar<std::string> text{"test.text", "", "", {.saved = true}};
        CVar<TestQuality> quality{"test.quality", TestQuality::LOW, "", {.saved = true}};
        CVar<int> not_saved{"test.not_saved", 1, ""};
        Console::i().loadSettings(path);
        ASSERT_EQ(number.set(2), Result::OK);
        ASSERT_EQ(text.set("a = b # c"), Result::OK);
        ASSERT_EQ(quality.set(TestQuality::HIGH), Result::OK);
        ASSERT_EQ(not_saved.set(2), Result::OK);
        ASSERT_EQ(Console::i().saveSettings(), Result::OK);
    }
    Console::i().reset();

    const CVar<int> number{"test.number", 1, "", {.saved = true}};
    const CVar<std::string> text{"test.text", "", "", {.saved = true}};
    const CVar<TestQuality> quality{"test.quality", TestQuality::LOW, "", {.saved = true}};
    const CVar<int> not_saved{"test.not_saved", 1, ""};
    EXPECT_EQ(number.get(), 1);
    Console::i().loadSettings(path);
    EXPECT_EQ(number.get(), 2);
    EXPECT_EQ(text.get(), "a = b # c");
    EXPECT_EQ(quality.get(), TestQuality::HIGH);
    EXPECT_EQ(not_saved.get(), 1);
}

TEST_F(SettingsTest, ReachCVarsThatComeLaterAndKeepThoseThatAreGone) {
    const TempDir dir;
    const auto path = dir / "settings.cfg";
    write(path, "test.gone = 3\ntest.unknown = keep me\n");
    Console::i().loadSettings(path);
    {
        CVar<int> gone{"test.gone", 1, "", {.saved = true}};
        EXPECT_EQ(gone.get(), 3);
        ASSERT_EQ(gone.set(4), Result::OK);
    }
    ASSERT_EQ(Console::i().saveSettings(), Result::OK);
    const auto text = readFileString(path);
    ASSERT_TRUE(text.has_value());
    EXPECT_NE(text->find("test.gone = 4\n"), std::string::npos);
    EXPECT_NE(text->find("test.unknown = keep me\n"), std::string::npos);
}

TEST_F(SettingsTest, LeaveDefaultsOut) {
    const TempDir dir;
    const auto path = dir / "settings.cfg";
    write(path, "test.v = 3\n");
    CVar<int> v{"test.v", 1, "", {.saved = true}};
    Console::i().loadSettings(path);
    ASSERT_EQ(v.set(1), Result::OK);
    ASSERT_EQ(Console::i().saveSettings(), Result::OK);
    EXPECT_EQ(readFileString(path)->find("test.v"), std::string::npos);
}

TEST_F(SettingsTest, LeaveTheFileAloneWhenNothingChanged) {
    const TempDir dir;
    const auto path = dir / "settings.cfg";
    write(path, "# My own comment\ntest.v = 3\n");
    CVar<int> v{"test.v", 1, "", {.saved = true}};
    Console::i().loadSettings(path);
    ASSERT_EQ(Console::i().saveSettings(), Result::OK);
    EXPECT_NE(readFileString(path)->find("# My own comment"), std::string::npos);

    ASSERT_EQ(v.set(4), Result::OK);
    ASSERT_EQ(Console::i().saveSettings(), Result::OK);
    write(path, "test.v = 5\n");
    ASSERT_EQ(Console::i().saveSettings(), Result::OK);
    EXPECT_EQ(readFileString(path), "test.v = 5\n") << "saved twice";

    std::filesystem::remove(path);
    ASSERT_EQ(Console::i().saveSettings(), Result::OK);
    EXPECT_NE(readFileString(path)->find("test.v = 4\n"), std::string::npos);
}

TEST_F(SettingsTest, BelongToTheFileThatWasLoadedLast) {
    const TempDir dir;
    write(dir / "old.cfg", "test.old = 3\n");
    write(dir / "new.cfg", "test.new = 3\n");
    Console::i().loadSettings(dir / "old.cfg");
    Console::i().loadSettings(dir / "new.cfg");
    CVar<int> v{"test.new", 1, "", {.saved = true}};
    EXPECT_EQ(v.get(), 3);
    ASSERT_EQ(v.set(4), Result::OK);
    ASSERT_EQ(Console::i().saveSettings(), Result::OK);
    EXPECT_EQ(readFileString(dir / "new.cfg")->find("test.old"), std::string::npos);
    EXPECT_EQ(readFileString(dir / "old.cfg"), "test.old = 3\n");
}

TEST_F(SettingsTest, SayWhenTheyCannotBeSaved) {
    const TempDir dir;
    CVar<int> v{"test.v", 1, "", {.saved = true}};
    Console::i().loadSettings(dir / "missing" / "settings.cfg");
    ASSERT_EQ(v.set(2), Result::OK);
    EXPECT_TRUE(isError(Console::i().saveSettings()));
}

TEST_F(SettingsTest, DoNotReplaceAFileThatCannotBeRead) {
    const TempDir dir;
    std::filesystem::create_directory(dir / "settings.cfg");  // Exists, but cannot be read
    CVar<int> v{"test.v", 1, "", {.saved = true}};
    Console::i().loadSettings(dir / "settings.cfg");
    ASSERT_EQ(v.set(2), Result::OK);
    EXPECT_EQ(Console::i().saveSettings(), Result::DISABLED);
}

TEST_F(SettingsTest, SurviveNonsenseInTheFile) {
    const TempDir dir;
    const auto path = dir / "settings.cfg";
    write(path, "# comment\r\n\r\nno equals sign\r\n = 3\r\ntest.wrong = x\r\n  test.v=  7  \r\n");
    const CVar<int> v{"test.v", 1, "", {.saved = true}};
    const CVar<int> wrong{"test.wrong", 1, "", {.saved = true}};
    Console::i().loadSettings(path);
    EXPECT_EQ(v.get(), 7);
    EXPECT_EQ(wrong.get(), 1);
}

TEST_F(SettingsTest, LoseAgainstTheCommandLineWhichIsNotSaved) {
    const TempDir dir;
    const auto path = dir / "settings.cfg";
    write(path, "test.a = 3\ntest.b = 3\n");
    CVar<int> a{"test.a", 1, "", {.saved = true}};
    CVar<int> b{"test.b", 1, "", {.saved = true}};
    Console::i().loadSettings(path);
    parseArgs({"--test.a", "9", "--test.b", "9"});
    EXPECT_EQ(a.get(), 9);

    ASSERT_EQ(b.set(5), Result::OK);  // Chosen by the player afterwards
    ASSERT_EQ(Console::i().saveSettings(), Result::OK);
    const auto text = readFileString(path);
    EXPECT_NE(text->find("test.a = 3\n"), std::string::npos);
    EXPECT_NE(text->find("test.b = 5\n"), std::string::npos);
}

#include <SDL3/SDL_hints.h>
#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "UITest.h"
#include "mle/core/Result.h"
#include "mle/ui/UI.h"

namespace {
class LanguagesTest : public UITest {
  protected:
    void SetUp() override {
        write("languages.lua", "return require_all(\"languages\")");
        write("languages/en.lua", R"(Data.en["play"] = "Play"
Data.en["quit"] = "Quit"
Data.en["tier"] = "Tier {n} of {all}"
Data.en["ui.back"] = "Go back"
)");
        write("languages/de.lua", R"(Data.de["play"] = "Spielen"
Data.de["tier"] = function(v) return v.n == 1 and "Erste Stufe" or v.n .. ". Stufe" end
)");
    }
    static void setLanguage(const std::string& name) { EXPECT_EQ(UI::i().language_.set(name), Result::OK); }
};
}  // namespace

TEST_F(LanguagesTest, ATextIsInTheLanguageOfThePlayer) {
    screen(R"(local quit = ui.component(function() return { name = "quit", text = tr("quit") } end)
return ui.component(function() return { { name = "play", text = tr("play") }, quit{}, { name = "tier", text = tr("tier", { n = 2, all = 5 }) } } end)
)");
    EXPECT_EQ(test_->text("play"), "Play");
    EXPECT_EQ(test_->text("tier"), "Tier 2 of 5");
    setLanguage("de");
    test_->wait(0.01F);
    EXPECT_EQ(test_->text("play"), "Spielen") << "at once";
    EXPECT_EQ(test_->text("tier"), "2. Stufe") << "a text can be a function";
    EXPECT_EQ(test_->text("quit"), "Quit") << "English, when nobody has translated it";
    EXPECT_EQ(messages(), "");
}

TEST_F(LanguagesTest, WhatTheEngineSays) {
    start();
    EXPECT_EQ(eval("tr('ui.back')"), "\"Go back\"") << "the text of the game counts more";
    EXPECT_EQ(eval("tr('settings.restore')"), "\"Restore defaults\"");
    EXPECT_EQ(messages(), "");
}

TEST_F(LanguagesTest, MistakesInTexts) {
    start();
    EXPECT_EQ(eval("(tr('plya'))"), "\"plya\"");
    EXPECT_EQ(eval("(tr('tier', { n = 1 }))"), "\"Tier 1 of {all}\"");
    EXPECT_EQ(takeMessages(),
              "console:1: tr: there is no text \"plya\" in languages/en.lua\n"
              "console:1: tr: the text \"tier\" needs a value for \"all\"\n");
    EXPECT_EQ(eval("(tr('tier'))"), "\"Tier {n} of {all}\"");
    EXPECT_EQ(takeMessages(), "console:1: tr: the text \"tier\" needs a value for \"n\"\n") << "each is told once";
    write("test/early.lua", "return { text = tr(\"play\") }");
    reload();
    eval("require('test/early')");
    EXPECT_EQ(takeMessages(), "test/early.lua:1: tr(\"play\") is called while the file is loaded, there it never changes. Call it inside of the component\n");
}

TEST_F(LanguagesTest, AModBringsAnotherOne) {
    screen("return ui.component(function() return { name = \"play\", text = tr(\"play\") } end)");
    setLanguage("fr");
    test_->wait(0.01F);
    EXPECT_EQ(test_->text("play"), "Play") << "the mod with this language is gone";
    stop();
    world_.mod("dora", "languages/dora_french.lua", "Data.fr[\"play\"] = \"Jouer\"\nData.en[\"ui.language.fr\"] = \"Fran\303\247ais\"\n");
    start();
    test_->open("test/page");
    EXPECT_EQ(UI::i().language_.info().choices, (std::vector<std::string>{"de", "en", "fr"}));
    setLanguage("fr");
    test_->wait(0.01F);
    EXPECT_EQ(test_->text("play"), "Jouer");
    EXPECT_EQ(eval("tr('ui.language.fr')"), "\"Fran\303\247ais\"");
}

TEST_F(LanguagesTest, AChangedFileCountsAtOnce) {
    screen("return ui.component(function() return { name = \"play\", text = tr(\"play\") } end)");
    write("languages/en.lua", "Data.en[\"play\"] = \"Play!\"");
    reload();
    EXPECT_EQ(test_->text("play"), "Play!");
    EXPECT_EQ(UI::i().language_.info().choices, (std::vector<std::string>{"de", "en"}));
    write("languages/fr.lua", "Data.fr[\"play\"] = \"Jouer\"");
    reload();
    EXPECT_EQ(UI::i().language_.info().choices, (std::vector<std::string>{"de", "en", "fr"}));
    setLanguage("fr");
    test_->wait(0.01F);
    EXPECT_EQ(test_->text("play"), "Jouer");
    EXPECT_EQ(messages(), "");
}

TEST_F(LanguagesTest, TheFirstOneIsThatOfTheSystem) {
    const auto first = [&](const char* system) {
        SDL_SetHint(SDL_HINT_PREFERRED_LOCALES, system);
        start();
        UI::i().language_.reset();
        return UI::i().language_.get();
    };
    write("languages/pt_br.lua", "Data.pt_br[\"play\"] = \"Jogar\"");
    EXPECT_EQ(first("de_AT"), "de");
    EXPECT_EQ(first("fr,de"), "de");
    EXPECT_EQ(first("pt_BR"), "pt_br");
    EXPECT_EQ(first("pt_PT"), "en");
    EXPECT_EQ(first("xx"), "en");
    SDL_ResetHint(SDL_HINT_PREFERRED_LOCALES);
}

#include "LuaTest.h"
#include "mle/core/CVar.h"

namespace {
enum class Fog : u8 { OFF, SOFT };

class LuaCVarsTest : public LuaTest {
  protected:
    void SetUp() override {
        LuaTest::SetUp();
        lua_.setGlobal("lua_text", [](const sol::object& v) { return lua::toString(v); });
    }

    /// What is wrong with this code
    std::string problem(const std::string& code) {
        EXPECT_FALSE(lua_.run(code).has_value()) << code;
        return takeError();
    }

    CVar<bool> flag_{"test.flag", true, ""};
    CVar<f32> volume_{"test.volume", 0.7F, "", {.min = 0.1F, .max = 1.5F, .step = 0.05F}};
    CVar<u32> count_{"test.count", 3, "", {.max = 10}};
    CVar<f32> rate_{"test.rate", 0.0F, "", {.choices = {"0", "59.94", "60"}}};
    CVar<Fog> fog_{"test.fog", Fog::SOFT, ""};
    CVar<std::string> size_{"test.size", "", "", {.saved = true, .choices = {"1920 x 1080", "1280 x 720"}}};
};
}  // namespace

TEST_F(LuaCVarsTest, ReadsAndChangesEveryType) {
    EXPECT_EQ(eval<bool>("cvars['test.flag']"), true);
    EXPECT_EQ(eval<f64>("cvars['test.volume']"), 0.7);
    EXPECT_EQ(eval<int>("cvars['test.count']"), 3);
    EXPECT_EQ(eval<std::string>("cvars['test.fog']"), "soft");
    EXPECT_EQ(eval<std::string>("cvars['test.size']"), "");

    write(
        "change",
        "cvars['test.flag'] = false cvars['test.volume'] = 1.25 cvars['test.count'] = 10 cvars['test.fog'] = 'off' cvars['test.size'] = '800 x 600' return 1");
    ASSERT_TRUE(lua_.require("change").has_value());
    EXPECT_FALSE(flag_.get());
    EXPECT_EQ(volume_.get(), 1.25F);
    EXPECT_EQ(count_.get(), 10U);
    EXPECT_EQ(fog_.get(), Fog::OFF);
    EXPECT_EQ(size_.get(), "800 x 600");

    eval("cvars.reset('test.flag', {}, 'test.count')");
    EXPECT_TRUE(flag_.get());
    EXPECT_EQ(count_.get(), 3U);
    EXPECT_EQ(fog_.get(), Fog::OFF);
}

TEST_F(LuaCVarsTest, TellsWhatAPageOfSettingsNeeds) {
    EXPECT_EQ(eval<std::string>("lua_text(cvars.info('test.volume'))"), "{ max = 1.5, min = 0.1, step = 0.05, type = \"number\" }");
    EXPECT_EQ(eval<std::string>("lua_text(cvars.info('test.count'))"), "{ max = 10, step = 1, type = \"number\" }");
    EXPECT_EQ(eval<std::string>("lua_text(cvars.info('test.rate'))"), "{ choices = { 0, 59.94, 60 }, type = \"number\" }");
    EXPECT_EQ(eval<std::string>("lua_text(cvars.info('test.flag'))"), "{ type = \"bool\" }");
    EXPECT_EQ(eval<std::string>("lua_text(cvars.info('test.fog'))"), "{ choices = { \"off\", \"soft\" }, type = \"enum\" }");
    EXPECT_EQ(eval<std::string>("lua_text(cvars.info('test.size'))"), "{ choices = { \"1920 x 1080\", \"1280 x 720\" }, type = \"text\" }");
}

TEST_F(LuaCVarsTest, SaysWhatIsWrong) {
    EXPECT_TRUE(problem("cvars['test.volum']").ends_with("there is no CVar \"test.volum\", did you mean \"test.volume\"?"));
    EXPECT_TRUE(problem("cvars[5]").ends_with("there is no CVar 5"));
    EXPECT_TRUE(problem("cvars.info('hello')").ends_with("there is no CVar \"hello\""));
    EXPECT_TRUE(problem("cvars.reset('hello')").ends_with("there is no CVar \"hello\""));

    const auto wrong = [&](const std::string& name, const std::string& value) {
        return problem(fmt::format("(function() cvars['test.{}'] = {} end)()", name, value));
    };
    EXPECT_TRUE(wrong("flag", "1").ends_with("the CVar \"test.flag\" expects true or false, not 1"));
    EXPECT_TRUE(wrong("volume", "'loud'").ends_with("the CVar \"test.volume\" expects a number from 0.1 to 1.5, not \"loud\""));
    EXPECT_TRUE(wrong("volume", "2").ends_with("the CVar \"test.volume\" expects a number from 0.1 to 1.5, not 2"));
    EXPECT_TRUE(wrong("volume", "0/0").ends_with("the CVar \"test.volume\" expects a number from 0.1 to 1.5, not nan"));
    EXPECT_TRUE(wrong("count", "2.5").ends_with("the CVar \"test.count\" expects a whole number up to 10, not 2.5"));
    EXPECT_TRUE(wrong("fog", "'thick'").ends_with("the CVar \"test.fog\" expects one of \"off\", \"soft\", not \"thick\""));
    EXPECT_TRUE(wrong("size", "'a\\nb'").ends_with("the CVar \"test.size\" expects a text in one line, not \"a\\nb\""));
    EXPECT_EQ(volume_.get(), 0.7F);
    EXPECT_TRUE(problem("(function() cvars.info = nil end)()").ends_with("there is no CVar \"info\"")) << "a mod cannot take it away from the others";
}

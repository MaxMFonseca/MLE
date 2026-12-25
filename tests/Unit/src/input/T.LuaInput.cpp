#include <string>
#include <utility>

#include "ActionsTest.h"
#include "mle/input/LuaInput.h"

namespace {
class LuaInputTest : public ActionsTest {
  protected:
    void SetUp() override {
        ActionsTest::SetUp();
        load(R"(return {
            game = {
                move = { axis2 = "w a s d, pad:lstick" },
                zoom = { axis = "minus equals" },
                dash = "space, pad:a",
                open = "e",
            },
        })");
        auto client = lua_.createTable();
        input::addToLua(lua_, client);
        lua_.setGlobal("C", client);
        game_ = Input::i().pushContext("game");
    }

    /// The value as it is written in Lua.
    std::string text(const std::string& code) { return lua::toString(eval(code)); }

    ContextHnd game_;
};
}  // namespace

TEST_F(LuaInputTest, AScriptAsksForActions) {
    press("space");
    press("w");
    press("equals");
    Input::i().push({.type = EventType::CURSOR, .inside = true, .cursor = {10.0F, 20.0F}});
    update();
    EXPECT_EQ(text("C.input.pressed('game.dash')"), "true");
    EXPECT_EQ(text("C.input.is_down('game.dash')"), "true");
    EXPECT_EQ(text("C.input.value('game.dash')"), "1");
    EXPECT_EQ(text("C.input.value('game.move')"), "Vec2f(0, 1)");
    EXPECT_EQ(text("C.input.value('game.zoom')"), "1");
    EXPECT_EQ(text("C.input.cursor()"), "Vec2f(10, 20)");
    update();
    EXPECT_EQ(text("C.input.pressed('game.dash')"), "false");
    EXPECT_EQ(text("C.input.is_down('game.dash')"), "true");
}

TEST_F(LuaInputTest, AScreenForTheKeys) {
    EXPECT_EQ(text("C.input.actions('game')"), R"({ "game.move", "game.zoom", "game.dash", "game.open" })");
    EXPECT_EQ(text("C.input.label('game.dash')"), R"("Space")");
    EXPECT_EQ(text("C.input.labels('game.dash')"), R"({ "Space", "A" })");
    EXPECT_EQ(text("C.input.uses_gamepad()"), "false");

    eval(R"(
        Screen = { version = C.input.labels_version() }
        function Screen.change(action, slot)
            Screen.answer = "waiting"
            C.input.capture(function(binding)
                Screen.answer = binding
                if binding then C.input.rebind(action, slot, binding) end
            end)
        end
        Screen.change("game.dash", 1)
    )");
    update();
    EXPECT_EQ(text("Screen.answer"), R"("waiting")");
    tap("e");
    update();
    EXPECT_EQ(text("Screen.answer"), R"("e")");
    EXPECT_EQ(text("C.input.labels('game.dash')"), R"({ "E", "A" })");
    EXPECT_EQ(text("C.input.labels_version() ~= Screen.version"), "true");
    EXPECT_EQ(text("C.input.conflicts('game.dash')"), R"({ "game.open" })");
    EXPECT_EQ(text("C.input.reset('game.dash')"), "true");
    EXPECT_EQ(text("C.input.label('game.dash')"), R"("Space")");
    EXPECT_EQ(text("C.input.conflicts('game.dash')"), "{}");

    eval("Screen.change('game.dash', 1)");
    tap("escape");
    update();
    EXPECT_EQ(text("Screen.answer == nil"), "true");

    // It closes while it waits.
    eval("Screen.change('game.dash', 1)");
    eval("C.input.capture()");
    EXPECT_EQ(text("Screen.answer == nil"), "true");
    tap("space");
    update();
    EXPECT_EQ(of("game.dash"), "+-");
}

TEST_F(LuaInputTest, APictureForAnAction) {
    EXPECT_EQ(text("C.input.source('game.dash')"), R"("space")");
    EXPECT_EQ(text("C.input.source('game.move')"), R"("w")");
    tap("pad:a");
    update();
    EXPECT_EQ(text("C.input.source('game.dash')"), R"("pad:a")");
    EXPECT_EQ(text("C.input.source('game.open')"), R"("e")") << "it has none for the gamepad";
    eval("C.input.rebind('game.open', 'none')");
    EXPECT_EQ(text("C.input.source('game.open')"), R"("none")");
    EXPECT_EQ(text("C.input.rebind('game.dash', 'pad:b')"), "true");
    EXPECT_EQ(text("C.input.bindings('game.dash')"), R"({ "space", "pad:b" })");

    for (const auto& [pad, kind] : {std::pair{SDL_GAMEPAD_TYPE_UNKNOWN, "xbox"},
                                    {SDL_GAMEPAD_TYPE_XBOXONE, "xbox"},
                                    {SDL_GAMEPAD_TYPE_PS5, "playstation"},
                                    {SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO, "nintendo"}}) {
        Input::i().changeLabels(pad);
        EXPECT_EQ(text("C.input.pad_kind()"), fmt::format("\"{}\"", kind));
    }
}

TEST_F(LuaInputTest, AScreenWithAColumnForKeysAndOneForTheGamepad) {
    eval(R"(
        Screen = {}
        local function is_pad(binding) return binding:find("pad:", 1, true) ~= nil end
        function Screen.slot(action, pad)
            local bindings = C.input.bindings(action)
            for slot, binding in ipairs(bindings) do
                if binding ~= "none" and is_pad(binding) == pad then return slot end
            end
            return #bindings + 1
        end
        -- One of the directions, or a button
        function Screen.change(action, pad, direction)
            C.input.capture(function(new)
                if not new or is_pad(new) ~= pad then return end
                local slot, i = Screen.slot(action, pad), 0
                C.input.rebind(action, slot, not direction and new or C.input.bindings(action)[slot]:gsub("%S+", function(old)
                    i = i + 1
                    return i == direction and new or old
                end))
            end)
        end
        Screen.change("game.move", false, 2)
    )");
    tap("e");
    update();
    EXPECT_EQ(text("C.input.bindings('game.move')"), R"({ "w e s d", "pad:lstick" })");

    eval("C.input.rebind('game.dash', 1, 'none')");
    EXPECT_EQ(text("C.input.bindings('game.dash')"), R"({ "none", "pad:a" })");
    eval("Screen.change('game.dash', true)");
    tap("space");  // Not for this column
    update();
    eval("Screen.change('game.dash', true)");
    tap("pad:b");
    update();
    EXPECT_EQ(text("C.input.bindings('game.dash')"), R"({ "none", "pad:b" })");
}

TEST_F(LuaInputTest, AMistakeInAScriptIsAMessageWithItsLine) {
    EXPECT_EQ(text("local pressed = C.input.pressed('game.dsah')\nreturn pressed"), "false");
    EXPECT_EQ(takeError(), "console:1: there is no action \"game.dsah\", did you mean \"game.dash\"?");
    for (const auto* const code : {
             "C.input.rebind('game.dash', 1, 'spcae')",
             "C.input.rebind('game.dash', 0, 'e')",
             "C.input.rebind('game.dash', -1, 'e')",
             "C.input.rebind('game.dash', 9, 'e')",
             "C.input.reset('game.dsah')",
         }) {
        EXPECT_EQ(text(code), "false") << code;
    }
    for (const auto* const code : {"C.input.pressed()", "C.input.pressed({})", "C.input.capture('e')", "C.input.press('e')"}) {
        EXPECT_FALSE(lua_.run(code).has_value()) << code;
    }
    lua_.clearErrors();

    eval("C.input.capture(function() error('oh no') end)");
    tap("space");
    update();
    EXPECT_EQ(takeError(), "console:1: oh no");
    tap("space");
    update();
    EXPECT_EQ(of("game.dash"), "+-");
}

TEST_F(LuaInputTest, NobodyCallsAFunctionOfALuaThatIsGone) {
    eval("Answer = {}\nC.input.capture(function(binding) Answer.binding = binding or 'nothing' end)");
    Input::i().setLua(nullptr);
    tap("space");
    update();
    EXPECT_EQ(text("Answer"), "{}");
    EXPECT_EQ(of("game.dash"), "+-");
    EXPECT_FALSE(Input::i().action("game.dsah").pressed());  // This message needs no Lua.
}

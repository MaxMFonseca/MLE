#include <gtest/gtest.h>

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "mle/cook/File.h"
#include "mle/core/Core.h"
#include "mle/core/FileName.h"
#include "mle/lua/Fn.h"
#include "mle/lua/TableReader.h"

using namespace mle;

// The engine is compiled without them. A game that is not could neither derive from its classes nor survive a mistake in a script.
#if defined(__cpp_exceptions) || defined(__cpp_rtti)
#error "mle_add_game() has not given this game the options of the engine"
#endif

namespace {
/// The first argument of the program: the weapons that have to be there
std::string expected_weapons_;

struct Weapon {
    i32 damage = 0;
    std::optional<FileName> model;
    std::optional<FileName> icon;

    void read(lua::TableReader& r) {
        r.req("damage", damage);
        r.opt("model", model);
        r.opt("icon", icon);
    }
};

struct GameData {
    std::map<std::string, Weapon> weapons;

    void read(lua::TableReader& r) { r.opt("weapon", weapons); }
};

class Enemy {
  public:
    explicit Enemy(f32 hp) :
        hp_(hp) {}

    void hit(f32 damage) { hp_ -= damage; }
    [[nodiscard]] f32 hp() const { return hp_; }

    std::string name = "wolf";
    f32 speed = 1.0F;

  private:
    f32 hp_;
};

class Game : public ::testing::Test {
  protected:
    Core core_{{.name = "Game", .version = "1.4"}};
    Lua lua_;

    void SetUp() override { lua_.init(); }
};
}  // namespace

TEST_F(Game, HasAllOfItsFiles) {
    const auto table_r = lua_.require("data");
    ASSERT_TRUE(table_r.has_value());
    const auto data_r = lua::read<GameData>(*table_r);
    ASSERT_TRUE(data_r.has_value());
    std::string weapons;
    for (const auto& [name, weapon] : data_r->weapons) {
        weapons += fmt::format("{}{} {}", weapons.empty() ? "" : ", ", name, weapon.damage);
    }
    EXPECT_EQ(weapons, expected_weapons_);
    EXPECT_TRUE(lua_.errors().empty());

    for (const auto* shader : {"shaders/flash.frag", "shaders/frost.frag"}) {
        if (Files::i().has(shader)) {
            const auto code = Files::i().read(shader).value_or(Bytes{});
            EXPECT_TRUE(code.size() > 4 && code[0] == 0x03 && code[1] == 0x02 && code[2] == 0x23 && code[3] == 0x07) << shader << " is not compiled";
        }
    }
    EXPECT_TRUE(Files::i().has("shaders/flash.frag"));

    const auto& bow = data_r->weapons.at("bow");
    const auto cooked = [](const std::optional<FileName>& name) { return Files::i().read(name->file()).value_or(Bytes{}); };
    const auto icon = cooked(bow.icon);
    const auto icon_r = cook::File::open(icon);
    ASSERT_TRUE(icon_r.has_value()) << icon_r.error();
    EXPECT_EQ(std::get<cook::TextureInfo>(icon_r->parts()[0].info).width, 16U) << "cook.lua wants this.";
    const auto model = cooked(bow.model);
    const auto model_r = cook::File::open(model);
    ASSERT_TRUE(model_r.has_value()) << model_r.error();
    EXPECT_NE(model_r->find("Bow", cook::Kind::MESH), nullptr);
}

/// Whatever a script calls in a wrong way, there is a message with the line and with what is wrong, and the game goes on.
TEST_F(Game, WrongCallsAreMessages) {
    Enemy wolf{10};
    int played = 0;
    lua_.newUsertype<Enemy>("Enemy", sol::constructors<Enemy(f32)>(), "hit", &Enemy::hit, "hp", sol::property(&Enemy::hp), "speed", &Enemy::speed, "name",
                            sol::readonly(&Enemy::name));
    lua_.setGlobal("wolf", &wolf);
    lua_.setGlobal("play", [&](const std::string& /*sound*/, f32 /*volume*/) { ++played; });
    lua_.setGlobal("heal", sol::overload([](Enemy& enemy) { enemy.hit(-1); }, [](Enemy& enemy, f32 amount) { enemy.hit(-amount); }));
    lua_.setGlobal("each", [&](const sol::function& f) { std::ignore = lua::Fn{f}.call(wolf); });

    std::ignore = lua_.run("play('howl', 1) wolf:hit(2) wolf.speed = 3 heal(wolf) heal(wolf, 2) Enemy.new(5):hit(1) each(function(enemy) enemy:hit(1) end)");
    EXPECT_TRUE(lua_.errors().empty());
    EXPECT_EQ(wolf.hp(), 10);
    EXPECT_EQ(wolf.speed, 3);
    EXPECT_EQ(played, 1);

    const std::vector<std::pair<std::string, std::string>> mistakes{
        {"play('howl', 'loud')", "cannot be \"loud\""},
        {"play(5, 1)", "cannot be 5"},
        {"play({}, 1)", "cannot be a table"},
        {"play('howl')", "cannot be nothing"},
        {"play()", "cannot be nothing"},
        {"heal(5)", "wrong arguments for heal"},
        {"heal(wolf, wolf)", "wrong arguments for heal"},
        {"each(5)", "cannot be 5"},
        {"each(function(enemy) enemy:hit() end)", "cannot be nothing"},
        {"each(function(enemy) error('no') end)", "no"},
        {"coroutine.wrap(function() play(nil, 1) end)()", "cannot be nil"},
        {"wolf:hit('hard')", "cannot be \"hard\""},
        {"wolf:hit()", "cannot be nothing"},
        {"wolf.hit(5)", "hit needs an object"},
        {"wolf.hit(nil, 5)", "hit needs an object"},
        {"wolf.hit({}, 5)", "hit needs an object"},
        {"wolf.hit(Vec2f(1, 2), 5)", "hit needs an object"},
        {"wolf:hti(5)", "has no \"hti\", did you mean \"hit\"?"},
        {"local x = wolf.armor", "has no \"armor\""},
        {"wolf.armor = 5", "has no \"armor\""},
        {"wolf.speed = 'fast'", "speed cannot be \"fast\""},
        {"wolf.speed = nil", "speed cannot be nil"},
        {"wolf.name = 'bear'", "cannot be changed"},
        {"wolf.hp = 5", "cannot be changed"},
        {"Enemy.new('strong')", "cannot be \"strong\""},
        {"Enemy.new()", "wrong arguments for new"},
        {"local x = wolf + 1", "attempt to perform arithmetic"},
        {"wolf()", "attempt to call"},
    };
    for (const auto& [code, message] : mistakes) {
        std::ignore = lua_.run("local line_one\n" + code);
        ASSERT_EQ(lua_.errors().size(), 1U) << code;
        const auto text = lua_.errors()[0].substr(0, lua_.errors()[0].find('\n'));
        EXPECT_TRUE(text.starts_with("console:2: ") && text.contains(message)) << code << " gives: " << text;
        lua_.clearErrors();
    }
    EXPECT_EQ(lua::toString(lua_.run("pcall(play, {})").value_or(sol::object{})), "false");
    EXPECT_TRUE(lua_.errors().empty()) << "The script has cared for it itself";
    EXPECT_EQ(wolf.hp(), 10);
    EXPECT_EQ(played, 1);
}

int main(int argc, char** argv) {
    ::testing::InitGoogleTest(&argc, argv);
    expected_weapons_ = argc > 1 ? argv[1] : "";
    return RUN_ALL_TESTS();
}

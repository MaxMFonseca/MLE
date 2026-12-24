#include "TestUtils.h"
#include "mle/lua/Lua.h"
#include "mle/utils/Color.h"

namespace {
void expectNear(const Color& a, const Color& b, f32 eps = 1e-5F) {
    EXPECT_NEAR(a.r, b.r, eps);
    EXPECT_NEAR(a.g, b.g, eps);
    EXPECT_NEAR(a.b, b.b, eps);
    EXPECT_NEAR(a.a, b.a, eps);
}
}  // namespace

TEST(Color, ReadsText) {
    EXPECT_EQ(Color::parse("#FF8000")->asRGBA(), 0xFF8000FFU);
    EXPECT_EQ(Color::parse("#ff800080")->asRGBA(), 0xFF800080U);
    EXPECT_EQ(Color::parse("0xFF800080")->asRGBA(), 0xFF800080U);
    EXPECT_EQ(Color::parse("#F80")->asRGBA(), 0xFF8800FFU);
    for (const auto* text : {"", "#", "#12", "#12345", "#1234567", "#GGGGGG", "#12 456", "red", "FF8000", "0xFF8000", "#-12345"}) {
        EXPECT_EQ(Color::parse(text).error(), Result::PARSE_ERROR) << text;
    }
    EXPECT_EQ(Color::fromString("no color"), Color::MAGENTA);
}

TEST(Color, BytesComeBackTheSame) {
    for (u32 i = 0; i <= Color::MAX_U8; ++i) {
        const u32 hex = (i << 24U) | ((255U - i) << 16U) | (((i * 7U) & 255U) << 8U) | i;
        const Color c{hex};
        EXPECT_EQ(c.asRGBA(), hex);
        EXPECT_EQ(Color{c.toLinear().toSRGB()}.asRGBA(), hex);
    }
}

TEST(Color, OrdersItsBytes) {
    const Color c{0x11223344U};
    EXPECT_EQ(c.asRGBA(), 0x11223344U);
    EXPECT_EQ(c.asARGB(), 0x44112233U);
    EXPECT_EQ(c.asABGR(), 0x44332211U);
    EXPECT_EQ((Color{2.0F, -1.0F, 0.5F}.asRGBA()), 0xFF0080FFU);  // Too bright or dark is cut off
}

TEST(Color, Calculates) {
    const Color c{0.1F, 0.2F, 0.3F, 0.4F};
    expectNear(c * 2.0F, Color{0.2F, 0.4F, 0.6F, 0.4F});
    expectNear(c + c, Color{0.2F, 0.4F, 0.6F, 0.8F});
    expectNear(c.withA(1.0F), Color{0.1F, 0.2F, 0.3F});
}

TEST(Color, KnowsLinearLight) {
    const auto c = Color{0.5F, 1.0F, 0.0F, 0.5F}.toLinear();
    EXPECT_NEAR(c.r, 0.21404F, 1e-4F);
    EXPECT_FLOAT_EQ(c.g, 1.0F);
    EXPECT_FLOAT_EQ(c.b, 0.0F);
    EXPECT_FLOAT_EQ(c.a, 0.5F);  // Alpha is not light
}

TEST(Color, KnowsHSV) {
    expectNear(Color::fromHSVA({0.0F, 1.0F, 1.0F, 1.0F}), Color::RED);
    expectNear(Color::fromHSVA({120.0F, 1.0F, 1.0F, 1.0F}), Color::GREEN);
    expectNear(Color::fromHSVA({240.0F, 1.0F, 1.0F, 1.0F}), Color::BLUE);
    expectNear(Color::fromHSVA({360.0F, 1.0F, 1.0F, 1.0F}), Color::RED);
    expectNear(Color::fromHSVA({-60.0F, 1.0F, 1.0F, 1.0F}), Color::MAGENTA);
    expectNear(Color::fromHSVA({77.0F, 0.0F, 0.25F, 0.5F}), Color{0.25F, 0.25F, 0.25F, 0.5F});
    for (u32 hue = 0; hue < 360; hue += 7) {
        const Color c = Color::fromHSVA({as<f32>(hue), 0.6F, 0.8F, 1.0F});
        const auto hsva = c.toHSVA();
        EXPECT_NEAR(hsva.x, as<f32>(hue), 0.01F);
        EXPECT_NEAR(hsva.y, 0.6F, 1e-5F);
        EXPECT_NEAR(hsva.z, 0.8F, 1e-5F);
    }
    expectNear(Color{0.4F, 0.2F, 0.0F}.lighten(2.0F), Color{0.8F, 0.4F, 0.0F});
}

TEST(Color, MixesInEqualSteps) {
    const Color a{0.0F, 0.0F, 1.0F, 0.0F};
    const Color b{1.0F, 0.0F, 0.0F, 1.0F};
    expectNear(Color::mix(a, b, 0.25F), Color{0.25F, 0.0F, 0.75F, 0.25F});
    const auto steps = Color::lerpCount(a, b, 3);
    ASSERT_EQ(steps.size(), 3U);
    expectNear(steps[0], a);
    expectNear(steps[1], Color{0.5F, 0.0F, 0.5F, 0.5F});
    expectNear(steps[2], b);
    EXPECT_EQ(Color::lerpCount(a, b, 1).size(), 1U);
    EXPECT_TRUE(Color::lerpCount(a, b, 0).empty());
}

TEST(Color, ComesFromEveryKindOfLuaValue) {
    sol::state lua;
    const auto color = [&](const std::string& code) { return Color::fromLua(lua.script("return " + code)); };
    expectNear(color("'#FF0000'"), Color::RED);
    expectNear(color("0x00FF00FF"), Color::GREEN);
    expectNear(color("{1, 0.5, 0}"), Color{1.0F, 0.5F, 0.0F, 1.0F});
    expectNear(color("{1, 0.5, 0, 0.5}"), Color{1.0F, 0.5F, 0.0F, 0.5F});
    expectNear(color("{255, 0, 51, 51}"), Color{1.0F, 0.0F, 0.2F, 0.2F});
    expectNear(color("{r = 0.5, b = 1}"), Color{0.5F, 0.0F, 1.0F, 1.0F});
    expectNear(color("{r = 51, g = 0, b = 0, a = 0.5}"), Color{0.2F, 0.0F, 0.0F, 0.5F});
    expectNear(color("{h = 120, s = 1, v = 1, a = 0.5}"), Color{0.0F, 1.0F, 0.0F, 0.5F});
    const Color expected{0.2F, 0.4F, 0.6F};
    for (const sol::object& value : {sol::make_object(lua, expected), sol::make_object(lua, vec4u{51, 102, 153, 255}), sol::make_object(lua, vec4f{expected}),
                                     sol::make_object(lua, vec3u{51, 102, 153}), sol::make_object(lua, vec3f{expected})}) {
        expectNear(Color::fromLua(value), expected);
    }
    for (const auto* wrong : {"nil", "true", "{}", "{'a', 'b', 'c'}", "'red'", "function() end", "0.5", "-1", "2^32", "0/0"}) {
        EXPECT_EQ(color(wrong), Color::MAGENTA) << wrong;
    }
    EXPECT_EQ(Color::fromLua(sol::object{}), Color::MAGENTA);
}

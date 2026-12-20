#include <string_view>
#include <vector>

#include "TestUtils.h"
#include "mle/utils/String.h"

TEST(StringSplitTest, BasicSplit) {
    auto result = mle::split("a,b,c", ',', false);
    std::vector<std::string_view> expected{"a", "b", "c"};
    EXPECT_EQ(result, expected);
}

TEST(StringSplitTest, EmptyInput) {
    auto result = mle::split("", ',', false);
    EXPECT_TRUE(result.empty());
}

TEST(StringSplitTest, ConsecutiveDelimitersKeepEmpty) {
    auto result = mle::split("a,,b,", ',', true);
    std::vector<std::string_view> expected{"a", "", "b", ""};
    EXPECT_EQ(result, expected);
}

TEST(StringSplitTest, ConsecutiveDelimitersSkipEmpty) {
    auto result = mle::split("a,,b,", ',', false);
    std::vector<std::string_view> expected{"a", "b"};
    EXPECT_EQ(result, expected);
}

TEST(StringSplitTest, LeadingTrailingDelimiters) {
    auto result = mle::split(",a,b,", ',', true);
    std::vector<std::string_view> expected{"", "a", "b", ""};
    EXPECT_EQ(result, expected);
}

TEST(UtilStrTo, ParsesValidInt) {
    auto r = mle::strTo<int>("12345");
    ASSERT_TRUE(r.has_value());
    EXPECT_EQ(*r, 12345);
}

TEST(UtilStrTo, ParsesValidNegativeInt) {
    auto r = mle::strTo<int>("-12345");
    ASSERT_TRUE(r.has_value());
    EXPECT_EQ(*r, -12345);
}

TEST(UtilStrTo, FailsOnInvalidInt) {
    auto r = mle::strTo<int>("12a45");
    EXPECT_FALSE(r.has_value());
}

TEST(UtilStrTo, FailsOnNegativeUnsignedInt) {
    auto r = mle::strTo<unsigned int>("-1");
    EXPECT_FALSE(r.has_value());
}

TEST(UtilStrTo, ParsesValidFloat) {
    auto r = mle::strTo<float>("3.1415");
    ASSERT_TRUE(r.has_value());
    EXPECT_FLOAT_EQ(*r, 3.1415F);
}

TEST(UtilStrTo, ParsesValidDoubleScientific) {
    auto r = mle::strTo<double>("1.23e4");
    ASSERT_TRUE(r.has_value());
    EXPECT_DOUBLE_EQ(*r, 12300.0);
}

TEST(UtilStrTo, FailsOnEmptyString) {
    auto r = mle::strTo<int>("");
    EXPECT_FALSE(r.has_value());
}

TEST(UtilStrTo, FailsOnWhitespaceOnly) {
    auto r = mle::strTo<int>("   ");
    EXPECT_FALSE(r.has_value());
}

TEST(UtilStrTo, FailsOnOverflowInt) {
    auto r = mle::strTo<int>("99999999999999999999");
    EXPECT_FALSE(r.has_value());
}

TEST(ToLower, BasicAscii) {
    EXPECT_EQ(mle::toLower("ABC"), "abc");
}

TEST(ToLower, MixedAlnumKeepsDigits) {
    EXPECT_EQ(mle::toLower("AbC123Z"), "abc123z");
}

TEST(ToLower, NonAsciiUnchanged) {
    EXPECT_EQ(mle::toLower("ÄÖÜ ç ñ"), "ÄÖÜ ç ñ");
}

TEST(PartialWordMatch, EmptyQueryMatchesAnyText) {
    EXPECT_TRUE(mle::partialWordMatch("Hello", ""));
    EXPECT_TRUE(mle::partialWordMatch("", ""));
}

TEST(PartialWordMatch, MatchesCaseInsensitiveSubsequence) {
    EXPECT_TRUE(mle::partialWordMatch("Hello World", "hwd"));
    EXPECT_TRUE(mle::partialWordMatch("Renderer", "RNR"));
}

TEST(PartialWordMatch, KnowsLargeLettersOfOtherAlphabets) {
    for (const auto& [text, query] : std::vector<std::pair<std::string, std::string>>{
             {"\u00C4therklinge", "\u00E4k"},
             {"\u017D\u0130VOT", "\u017Eit"},
             {"\u041E\u0433\u043D\u0435\u043D\u043D\u044B\u0439 \u0416\u0435\u0437\u043B", "\u043E\u0436\u0437"},
             {"\u0407\u0436\u0430\u043A", "\u0457\u043A"},
             {"\u039C\u0391\u0393\u039F\u03A3", "\u03BC\u03B3\u03C2"},
             {"\u1EC4\u01A0", "\u1EC5\u01A1"},
         }) {
        EXPECT_TRUE(mle::partialWordMatch(text, query)) << text;
        EXPECT_TRUE(mle::partialWordMatch(query, query)) << text;
    }
    EXPECT_FALSE(mle::partialWordMatch("\u0416", "\u0415"));
    EXPECT_FALSE(mle::partialWordMatch("\u00C4", "a"));
}

TEST(PartialWordMatch, RequiresQueryOrder) {
    EXPECT_FALSE(mle::partialWordMatch("Hello World", "whd"));
}

TEST(PartialWordMatch, RejectsMissingOrLongerQuery) {
    EXPECT_FALSE(mle::partialWordMatch("", "a"));
    EXPECT_FALSE(mle::partialWordMatch("abc", "abcd"));
    EXPECT_FALSE(mle::partialWordMatch("abc", "z"));
}

TEST(SearchPartialWords, PreservesMatchingItemsAndOrder) {
    const std::vector<std::string> items{"Hello World", "Renderer", "Shadow", "High Wind Damage"};
    const std::vector<std::string> expected{"Hello World", "High Wind Damage"};

    EXPECT_EQ(mle::searchPartialWords(items, "hwd"), expected);
}

TEST(SearchPartialWords, ReturnsNoItemsWhenNoneMatch) {
    const std::vector<std::string> items{"alpha", "beta"};

    EXPECT_TRUE(mle::searchPartialWords(items, "xyz").empty());
}

TEST(SearchPartialWords, EmptyQueryReturnsAllItems) {
    const std::vector<std::string> items{"alpha", "beta"};

    EXPECT_EQ(mle::searchPartialWords(items, ""), items);
}

TEST(Utf8, EveryCharacterComesBack) {
    for (char32 cp = 0; cp <= 0x10FFFF; ++cp) {
        if (cp >= 0xD800 && cp <= 0xDFFF) {
            continue;  // Halves of UTF-16 pairs are not characters
        }
        const auto text = toUtf8(std::u32string_view{&cp, 1});
        const usize size = cp < 0x80 ? 1 : cp < 0x800 ? 2 : cp < 0x10000 ? 3 : 4;
        ASSERT_EQ(text.size(), size) << as<u32>(cp);
        ASSERT_EQ(toUtf32(text), (std::u32string{cp})) << as<u32>(cp);
    }
    EXPECT_EQ(toUtf32("Hi 🌍"), U"Hi 🌍");
    EXPECT_EQ(toUtf8(U"Łódź 🌍"), "Łódź 🌍");
}

TEST(Utf8, BrokenTextGetsReplacementCharacters) {
    EXPECT_EQ(toUtf32("a\x80z"), U"a\uFFFDz");                          // Continues nothing
    EXPECT_EQ(toUtf32("a\xC3"), U"a\uFFFD");                            // Cut off
    EXPECT_EQ(toUtf32("a\xF0\x9F\x8C"), U"a\uFFFD");                    // Cut off later
    EXPECT_EQ(toUtf32(std::string_view{"Ł"}.substr(0, 1)), U"\uFFFD");  // The rest is there, but does not belong to the text
    EXPECT_EQ(toUtf32("\xE2\x82z"), U"\uFFFDz");                        // Cut off by the next character
    EXPECT_EQ(toUtf32("\xC0\xAF"), U"\uFFFD\uFFFD");                    // "/" written too long, an old trick
    EXPECT_EQ(toUtf32("\xE0\x80\xAF"), U"\uFFFD\uFFFD\uFFFD");
    EXPECT_EQ(toUtf32("\xF0\x80\x80\xAF"), U"\uFFFD\uFFFD\uFFFD\uFFFD");
    EXPECT_EQ(toUtf32("\xED\xA0\x80"), U"\uFFFD\uFFFD\uFFFD");            // Half of a UTF-16 pair
    EXPECT_EQ(toUtf32("\xF4\x90\x80\x80"), U"\uFFFD\uFFFD\uFFFD\uFFFD");  // Above the last character
    EXPECT_EQ(toUtf32("\xF5\x80\x80\x80"), U"\uFFFD\uFFFD\uFFFD\uFFFD");
    EXPECT_EQ(toUtf32("\xFF"), U"\uFFFD");
    EXPECT_EQ(toUtf8(std::u32string{0xD800, 0x110000}), "\uFFFD\uFFFD");
}

TEST(Trim, EmptyAndSpaces) {
    EXPECT_EQ(trim(""), "");
    EXPECT_EQ(trim("   "), "");
    EXPECT_EQ(trim("\t \n"), "");
    EXPECT_EQ(trim("  abc  "), "abc");
    EXPECT_EQ(trim("abc"), "abc");
    EXPECT_EQ(trim(" abc\ndef\t"), "abc\ndef");
}

TEST(SplitNumSuffix, PureNumber) {
    auto [v, suf] = splitNumSuffix("42");
    EXPECT_FLOAT_EQ(v, 42.0F);
    EXPECT_TRUE(suf.empty());
}

TEST(SplitNumSuffix, NumberThenLetters) {
    auto [v, suf] = splitNumSuffix("42kg");
    EXPECT_FLOAT_EQ(v, 42.0F);
    EXPECT_EQ(suf, "kg");
}

TEST(SplitNumSuffix, DecimalFraction) {
    auto [v, suf] = splitNumSuffix("3.14159rad");
    EXPECT_FLOAT_EQ(v, 3.14159F);
    EXPECT_EQ(suf, "rad");
}

TEST(SplitNumSuffix, NegativeNumber) {
    auto [v, suf] = splitNumSuffix("-0.5m");
    EXPECT_FLOAT_EQ(v, -0.5F);
    EXPECT_EQ(suf, "m");
}

TEST(SplitNumSuffix, ScientificNotation) {
    auto [v1, s1] = splitNumSuffix("1e3ms");
    EXPECT_FLOAT_EQ(v1, 1000.0F);
    EXPECT_EQ(s1, "ms");

    auto [v2, s2] = splitNumSuffix("1.0e-3s");
    EXPECT_FLOAT_EQ(v2, 0.001F);
    EXPECT_EQ(s2, "s");
}

TEST(SplitNumSuffix, PlusSign) {
    auto [v, suf] = splitNumSuffix("+7.5V");
    EXPECT_FLOAT_EQ(v, 7.5F);
    EXPECT_EQ(suf, "V");
}

TEST(SplitNumSuffix, LeadingWhitespaceIsIgnored) {
    auto [v, suf] = splitNumSuffix("   12kg");
    EXPECT_FLOAT_EQ(v, 12.0F);
    EXPECT_EQ(suf, "kg");
}

TEST(SplitNumSuffix, TrailingWhitespaceIsIgnored) {
    auto [v, suf] = splitNumSuffix("12kg   ");
    EXPECT_FLOAT_EQ(v, 12.0F);
    EXPECT_EQ(suf, "kg");
}

TEST(SplitNumSuffix, InternalWhitespaceAfterNumberIsSkippedInSuffix) {
    auto [v, suf] = splitNumSuffix("12   kg");
    EXPECT_FLOAT_EQ(v, 12.0F);
    EXPECT_EQ(suf, "kg");
}

TEST(SplitNumSuffix, TabsAndNewlines) {
    auto [v, suf] = splitNumSuffix("\t\n  8.5\tmA \n");
    EXPECT_FLOAT_EQ(v, 8.5F);
    EXPECT_EQ(suf, "mA");
}

TEST(SplitNumSuffix, NoNumberAtStart) {
    auto [v, suf] = splitNumSuffix("  kg ");
    EXPECT_FLOAT_EQ(v, 0.0F);
    EXPECT_EQ(suf, "kg");
}

TEST(SplitNumSuffix, InfinityIsNoNumber) {
    for (const auto* text : {"info", "nano", "inf", "+px"}) {
        const auto [v, suf] = splitNumSuffix(text);
        EXPECT_EQ(v, 0.0F) << text;
        EXPECT_EQ(suf, text);
    }
}

TEST(SplitNumSuffix, EmptyString) {
    auto [v, suf] = splitNumSuffix("");
    EXPECT_FLOAT_EQ(v, 0.0F);
    EXPECT_EQ(suf, "");
}

TEST(SplitNumSuffix, OutOfRangeIsFailureAndReturnsTrimmedInput) {
    auto [v, suf] = splitNumSuffix("  1e9999x  ");
    EXPECT_FLOAT_EQ(v, 0.0F);
    EXPECT_EQ(suf, "1e9999x");
}

TEST(BytesToString, PicksTheUnit) {
    EXPECT_EQ(bytesToString(0), "0 B");
    EXPECT_EQ(bytesToString(1023), "1023 B");
    EXPECT_EQ(bytesToString(1536), "2 KB");
    EXPECT_EQ(bytesToString(1'572'864), "1.5 MB");
    EXPECT_EQ(bytesToString(5'368'709'120), "5.0 GB");
    EXPECT_EQ(bytesToString(5'000ULL << 40U), "5000.0 TB");
}

TEST(IsName, HasOnlyLettersDigitsAndUnderscores) {
    for (const auto* const name : {"dash", "Page_up2", "_", "7"}) {
        EXPECT_TRUE(isName(name)) << name;
    }
    for (const auto* const text : {"", " ", "a b", "a.b", "../a", "ö", "a\n"}) {
        EXPECT_FALSE(isName(text)) << text;
    }
}

TEST(ClosestMatch, FindsWhatWasMeant) {
    const std::vector<std::string> options{"size", "size_x", "radius", "color", "main_align"};
    EXPECT_EQ(closestMatch("raduis", options), "radius");
    EXPECT_EQ(closestMatch("colour", options), "color");
    EXPECT_EQ(closestMatch("Size", options), "size");
    EXPECT_EQ(closestMatch("mainalgin", options), "main_align");
}

TEST(ClosestMatch, DoesNotGuessWildly) {
    const std::vector<std::string> options{"size", "radius"};
    EXPECT_EQ(closestMatch("damage", options), "");
    EXPECT_EQ(closestMatch("xy", options), "");
    EXPECT_EQ(closestMatch("", options), "");
    EXPECT_EQ(closestMatch("size", {}), "");
}

// The BCP 47 tag to Steam language mapping of configs.user.ini.
#include <optional>
#include <string>

#include "language.hpp"
#include "test_framework.hpp"

using lapis_prepare::map_language;

namespace {

bool maps(const char *tag, const char *expected) {
    std::string got = map_language(std::string(tag));
    if (got != expected) {
        std::printf("  %s -> %s, expected %s\n", tag, got.c_str(), expected);
    }
    return got == expected;
}

}  // namespace

TEST_CASE(english_and_simple_languages) {
    CHECK(maps("en", "english"));
    CHECK(maps("en-US", "english"));
    CHECK(maps("EN_gb", "english"));
    CHECK(maps("  en-US  ", "english"));
    CHECK(maps("de-DE", "german"));
    CHECK(maps("fr", "french"));
    CHECK(maps("ko", "koreana"));
    CHECK(maps("vi", "vietnamese"));
    CHECK(maps("uk", "ukrainian"));
    CHECK(maps("ja-JP", "japanese"));
    CHECK(maps("id", "indonesian"));
    CHECK(maps("in", "indonesian"));
    CHECK(maps("nb", "norwegian"));
    CHECK(maps("nn", "norwegian"));
    CHECK(maps("no", "norwegian"));
    CHECK(maps("sv-SE-x-private", "swedish"));
}

TEST_CASE(portuguese_and_spanish_follow_the_region) {
    CHECK(maps("pt-BR", "brazilian"));
    CHECK(maps("pt", "portuguese"));
    CHECK(maps("pt-PT", "portuguese"));
    CHECK(maps("es", "spanish"));
    CHECK(maps("es-ES", "spanish"));
    CHECK(maps("es-419", "latam"));
    CHECK(maps("es-MX", "latam"));
    CHECK(maps("es-US", "latam"));
    CHECK(maps("es_ar", "latam"));
}

TEST_CASE(chinese_follows_script_then_region) {
    CHECK(maps("zh", "schinese"));
    CHECK(maps("zh-CN", "schinese"));
    CHECK(maps("zh-Hans", "schinese"));
    CHECK(maps("zh-Hans-HK", "schinese"));
    CHECK(maps("zh-SG", "schinese"));
    CHECK(maps("zh-TW", "tchinese"));
    CHECK(maps("zh-HK", "tchinese"));
    CHECK(maps("zh-MO", "tchinese"));
    CHECK(maps("zh-Hant", "tchinese"));
    CHECK(maps("zh-Hant-CN", "tchinese"));
}

TEST_CASE(steam_names_pass_through) {
    CHECK(maps("german", "german"));
    CHECK(maps("Koreana", "koreana"));
    for (const char *name : lapis_prepare::kSteamLanguages) {
        CHECK(maps(name, name));
    }
}

TEST_CASE(anything_else_is_english) {
    CHECK(maps("", "english"));
    CHECK(maps("xx", "english"));
    CHECK(maps("klingon", "english"));
    CHECK(maps("-", "english"));
    CHECK(map_language(std::nullopt) == "english");
}

TEST_MAIN()

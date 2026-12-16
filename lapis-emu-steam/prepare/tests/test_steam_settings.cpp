// The steam_settings/ text, ported from lapis-launcher's emulator_files_tests.rs.
#include <string>
#include <vector>

#include "prepare_test_support.hpp"
#include "steam_settings.hpp"
#include "test_framework.hpp"

using namespace lapis_prepare;

namespace {

PrepareRequest inputs(const std::vector<std::string> &dirs) {
    PrepareRequest request;
    request.canonical_id = "steam:480";
    request.target_dirs = dirs;
    request.language = "de";
    request.store_identity = StoreIdentity{"steam", "76561197960265733", std::string("Ada")};
    request.dlc = {Dlc{"steam:481", std::string("Pack = One\n"), true},
                   Dlc{"steam:482", std::string("Not owned"), false},
                   Dlc{"epic:483", std::string("Other store"), true},
                   Dlc{"steam:x", std::string("bad"), true},
                   Dlc{"steam:481", std::string("Again"), true}};
    request.achievements = {Achievement{"ACH_1", std::string("First"), std::nullopt, true, {}}};
    return request;
}

std::vector<PlannedFile> plan(const PrepareRequest &request) {
    return plan_files(request, request.target_dirs,
                      std::vector<bool>(request.achievements.size(), false), Log());
}

const PlannedFile *find(const std::vector<PlannedFile> &files, const std::string &path) {
    for (const PlannedFile &file : files) {
        if (file.rel_path == path) {
            return &file;
        }
    }
    return nullptr;
}

std::string user_of(const std::optional<StoreIdentity> &identity) {
    PrepareRequest request = inputs({""});
    request.store_identity = identity;
    request.language.reset();
    return user_ini(request);
}

}  // namespace

TEST_CASE(every_folder_gets_its_own_settings) {
    auto files = plan(inputs({"", "bin"}));
    REQUIRE(files.size() == 8);
    REQUIRE(find(files, "steam_settings/steam_appid.txt") != nullptr);
    CHECK(find(files, "steam_settings/steam_appid.txt")->text == "480\n");
    CHECK(find(files, "bin/steam_settings/achievements.json") != nullptr);
    REQUIRE(find(files, "bin/steam_settings/configs.user.ini") != nullptr);
    CHECK(find(files, "bin/steam_settings/configs.user.ini")->text ==
          "[user::general]\naccount_name=Ada\naccount_steamid=76561197960265733\nlanguage=german\n");
    for (const PlannedFile &file : files) {
        CHECK(file.text.find("[user::saves]") == std::string::npos);
    }
}

TEST_CASE(only_owned_steam_dlc_is_listed_and_names_are_cleaned) {
    CHECK(app_ini(inputs({""}).dlc) == "[app::dlcs]\nunlock_all=0\n481=Pack  One\n");
    CHECK(app_ini({}) == "[app::dlcs]\nunlock_all=0\n");
    CHECK(app_ini({Dlc{"steam:9", std::nullopt, true}}) == "[app::dlcs]\nunlock_all=0\n9=\n");
}

TEST_CASE(achievements_are_left_out_when_there_are_none) {
    PrepareRequest none = inputs({""});
    none.achievements.clear();
    auto files = plan(none);
    CHECK(files.size() == 3);
    CHECK(find(files, "steam_settings/achievements.json") == nullptr);
    CHECK(find(files, "steam_settings/stats.json") == nullptr);
}

TEST_CASE(app_ids_are_checked) {
    for (const char *bad : {"", "0", "000", "12345678901", "12a", "-1"}) {
        CHECK(!valid_app_id(bad));
    }
    CHECK(valid_app_id("1234567890"));
    CHECK(app_id_from_canonical("steam:123") == std::optional<std::string>("123"));
    CHECK(!app_id_from_canonical("epic:123"));
    CHECK(!app_id_from_canonical("local:abc"));
    CHECK(!app_id_from_canonical("123"));
    CHECK(!app_id_from_canonical("steam:"));
}

TEST_CASE(a_long_list_is_written_whole) {
    std::vector<Achievement> many;
    for (int n = 0; n < 3000; ++n) {
        many.push_back(Achievement{"A" + std::to_string(n), std::string("name"),
                                   std::string(400, 'd'), false, {}});
    }
    std::string text = achievements_json(many, {});
    CHECK(text.size() > 256 * 1024);
    CHECK(text.find("\n  {\n    \"name\": \"A0\"") != std::string::npos);
    auto parsed = nlohmann::json::parse(text);
    REQUIRE(parsed.size() == 3000);
    for (const auto &entry : parsed) {
        CHECK(entry["description"] == std::string(400, 'd'));
    }
}

TEST_CASE(achievements_json_is_byte_compatible) {
    std::vector<Achievement> one{
        Achievement{"ACH_1", std::string("First"), std::string("Do \"it\""), true, {}}};
    std::string expected =
        "[\n  {\n    \"name\": \"ACH_1\",\n    \"displayName\": \"First\",\n"
        "    \"description\": \"Do \\\"it\\\"\",\n    \"hidden\": \"1\",\n"
        "    \"icon\": \"achievement_images/0.png\",\n    \"icongray\": \"\"\n  }\n]";
    CHECK(achievements_json(one, {"achievement_images/0.png"}) == expected);
}

TEST_CASE(display_name_falls_back_to_the_api_name) {
    std::vector<Achievement> one{Achievement{"ACH_X", std::nullopt, std::nullopt, false, {}}};
    auto parsed = nlohmann::json::parse(achievements_json(one, {}));
    CHECK(parsed[0]["displayName"] == "ACH_X");
    CHECK(parsed[0]["description"] == "");
    CHECK(parsed[0]["hidden"] == "0");
    CHECK(parsed[0]["icon"] == "");
}

TEST_CASE(identity_falls_back_without_inventing_an_id) {
    CHECK(user_of(std::nullopt) == "[user::general]\nlanguage=english\n");
    CHECK(user_of(StoreIdentity{"epic", "76561197960265733", std::string("Ada")}) ==
          "[user::general]\nlanguage=english\n");
    CHECK(user_of(StoreIdentity{"steam", "76561197960265728", std::string("Ada")}) ==
          "[user::general]\nlanguage=english\n");
    CHECK(user_of(StoreIdentity{"steam", "abc", std::string("Ada")}) ==
          "[user::general]\nlanguage=english\n");
    CHECK(user_of(StoreIdentity{"steam", "99999999999999999999999", std::string("Ada")}) ==
          "[user::general]\nlanguage=english\n");
    CHECK(user_of(StoreIdentity{"steam", " 76561197960265733 ", std::nullopt}) ==
          "[user::general]\naccount_name=Player\naccount_steamid=76561197960265733\n"
          "language=english\n");
    CHECK(user_of(StoreIdentity{"steam", "76561202255233023", std::string("Max")})
              .find("account_steamid=76561202255233023\n") != std::string::npos);
    CHECK(user_of(StoreIdentity{"steam", "76561202255233024", std::string("Max")}) ==
          "[user::general]\nlanguage=english\n");
}

TEST_CASE(account_names_are_cleaned) {
    CHECK(clean_account_name("=[#;Bob\x07") == "Bob");
    CHECK(clean_account_name("  [ # Ann ") == "Ann");
    CHECK(clean_account_name("\xC2\xA0 Zo\xC3\xAB \xE3\x80\x80") == "Zo\xC3\xAB");
    std::string forty;
    for (int i = 0; i < 40; ++i) {
        forty += "\xC3\xA9";  // é, two bytes
    }
    std::string cut = clean_account_name(forty);
    CHECK(cut.size() == 64);
    CHECK(clean_account_name(std::string(31, 'a') + " b") == std::string(31, 'a'));
    CHECK(user_of(StoreIdentity{"steam", "76561197960265733", std::string("=;\n")})
              .find("account_name=Player\n") != std::string::npos);
    CHECK(clean("a\x7F" "b\xC2\x85" "c=d") == "abcd");
}

TEST_CASE(stats_are_written_only_when_there_are_some) {
    prepare_test::Captured log;
    CHECK(!stats_json({}, log.sink()));
    std::vector<Stat> stats{Stat{"KILLS", "INT", nlohmann::json(5)},
                            Stat{"SPEED", "float", nlohmann::json(1.5)},
                            Stat{"ODD", "string", nlohmann::json()},
                            Stat{"RATE", "avgrate", nlohmann::json()}};
    auto text = stats_json(stats, log.sink());
    REQUIRE(text.has_value());
    auto parsed = nlohmann::ordered_json::parse(*text);
    REQUIRE(parsed.size() == 3);
    CHECK(parsed[0].dump() == R"({"name":"KILLS","type":"int","default":"5","global":"0"})");
    CHECK(parsed[1]["default"] == "1.5");
    CHECK(parsed[2]["default"] == "0");
    CHECK(log.has("stat 2 skipped: unknown type"));
    CHECK(!stats_json({Stat{"ODD", "string", nlohmann::json()}}, log.sink()));
}

TEST_CASE(icon_file_names_keep_a_plain_extension) {
    CHECK(icon_file_name(0, "/m/ach.PNG") == "0.png");
    CHECK(icon_file_name(3, "C:\\m\\ach.jpeg") == "3.jpeg");
    CHECK(icon_file_name(1, "/m/weird.ext-long!") == "1");
    CHECK(icon_file_name(2, "/m/noext") == "2");
    CHECK(icon_file_name(4, "/m/.hidden") == "4");
    CHECK(icon_file_name(5, "/m/a.toolongext") == "5");
    CHECK(icon_file_name(6, "/m.d/file") == "6");
}

TEST_MAIN()

// The shape lapis-core asks of lapis-extension.json. Sizes and hashes are filled
// in by packaging, so only their form is checked.
#include <fstream>
#include <map>
#include <set>
#include <string>

#include "nlohmann/json.hpp"
#include "test_framework.hpp"

using Json = nlohmann::json;

namespace {

const std::string kDirectory = LAPIS_EMU_DIR;
const std::set<std::string> kLibraries = {"steam_api64.dll", "steam_api.dll", "libsteam_api.so"};

Json manifest()
{
    std::ifstream file(kDirectory + "/lapis-extension.json");
    REQUIRE(file.good());
    const Json parsed = Json::parse(file, nullptr, false);
    REQUIRE(parsed.is_object());
    return parsed;
}

std::set<std::string> listed_files(const Json &parsed)
{
    std::set<std::string> paths;
    for (const Json &file : parsed.at("files")) {
        CHECK(paths.insert(file.at("path").get<std::string>()).second);
        CHECK(file.at("size").is_number_unsigned());
        const std::string hash = file.at("blake3").get<std::string>();
        CHECK(hash.size() == 64 && hash.find_first_not_of("0123456789abcdefABCDEF") == std::string::npos);
    }
    return paths;
}

}  // namespace

TEST_CASE(it_is_an_overlay_that_may_write_game_files)
{
    const Json parsed = manifest();
    CHECK(parsed.value("schemaVersion", 0) == 1);
    CHECK(parsed.value("id", "") == "lapis-emu-steam");
    CHECK(parsed.value("version", "") == "0.1.0");
    CHECK(parsed.value("kind", "") == "Overlay");
    CHECK(!parsed.value("displayName", "").empty());
    CHECK(parsed.at("permissions") == Json::array({"gameFiles"}));
    for (const Json &capability : parsed.at("provides")) {
        CHECK(capability.get<std::string>().rfind("overlay:", 0) == 0);
    }
}

TEST_CASE(each_library_is_replaced_by_its_own_build)
{
    const Json parsed = manifest();
    const std::set<std::string> files = listed_files(parsed);
    std::map<std::string, std::string> replaced;
    for (const Json &rule : parsed.at("overlay").at("replace")) {
        const std::string source = rule.at("source").get<std::string>();
        CHECK(files.count(source) == 1);
        CHECK(replaced.emplace(rule.at("target").get<std::string>(), source).second);
    }
    std::map<std::string, std::string> expected;
    for (const std::string &name : kLibraries) expected[name] = "bin/" + name;
    CHECK(replaced == expected);
}

TEST_CASE(only_a_notice_is_added_beside_each_library)
{
    const Json parsed = manifest();
    const std::set<std::string> files = listed_files(parsed);
    std::set<std::string> beside;
    for (const Json &rule : parsed.at("overlay").at("add")) {
        // Never under steam_settings/, which the host writes itself.
        CHECK(rule.at("path") == "lapis-emu-steam.NOTICE.txt");
        CHECK(files.count(rule.at("source").get<std::string>()) == 1);
        CHECK(beside.insert(rule.at("beside").get<std::string>()).second);
    }
    CHECK(beside == kLibraries);
}

TEST_CASE(every_file_that_is_not_built_is_in_the_tree)
{
    for (const std::string &path : listed_files(manifest())) {
        if (path.rfind("bin/", 0) == 0) continue;
        CHECK(std::ifstream(kDirectory + "/" + path).good());
    }
}

TEST_MAIN()

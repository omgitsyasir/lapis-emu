// The shape lapis-core asks of the per-platform manifest templates (manifest schema version 2).
// lapis-extpack fills in files and platforms when it packs, so only the rest is checked.
#include <fstream>
#include <map>
#include <set>
#include <string>

#include "nlohmann/json.hpp"
#include "test_framework.hpp"

using Json = nlohmann::json;
using Replaced = std::map<std::string, std::string>;

namespace {

const std::string kDirectory = LAPIS_EMU_DIR;

struct Platform {
    std::string name;
    Replaced replaced;
};

// Written with value_type so that two pairs of string literals are not read as an iterator range.
const Platform kWindows = {"windows",
                           {Replaced::value_type{"steam_api64.dll", "bin/steam_api64.dll"},
                            Replaced::value_type{"steam_api.dll", "bin/steam_api.dll"}}};
const Platform kLinux = {"linux", {Replaced::value_type{"libsteam_api.so", "bin/libsteam_api.so"}}};

Json manifest(const Platform &platform)
{
    std::ifstream file(kDirectory + "/packaging/lapis-extension." + platform.name + ".json");
    REQUIRE(file.good());
    const Json parsed = Json::parse(file, nullptr, false);
    REQUIRE(parsed.is_object());
    return parsed;
}

std::set<std::string> libraries(const Platform &platform)
{
    std::set<std::string> names;
    for (const auto &entry : platform.replaced) names.insert(entry.first);
    return names;
}

}  // namespace

TEST_CASE(each_template_is_an_overlay_that_may_write_game_files)
{
    for (const Platform *platform : {&kWindows, &kLinux}) {
        const Json parsed = manifest(*platform);
        CHECK(parsed.value("schemaVersion", 0) == 2);
        CHECK(parsed.value("id", "") == "lapis-emu-steam");
        CHECK(parsed.value("version", "") == "0.2.0");
        CHECK(parsed.value("kind", "") == "Overlay");
        CHECK(!parsed.value("displayName", "").empty());
        CHECK(parsed.at("permissions") == Json::array({"gameFiles"}));
        CHECK(!parsed.at("provides").empty());
        for (const Json &capability : parsed.at("provides")) {
            CHECK(capability.get<std::string>().rfind("overlay:", 0) == 0);
        }
    }
}

TEST_CASE(the_templates_share_an_id_and_a_version)
{
    const Json windows = manifest(kWindows);
    const Json linux_ = manifest(kLinux);
    CHECK(windows.at("id") == linux_.at("id"));
    CHECK(windows.at("version") == linux_.at("version"));
}

TEST_CASE(each_template_targets_one_platform)
{
    CHECK(manifest(kWindows).at("platforms") == Json::array({"windows"}));
    CHECK(manifest(kLinux).at("platforms") == Json::array({"linux"}));
}

TEST_CASE(packaging_fills_in_what_a_template_leaves_out)
{
    for (const Platform *platform : {&kWindows, &kLinux}) {
        const Json parsed = manifest(*platform);
        for (const char *key : {"files", "entryPoints"}) {
            CHECK(!parsed.contains(key));
        }
    }
}

// publisherKey and signature were removed in manifest schema version 2 (decision D1).
TEST_CASE(no_template_carries_a_signature)
{
    for (const Platform *platform : {&kWindows, &kLinux}) {
        const Json parsed = manifest(*platform);
        for (const char *key : {"publisherKey", "signature"}) {
            CHECK(!parsed.contains(key));
        }
    }
}

TEST_CASE(each_library_is_replaced_by_its_own_build)
{
    for (const Platform *platform : {&kWindows, &kLinux}) {
        const Json parsed = manifest(*platform);
        Replaced replaced;
        for (const Json &rule : parsed.at("overlay").at("replace")) {
            CHECK(replaced.emplace(rule.at("target").get<std::string>(), rule.at("source").get<std::string>()).second);
        }
        CHECK(replaced == platform->replaced);
    }
}

TEST_CASE(only_a_notice_is_added_beside_each_library)
{
    for (const Platform *platform : {&kWindows, &kLinux}) {
        const Json parsed = manifest(*platform);
        std::set<std::string> beside;
        for (const Json &rule : parsed.at("overlay").at("add")) {
            // Never under steam_settings/, which the host writes itself.
            CHECK(rule.at("path") == "lapis-emu-steam.NOTICE.txt");
            CHECK(rule.at("source") == "NOTICE.txt");
            CHECK(beside.insert(rule.at("beside").get<std::string>()).second);
        }
        CHECK(beside == libraries(*platform));
    }
}

TEST_CASE(every_file_that_is_not_built_is_in_the_tree)
{
    std::set<std::string> sources = {"LICENSE", "CREDITS.md"};
    for (const Platform *platform : {&kWindows, &kLinux}) {
        const Json parsed = manifest(*platform);
        for (const Json &rule : parsed.at("overlay").at("replace")) sources.insert(rule.at("source").get<std::string>());
        for (const Json &rule : parsed.at("overlay").at("add")) sources.insert(rule.at("source").get<std::string>());
    }
    for (const std::string &path : sources) {
        if (path.rfind("bin/", 0) == 0) continue;
        CHECK(std::ifstream(kDirectory + "/" + path).good());
    }
}

TEST_MAIN()

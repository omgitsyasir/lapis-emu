// The shape lapis-core asks of the per-platform manifest templates (manifest schema version 2).
// lapis-extpack fills in files and platforms when it packs, so only the rest is checked.
#include <algorithm>
#include <fstream>
#include <set>
#include <string>
#include <tuple>
#include <vector>

#include "nlohmann/json.hpp"
#include "test_framework.hpp"

using Json = nlohmann::json;

namespace {

const std::string kDirectory = LAPIS_EMU_DIR;

// A replace rule; an empty arch means the rule has no arch member.
struct Rule {
    std::string target;
    std::string source;
    std::string arch;
    bool operator<(const Rule &other) const
    {
        return std::tie(target, source, arch) < std::tie(other.target, other.source, other.arch);
    }
    bool operator==(const Rule &other) const
    {
        return std::tie(target, source, arch) == std::tie(other.target, other.source, other.arch);
    }
};

struct Platform {
    std::string name;
    std::vector<Rule> rules;  // sorted
    std::string entry_point;
};

const Platform kWindows = {"windows",
                           {{"steam_api.dll", "bin/steam_api.dll", ""},
                            {"steam_api64.dll", "bin/steam_api64.dll", ""}},
                           "bin/lapis-emu-prepare.exe"};
const Platform kLinux = {"linux",
                         {{"libsteam_api.so", "bin/x64/libsteam_api.so", "x86_64"},
                          {"libsteam_api.so", "bin/x86/libsteam_api.so", "x86"}},
                         "bin/lapis-emu-prepare"};

Json manifest(const Platform &platform)
{
    std::ifstream file(kDirectory + "/packaging/lapis-extension." + platform.name + ".json");
    REQUIRE(file.good());
    const Json parsed = Json::parse(file, nullptr, false);
    REQUIRE(parsed.is_object());
    return parsed;
}

std::vector<Rule> rules_of(const Json &parsed)
{
    std::vector<Rule> rules;
    for (const Json &rule : parsed.at("overlay").at("replace")) {
        rules.push_back({rule.at("target").get<std::string>(), rule.at("source").get<std::string>(),
                         rule.value("arch", "")});
    }
    std::sort(rules.begin(), rules.end());
    return rules;
}

std::string lower(std::string text)
{
    for (char &c : text) c = (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
    return text;
}

}  // namespace

TEST_CASE(each_template_is_an_overlay_that_may_write_game_files)
{
    for (const Platform *platform : {&kWindows, &kLinux}) {
        const Json parsed = manifest(*platform);
        CHECK(parsed.value("schemaVersion", 0) == 2);
        CHECK(parsed.value("id", "") == "lapis-emu-steam");
        CHECK(parsed.value("version", "") == "0.3.0");
        CHECK(parsed.value("kind", "") == "Overlay");
        CHECK(!parsed.value("displayName", "").empty());
        CHECK(parsed.value("displayName", "").find("64-bit") == std::string::npos);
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
        CHECK(!manifest(*platform).contains("files"));
    }
}

TEST_CASE(each_template_declares_its_prepare_program)
{
    for (const Platform *platform : {&kWindows, &kLinux}) {
        const Json parsed = manifest(*platform);
        CHECK(parsed.at("entryPoints") == Json::array({platform->entry_point}));
        CHECK(parsed.at("overlay").value("prepare", false) == true);
        REQUIRE(parsed.at("overlay").contains("prepareOptional"));
        CHECK(parsed.at("overlay").at("prepareOptional") == false);
    }
}

// Core defaults a missing role to patch, and hosts bind only role emulator; emulates names the
// canonical-id namespace (steam:<appId>) the launcher reads the app id from. v0.3.0-beta.1 shipped
// without either, so both are required here.
TEST_CASE(each_template_is_the_steam_emulator)
{
    for (const Platform *platform : {&kWindows, &kLinux}) {
        const Json parsed = manifest(*platform);
        const Json &overlay = parsed.at("overlay");
        REQUIRE(overlay.contains("role"));
        REQUIRE(overlay.contains("emulates"));
        CHECK(overlay.at("role") == "emulator");
        CHECK(overlay.at("emulates") == "steam");
        // Core's rule for emulates: ^[a-z0-9-]{1,64}$.
        const std::string emulates = overlay.at("emulates").get<std::string>();
        CHECK(!emulates.empty() && emulates.size() <= 64);
        CHECK(std::all_of(emulates.begin(), emulates.end(),
                          [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; }));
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
        CHECK(rules_of(manifest(*platform)) == platform->rules);
    }
}

TEST_CASE(a_target_has_rules_all_with_arch_or_none)
{
    const std::set<std::string> arches = {"x86", "x86_64", "arm64"};
    for (const Platform *platform : {&kWindows, &kLinux}) {
        std::set<std::string> with_arch;
        std::set<std::string> without_arch;
        std::set<std::pair<std::string, std::string>> seen;
        for (const Rule &rule : rules_of(manifest(*platform))) {
            (rule.arch.empty() ? without_arch : with_arch).insert(lower(rule.target));
            CHECK(seen.emplace(lower(rule.target), rule.arch).second);
            CHECK(rule.arch.empty() || arches.count(rule.arch) == 1);
        }
        for (const std::string &target : with_arch) {
            CHECK(without_arch.count(target) == 0);
        }
    }
}

TEST_CASE(only_a_notice_is_added_beside_each_library)
{
    for (const Platform *platform : {&kWindows, &kLinux}) {
        const Json parsed = manifest(*platform);
        std::set<std::string> beside;
        for (const Json &rule : parsed.at("overlay").at("add")) {
            // Never under steam_settings/: the pack's prepare program writes those.
            CHECK(rule.at("path") == "lapis-emu-steam.NOTICE.txt");
            CHECK(rule.at("source") == "NOTICE.txt");
            CHECK(beside.insert(rule.at("beside").get<std::string>()).second);
        }
        std::set<std::string> targets;
        for (const Rule &rule : platform->rules) targets.insert(rule.target);
        CHECK(beside == targets);
    }
}

TEST_CASE(every_file_that_is_not_built_is_in_the_tree)
{
    std::set<std::string> sources = {"LICENSE", "CREDITS.md"};
    for (const Platform *platform : {&kWindows, &kLinux}) {
        const Json parsed = manifest(*platform);
        for (const Json &rule : parsed.at("overlay").at("replace")) sources.insert(rule.at("source").get<std::string>());
        for (const Json &rule : parsed.at("overlay").at("add")) sources.insert(rule.at("source").get<std::string>());
        for (const Json &entry : parsed.at("entryPoints")) sources.insert(entry.get<std::string>());
    }
    for (const std::string &path : sources) {
        if (path.rfind("bin/", 0) == 0) continue;
        CHECK(std::ifstream(kDirectory + "/" + path).good());
    }
}

TEST_MAIN()

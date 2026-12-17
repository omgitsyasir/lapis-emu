// run_prepare into a real staging folder: the files, their bytes, and the size limits.
#include <set>
#include <string>
#include <variant>

#include "prepare.hpp"
#include "prepare_test_support.hpp"
#include "test_framework.hpp"

using namespace lapis_prepare;
using prepare_test::TempDir;
namespace fs = std::filesystem;

namespace {

std::string lower(std::string text) {
    for (char &c : text) {
        c = (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
    }
    return text;
}

bool under_a_target(const std::string &path, const std::vector<std::string> &dirs) {
    for (const std::string &dir : dirs) {
        if (dir.empty() || lower(path).rfind(lower(dir) + "/", 0) == 0) {
            return true;
        }
    }
    return false;
}

}  // namespace

TEST_CASE(the_files_are_written_as_listed) {
    TempDir staging("stage");
    TempDir install("install");
    PrepareRequest request = prepare_test::request_into(staging.utf8());
    request.install_dir = install.utf8();
    request.target_dirs = {"", "Engine/Binaries/Win64", "engine/binaries/win64"};
    request.language = "pt-BR";
    request.store_identity = StoreIdentity{"steam", "76561197960265733", std::string("Ada")};
    request.dlc = {Dlc{"steam:71", std::string("Extra"), true}};
    request.achievements = {Achievement{"A", std::string("One"), std::nullopt, false, {}}};
    request.stats = {Stat{"S", "int", nlohmann::json()}};
    prepare_test::Captured log;
    auto result = run_prepare(request, log.sink());
    auto *files = std::get_if<std::vector<std::string>>(&result);
    REQUIRE(files != nullptr);
    CHECK(files->size() == 10);
    std::set<std::string> unique;
    for (const std::string &path : *files) {
        CHECK(unique.insert(lower(path)).second);
        CHECK(under_a_target(path, {"", "Engine/Binaries/Win64"}));
        CHECK(fs::is_regular_file(staging.path() / fs::u8path(path)));
    }
    CHECK(unique.size() == prepare_test::files_below(staging.path()).size());
    const fs::path settings = staging.path() / "Engine/Binaries/Win64/steam_settings";
    CHECK(prepare_test::read_bytes(settings / "steam_appid.txt") == "70\n");
    CHECK(prepare_test::read_bytes(settings / "configs.user.ini") ==
          "[user::general]\naccount_name=Ada\naccount_steamid=76561197960265733\n"
          "language=brazilian\n");
    CHECK(prepare_test::read_bytes(settings / "configs.app.ini") ==
          "[app::dlcs]\nunlock_all=0\n71=Extra\n");
    std::string achievements = prepare_test::read_bytes(settings / "achievements.json");
    CHECK(achievements.find('\r') == std::string::npos);
    CHECK(achievements.back() == ']');
    CHECK(fs::is_regular_file(staging.path() / "steam_settings/stats.json"));
    CHECK(log.has("wrote 10 files in 2 folders for steam:70"));
    CHECK(prepare_test::is_empty_dir(install.path()));
}

TEST_CASE(result_too_large_writes_nothing) {
    TempDir staging("large");
    PrepareRequest request = prepare_test::request_into(staging.utf8());
    request.target_dirs.clear();
    for (int i = 0; i < 6000; ++i) {
        request.target_dirs.push_back("d" + std::to_string(i) + "/" + std::string(190, 'x'));
    }
    auto result = run_prepare(request, Log());
    auto *error = std::get_if<PrepareError>(&result);
    REQUIRE(error != nullptr);
    CHECK(error->code == "emulator.result_too_large");
    CHECK(error->rpc_code == -32000);
    CHECK(!error->retryable);
    CHECK(prepare_test::is_empty_dir(staging.path()));
}

TEST_CASE(a_file_in_the_way_of_a_folder_is_refused) {
    TempDir staging("blocked");
    // A file where the steam_settings folder should go.
    prepare_test::write_bytes(staging.path() / "bin", "x");
    PrepareRequest request = prepare_test::request_into(staging.utf8());
    request.target_dirs = {"bin"};
    auto result = run_prepare(request, Log());
    auto *error = std::get_if<PrepareError>(&result);
    REQUIRE(error != nullptr);
    CHECK(error->code == "emulator.unsafe_path");
    CHECK(prepare_test::read_bytes(staging.path() / "bin") == "x");
}

TEST_CASE(a_changed_store_id_replaces_the_old_one) {
    TempDir staging("identity");
    PrepareRequest request = prepare_test::request_into(staging.utf8());
    request.target_dirs = {"", "bin"};
    // The first file is the longer one, so a write that does not truncate leaves bytes behind.
    for (const StoreIdentity &identity :
         {StoreIdentity{"steam", "76561197960265733", std::string("Adeline")},
          StoreIdentity{"steam", "76561197960265734", std::string("Ada")}}) {
        request.store_identity = identity;
        auto result = run_prepare(request, Log());
        REQUIRE(std::get_if<std::vector<std::string>>(&result) != nullptr);
    }
    for (const char *folder : {"steam_settings", "bin/steam_settings"}) {
        CHECK(prepare_test::read_bytes(staging.path() / folder / "configs.user.ini") ==
              "[user::general]\naccount_name=Ada\naccount_steamid=76561197960265734\n"
              "language=english\n");
    }
}

TEST_MAIN()

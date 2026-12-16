// Target folder checks, staging checks and links: nothing is written outside stagingDir.
#include <string>
#include <variant>

#include "paths.hpp"
#include "prepare.hpp"
#include "prepare_test_support.hpp"
#include "test_framework.hpp"

using namespace lapis_prepare;
using prepare_test::TempDir;

namespace {

std::string error_code_of(const std::variant<std::vector<std::string>, PrepareError> &result) {
    auto *error = std::get_if<PrepareError>(&result);
    return error ? error->code : std::string();
}

}  // namespace

TEST_CASE(safe_target_dirs_are_accepted) {
    for (const char *dir : {"", "bin", "a/b/c", "Engine/Binaries/Win64", "x.lapis-vanilla", "console",
                            "com10", "lpt0", "a.b"}) {
        CHECK(is_safe_target_dir(dir));
    }
}

TEST_CASE(unsafe_target_dirs_are_refused) {
    for (const char *dir : {"..", "../x", "a/../b", "a/./b", ".", "/abs", "a/", "a//b", "a\\b",
                            "C:/x", "c:x", ".lapis-vanilla", ".LAPIS-VANILLA/x", "a\nb", "a\x7f",
                            "bin.", "bin ", "a/b./c", "CON", "nul.txt", "x/Com1", "lpt9.log",
                            "aux .x"}) {
        CHECK(!is_safe_target_dir(dir));
    }
}

TEST_CASE(dirs_are_deduped_ignoring_case) {
    auto dirs = dedupe_dirs({"Bin", "", "bin", "BIN/x", "bin/X"});
    REQUIRE(dirs.size() == 3);
    CHECK(dirs[0] == "Bin");
    CHECK(dirs[1] == "");
    CHECK(dirs[2] == "BIN/x");
}

TEST_CASE(is_within_compares_components) {
    TempDir temp("within");
    auto root = temp.path();
    CHECK(is_within(root, root));
    CHECK(is_within(root, root / "a"));
    CHECK(!is_within(root, root / ".." / "x"));
    CHECK(!is_within(root / "ab", root / "a"));
    CHECK(!is_within(root / "a", root / "ab"));
    CHECK(!is_within(root / "a", root));
}

TEST_CASE(an_unsafe_target_dir_writes_nothing) {
    TempDir staging("unsafe");
    auto request = prepare_test::request_into(staging.utf8());
    request.target_dirs = {"bin", "../escape"};
    auto result = run_prepare(request, Log());
    CHECK(error_code_of(result) == "emulator.unsafe_path");
    CHECK(prepare_test::is_empty_dir(staging.path()));
}

TEST_CASE(staging_must_be_an_absolute_existing_folder) {
    TempDir temp("staging");
    auto relative = prepare_test::request_into("relative/staging");
    CHECK(error_code_of(run_prepare(relative, Log())) == "emulator.unsafe_path");
    auto missing = prepare_test::request_into((temp.path() / "missing").u8string());
    CHECK(error_code_of(run_prepare(missing, Log())) == "emulator.unsafe_path");
    prepare_test::write_bytes(temp.path() / "file", "x");
    auto file = prepare_test::request_into((temp.path() / "file").u8string());
    CHECK(error_code_of(run_prepare(file, Log())) == "emulator.unsafe_path");
}

TEST_CASE(staging_inside_the_install_is_refused) {
    TempDir install("install");
    std::filesystem::create_directories(install.path() / "stage");
    auto request = prepare_test::request_into((install.path() / "stage").u8string());
    request.install_dir = install.utf8();
    CHECK(error_code_of(run_prepare(request, Log())) == "emulator.unsafe_path");
    CHECK(prepare_test::is_empty_dir(install.path() / "stage"));
    request.staging_dir = install.utf8();
    CHECK(error_code_of(run_prepare(request, Log())) == "emulator.unsafe_path");
    request.install_dir = (install.path() / "stage").u8string();
    request.staging_dir = install.utf8();
    auto beside = run_prepare(request, Log());
    CHECK(std::holds_alternative<std::vector<std::string>>(beside));
}

TEST_CASE(no_target_dirs_is_an_empty_success) {
    TempDir staging("none");
    auto request = prepare_test::request_into(staging.utf8());
    request.target_dirs.clear();
    auto result = run_prepare(request, Log());
    auto *files = std::get_if<std::vector<std::string>>(&result);
    REQUIRE(files != nullptr);
    CHECK(files->empty());
    CHECK(prepare_test::is_empty_dir(staging.path()));
}

TEST_CASE(an_invalid_app_id_writes_nothing) {
    TempDir staging("appid");
    auto request = prepare_test::request_into(staging.utf8());
    request.canonical_id = "steam:0";
    CHECK(error_code_of(run_prepare(request, Log())) == "emulator.invalid_app_id");
    CHECK(prepare_test::is_empty_dir(staging.path()));
}

TEST_CASE(a_path_over_240_bytes_writes_nothing) {
    TempDir staging("long");
    auto request = prepare_test::request_into(staging.utf8());
    request.target_dirs = {std::string(230, 'd')};  // + "/steam_settings/..." is over 240
    CHECK(error_code_of(run_prepare(request, Log())) == "emulator.unsafe_path");
    CHECK(prepare_test::is_empty_dir(staging.path()));
}

#ifndef _WIN32
TEST_CASE(a_link_in_staging_is_not_followed) {
    TempDir staging("link");
    TempDir outside("outside");
    std::filesystem::create_directory_symlink(outside.path(), staging.path() / "bin");
    auto request = prepare_test::request_into(staging.utf8());
    request.target_dirs = {"bin"};
    CHECK(error_code_of(run_prepare(request, Log())) == "emulator.unsafe_path");
    CHECK(prepare_test::is_empty_dir(outside.path()));

    std::filesystem::create_directories(staging.path() / "steam_settings");
    std::filesystem::create_symlink(outside.path() / "target.txt",
                                    staging.path() / "steam_settings" / "steam_appid.txt");
    request.target_dirs = {""};
    CHECK(error_code_of(run_prepare(request, Log())) == "emulator.unsafe_path");
    CHECK(prepare_test::is_empty_dir(outside.path()));
}
#endif

TEST_MAIN()

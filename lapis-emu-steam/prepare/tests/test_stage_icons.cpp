// Achievement icons: copied when usable, left out (never an error) when not, and dropped when
// the file list would pass the 1 MiB line limit.
#include <string>
#include <variant>

#include "prepare.hpp"
#include "prepare_test_support.hpp"
#include "test_framework.hpp"

using namespace lapis_prepare;
using prepare_test::TempDir;
namespace fs = std::filesystem;

namespace {

const std::string kPng = std::string("\x89PNG\r\n\x1a\n", 8) + "icon";

std::vector<std::string> files_of(const PrepareRequest &request, prepare_test::Captured &log) {
    auto result = run_prepare(request, log.sink());
    auto *files = std::get_if<std::vector<std::string>>(&result);
    REQUIRE(files != nullptr);
    return *files;
}

Achievement with_icon(const std::string &name, std::optional<std::string> icon) {
    return Achievement{name, std::nullopt, std::nullopt, false, std::move(icon)};
}

}  // namespace

TEST_CASE(a_usable_icon_is_copied) {
    TempDir staging("icons");
    TempDir media("media");
    prepare_test::write_bytes(media.path() / "ach.PNG", kPng);
    prepare_test::write_bytes(media.path() / "weird.ext-long!", kPng);
    PrepareRequest request = prepare_test::request_into(staging.utf8());
    request.target_dirs = {"", "bin"};
    request.achievements = {with_icon("A", (media.path() / "ach.PNG").u8string()),
                            with_icon("B", (media.path() / "weird.ext-long!").u8string())};
    prepare_test::Captured log;
    auto files = files_of(request, log);
    CHECK(files.size() == 12);
    const fs::path settings = staging.path() / "bin/steam_settings";
    CHECK(prepare_test::read_bytes(settings / "achievement_images/0.png") == kPng);
    CHECK(prepare_test::read_bytes(settings / "achievement_images/1") == kPng);
    CHECK(fs::is_regular_file(staging.path() / "steam_settings/achievement_images/0.png"));
    auto list = nlohmann::json::parse(prepare_test::read_bytes(settings / "achievements.json"));
    CHECK(list[0]["icon"] == "achievement_images/0.png");
    CHECK(list[1]["icon"] == "achievement_images/1");
    CHECK(list[0]["icongray"] == "");
}

TEST_CASE(an_unusable_icon_is_left_out) {
    TempDir staging("noicons");
    TempDir media("media");
    PrepareRequest request = prepare_test::request_into(staging.utf8());
    request.achievements = {with_icon("MISSING", (media.path() / "gone.png").u8string()),
                            with_icon("FOLDER", media.utf8()),
                            with_icon("RELATIVE", std::string("media/ach.png")),
                            with_icon("EMPTY", std::string()), with_icon("NONE", std::nullopt)};
    prepare_test::Captured log;
    auto files = files_of(request, log);
    CHECK(files.size() == 4);
    CHECK(!fs::exists(staging.path() / "steam_settings/achievement_images"));
    auto list = nlohmann::json::parse(
        prepare_test::read_bytes(staging.path() / "steam_settings/achievements.json"));
    REQUIRE(list.size() == 5);
    for (const auto &entry : list) {
        CHECK(entry["icon"] == "");
    }
}

TEST_CASE(icons_are_dropped_when_the_list_would_be_too_long) {
    TempDir staging("many");
    TempDir media("media");
    prepare_test::write_bytes(media.path() / "a.png", kPng);
    PrepareRequest request = prepare_test::request_into(staging.utf8());
    request.target_dirs = {"d0", "d1", "d2", "d3", "d4", "d5", "d6", "d7"};
    for (int i = 0; i < 12000; ++i) {
        request.achievements.push_back(
            with_icon("A" + std::to_string(i), (media.path() / "a.png").u8string()));
    }
    prepare_test::Captured log;
    auto files = files_of(request, log);
    CHECK(files.size() == 32);
    CHECK(log.has("icons left out: the file list would exceed 1 MiB"));
    CHECK(!fs::exists(staging.path() / "d0/steam_settings/achievement_images"));
    auto list = nlohmann::json::parse(
        prepare_test::read_bytes(staging.path() / "d7/steam_settings/achievements.json"));
    REQUIRE(list.size() == 12000);
    CHECK(list[11999]["icon"] == "");
}

TEST_MAIN()

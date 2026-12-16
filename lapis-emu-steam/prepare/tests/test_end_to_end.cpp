// Runs the built program (argv[1]) on the vendored sidecar/prepare fixtures and checks the one
// stdout line, the staged files and that nothing reaches installDir or stderr's secrets.
#include <cstdlib>
#include <set>
#include <string>

#ifndef _WIN32
#include <sys/wait.h>
#endif

#include "prepare_test_support.hpp"
#include "test_framework.hpp"

using json = nlohmann::json;
using prepare_test::TempDir;
namespace fs = std::filesystem;

namespace {

std::string g_program;

struct Run {
    int exit_code;
    std::string out;
    std::string err;
};

Run run_program(const std::string &input) {
    TempDir io("io");
    fs::path in = io.path() / "in.txt";
    fs::path out = io.path() / "out.txt";
    fs::path err = io.path() / "err.txt";
    prepare_test::write_bytes(in, input);
    std::string command = "\"" + g_program + "\" < \"" + in.string() + "\" > \"" + out.string() +
                          "\" 2> \"" + err.string() + "\"";
#ifdef _WIN32
    command = "\"" + command + "\"";  // cmd.exe strips one pair of outer quotes
#endif
    int status = std::system(command.c_str());
#ifndef _WIN32
    status = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
    return {status, prepare_test::read_bytes(out), prepare_test::read_bytes(err)};
}

json fixture_send(const char *name) {
    json fixture = prepare_test::load_json(std::string(LAPIS_PREPARE_FIXTURES_DIR) + "/" + name);
    return fixture["exchange"][0]["send"];
}

// The response of one request, checked to be exactly one line with id 1.
json respond(const json &request, Run &run) {
    run = run_program(request.dump() + "\n");
    CHECK(run.exit_code == 0);
    REQUIRE(!run.out.empty() && run.out.back() == '\n');
    CHECK(run.out.find('\n') == run.out.size() - 1);
    json response = json::parse(run.out);
    CHECK(response["jsonrpc"] == "2.0");
    CHECK(response["id"] == 1);
    return response;
}

std::string lower(std::string text) {
    for (char &c : text) {
        c = (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
    }
    return text;
}

// The prepare Rules: under a target folder, a regular file in staging, unique ignoring case.
void check_rules(const json &files, const json &target_dirs, const fs::path &staging) {
    std::set<std::string> seen;
    for (const auto &file : files) {
        std::string path = file.get<std::string>();
        CHECK(seen.insert(lower(path)).second);
        CHECK(path.find("..") == std::string::npos && path.front() != '/');
        bool under = false;
        for (const auto &dir : target_dirs) {
            std::string d = lower(dir.get<std::string>());
            under = under || d.empty() || lower(path).rfind(d + "/", 0) == 0;
        }
        CHECK(under);
        fs::path full = staging / fs::u8path(path);
        CHECK(fs::is_regular_file(fs::symlink_status(full)));
    }
}

}  // namespace

TEST_CASE(the_ok_fixture_is_prepared) {
    TempDir staging("e2e-ok");
    TempDir install("e2e-install");
    json request = fixture_send("ok.json");
    request["params"]["stagingDir"] = staging.utf8();
    request["params"]["installDir"] = install.utf8();
    Run run;
    json response = respond(request, run);
    REQUIRE(response.contains("result"));
    json files = response["result"]["files"];
    std::set<std::string> expected;
    for (const char *dir : {"", "bin/"}) {
        for (const char *name : {"steam_appid.txt", "configs.user.ini", "configs.app.ini",
                                 "achievements.json"}) {
            expected.insert(std::string(dir) + "steam_settings/" + name);
        }
    }
    std::set<std::string> got;
    for (const auto &file : files) {
        got.insert(file.get<std::string>());
    }
    CHECK(got == expected);
    CHECK(files.size() == 8);
    check_rules(files, request["params"]["targetDirs"], staging.path());
    const fs::path settings = staging.path() / "bin/steam_settings";
    CHECK(prepare_test::read_bytes(settings / "steam_appid.txt") == "70\n");
    CHECK(prepare_test::read_bytes(settings / "configs.user.ini") ==
          "[user::general]\naccount_name=Player\naccount_steamid=76561198000000000\n"
          "language=english\n");
    CHECK(prepare_test::read_bytes(settings / "configs.app.ini") ==
          "[app::dlcs]\nunlock_all=0\n323130=Soundtrack\n");
    json list = json::parse(prepare_test::read_bytes(settings / "achievements.json"));
    REQUIRE(list.size() == 2);
    CHECK(list[0]["name"] == "ACH_WIN" && list[0]["hidden"] == "0" && list[0]["icon"] == "");
    CHECK(list[1]["name"] == "ACH_SECRET" && list[1]["hidden"] == "1");
    CHECK(prepare_test::is_empty_dir(install.path()));
    CHECK(run.err.find("76561198000000000") == std::string::npos);
    CHECK(run.err.find("Player") == std::string::npos);
    CHECK(run.err.find("lapis-emu-prepare: wrote 8 files") != std::string::npos);
}

TEST_CASE(the_error_fixture_request_is_prepared_too) {
    // Its expected error is lapis-core's generic example; test_request compares the shape.
    TempDir staging("e2e-error");
    TempDir install("e2e-install");
    json request = fixture_send("error.json");
    request["params"]["stagingDir"] = staging.utf8();
    request["params"]["installDir"] = install.utf8();
    Run run;
    json response = respond(request, run);
    REQUIRE(response.contains("result"));
    json files = response["result"]["files"];
    CHECK(files.size() == 3);
    check_rules(files, request["params"]["targetDirs"], staging.path());
    CHECK(prepare_test::read_bytes(staging.path() / "steam_settings/configs.user.ini") ==
          "[user::general]\nlanguage=english\n");
    CHECK(prepare_test::is_empty_dir(install.path()));
}

TEST_CASE(a_bad_app_id_answers_an_error_and_writes_nothing) {
    TempDir staging("e2e-bad");
    json request = fixture_send("ok.json");
    request["params"]["stagingDir"] = staging.utf8();
    request["params"]["canonicalId"] = "steam:abc";
    Run run;
    json response = respond(request, run);
    REQUIRE(response.contains("error"));
    CHECK(response["error"]["data"]["code"] == "emulator.invalid_app_id");
    CHECK(prepare_test::is_empty_dir(staging.path()));
    CHECK(run.err.find("76561198000000000") == std::string::npos);
}

TEST_CASE(an_empty_stdin_is_a_parse_error) {
    Run run;
    json response = respond(json(), run);  // "null\n" is not an object either
    CHECK(response["error"]["data"]["code"] == "emulator.parse_error");
    run = run_program("");
    CHECK(run.exit_code == 0);
    REQUIRE(!run.out.empty() && run.out.back() == '\n');
    CHECK(json::parse(run.out)["error"]["data"]["code"] == "emulator.parse_error");
}

TEST_CASE(a_crlf_request_line_is_read) {
    TempDir staging("e2e-crlf");
    json request = fixture_send("error.json");
    request["params"]["stagingDir"] = staging.utf8();
    request["params"]["installDir"] = nullptr;
    Run run = run_program(request.dump() + "\r\n");
    CHECK(run.exit_code == 0);
    CHECK(json::parse(run.out).contains("result"));
}

int main(int argc, char **argv) {
    if (argc < 2) {
        std::printf("usage: test_end_to_end <lapis-emu-prepare>\n");
        return 2;
    }
    g_program = fs::absolute(argv[1]).string();
    return ::testing::run_all();
}

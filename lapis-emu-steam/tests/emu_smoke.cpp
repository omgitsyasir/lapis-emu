// Loads a built emulator library and drives it as a game would, against a mock
// engine. It also checks that the library still exports what exports.txt lists.
//
//   emu_smoke <library> <exports.txt> <work folder> [--offline]
//
// The library is copied into the work folder, whose settings keep the emulator's
// saves there too.
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#include "emu_library.hpp"
#include "lapis_harness.hpp"

using namespace emu;
using namespace harness;
namespace fs = std::filesystem;

namespace {

constexpr std::uint64_t kSteamId = 76561198000000001ULL;

// The flat API's types: steam_bool is unsigned, and x86 uses cdecl throughout.
struct Api {
    unsigned (*init)();
    void (*shutdown)();
    void (*run_callbacks)();
    void *(*user)();
    void *(*friends)();
    void *(*stats)();
    std::uint64_t (*steam_id)(void *);
    const char *(*persona_name)(void *);
    unsigned (*set_presence)(void *, const char *, const char *);
    unsigned (*set_achievement)(void *, const char *);
    unsigned (*get_achievement)(void *, const char *, bool *);
    unsigned (*progress)(void *, const char *, std::uint32_t, std::uint32_t);
    unsigned (*store_stats)(void *);
    unsigned (*set_stat_int)(void *, const char *, std::int32_t);
    unsigned (*set_stat_float)(void *, const char *, float);
    unsigned (*reset_stats)(void *, bool);
    // Manual dispatch, which lets the test see the callbacks a game would get.
    std::int32_t (*pipe)();
    void (*dispatch_init)();
    void (*run_frame)(std::int32_t);
    unsigned (*next_callback)(std::int32_t, void *);
    void (*free_callback)(std::int32_t);
};

// CallbackMsg_t, and UserAchievementStored_t as far as its name.
struct Callback {
    std::int32_t user;
    int id;
    const std::uint8_t *data;
    int size;
};
constexpr int kAchievementStored = 1103;
constexpr std::size_t kStoredName = 9;  // after the game id and the group flag

Api resolve_api(void *library)
{
    Api api{};
    resolve(library, "SteamAPI_Init", api.init);
    resolve(library, "SteamAPI_Shutdown", api.shutdown);
    resolve(library, "SteamAPI_RunCallbacks", api.run_callbacks);
    resolve(library, "SteamAPI_SteamUser_v023", api.user);
    resolve(library, "SteamAPI_SteamFriends_v018", api.friends);
    resolve(library, "SteamAPI_SteamUserStats_v013", api.stats);
    resolve(library, "SteamAPI_ISteamUser_GetSteamID", api.steam_id);
    resolve(library, "SteamAPI_ISteamFriends_GetPersonaName", api.persona_name);
    resolve(library, "SteamAPI_ISteamFriends_SetRichPresence", api.set_presence);
    resolve(library, "SteamAPI_ISteamUserStats_SetAchievement", api.set_achievement);
    resolve(library, "SteamAPI_ISteamUserStats_GetAchievement", api.get_achievement);
    resolve(library, "SteamAPI_ISteamUserStats_IndicateAchievementProgress", api.progress);
    resolve(library, "SteamAPI_ISteamUserStats_StoreStats", api.store_stats);
    resolve(library, "SteamAPI_ISteamUserStats_SetStatInt32", api.set_stat_int);
    resolve(library, "SteamAPI_ISteamUserStats_SetStatFloat", api.set_stat_float);
    resolve(library, "SteamAPI_ISteamUserStats_ResetAllStats", api.reset_stats);
    resolve(library, "SteamAPI_GetHSteamPipe", api.pipe);
    resolve(library, "SteamAPI_ManualDispatch_Init", api.dispatch_init);
    resolve(library, "SteamAPI_ManualDispatch_RunFrame", api.run_frame);
    resolve(library, "SteamAPI_ManualDispatch_GetNextCallback", api.next_callback);
    resolve(library, "SteamAPI_ManualDispatch_FreeLastCallback", api.free_callback);
    return api;
}

void write(const fs::path &path, const std::string &text)
{
    std::ofstream file(path, std::ios::binary);
    file << text;
    REQUIRE(file.good());
}

// A game folder of its own: the library and the settings it reads beside itself.
fs::path set_up(const fs::path &library, const fs::path &work)
{
    fs::remove_all(work);
    fs::create_directories(work / "steam_settings");
    const fs::path copy = work / library.filename();
    fs::copy_file(library, copy);
    const fs::path settings = work / "steam_settings";
    write(settings / "steam_appid.txt", "480\n");
    write(settings / "achievements.json",
          R"([{"name":"ACH_ONE"},{"name":"ACH_TWO"},{"name":"ACH_THREE"}])");
    write(settings / "stats.json",
          R"([{"name":"STAT_KILLS","type":"int","default":"0"},{"name":"STAT_ACCURACY","type":"float","default":"0"}])");
    write(settings / "configs.user.ini",
          "[user::general]\naccount_name=Lapis Tester\naccount_steamid=" + std::to_string(kSteamId) +
              "\n[user::saves]\nlocal_save_path=./saves\n");
    write(settings / "configs.main.ini", "[main::connectivity]\ndisable_networking=1\n");
    return copy;
}

void expect_identity(mock::Server &server)
{
    greet(server);
    const Json identity = request(server, "userIdentity");
    CHECK(identity.value("userId", "") == std::to_string(kSteamId));
    CHECK(identity.value("accountId", "") == "39734273");
    CHECK(identity.value("displayName", "") == "Lapis Tester");
    CHECK(identity.value("appId", "") == "480");
}

// One frame of the game: adds the achievements it was told were stored.
void pump(const Api &api, std::vector<std::string> &stored)
{
    const std::int32_t pipe = api.pipe();
    api.run_frame(pipe);
    for (Callback callback{}; api.next_callback(pipe, &callback); api.free_callback(pipe)) {
        if (callback.id == kAchievementStored) {
            stored.emplace_back(reinterpret_cast<const char *>(callback.data) + kStoredName);
        }
    }
}

// StoreStats, and the achievements reported stored shortly after it.
std::vector<std::string> store(const Api &api, void *stats)
{
    CHECK(api.store_stats(stats));
    std::vector<std::string> stored;
    for (int frame = 0; frame < 50; ++frame) {
        pump(api, stored);
        std::this_thread::sleep_for(milliseconds(5));
    }
    return stored;
}

void play_with_lapis(const Api &api)
{
    mock::Server server(mock::unique_endpoint());
    set_lapis(server.endpoint(), kToken);
    REQUIRE(api.init());
    api.dispatch_init();
    expect_identity(server);
    CHECK(api.steam_id(api.user()) == kSteamId);
    CHECK(std::string(api.persona_name(api.friends())) == "Lapis Tester");
    void *const stats = api.stats();

    CHECK(api.set_achievement(stats, "ACH_ONE"));
    const Json unlock = request(server, "achievementUnlocked");
    CHECK(unlock.value("apiName", "") == "ACH_ONE");
    CHECK(unlock.contains("unlockedAt"));

    CHECK(api.progress(stats, "ACH_TWO", 3, 10));
    const Json progress = request(server, "achievementUnlocked");
    CHECK(progress.value("current", 0) == 3 && progress.value("max", 0) == 10);

    // Names achievements.json does not define are reported too, once; the game sees no change.
    CHECK(!api.set_achievement(stats, "ACH_UNDEFINED"));
    CHECK(request(server, "achievementUnlocked").value("apiName", "") == "ACH_UNDEFINED");
    CHECK(!api.set_achievement(stats, "ach_undefined"));
    CHECK(!api.progress(stats, "ACH_UNDEFINED_TOO", 2, 5));
    const Json undefined = request(server, "achievementUnlocked");  // a repeat would come first
    CHECK(undefined.value("apiName", "") == "ACH_UNDEFINED_TOO");
    CHECK(undefined.value("current", 0) == 2 && undefined.value("max", 0) == 5);
    bool earned = true;
    CHECK(!api.get_achievement(stats, "ACH_UNDEFINED", &earned));

    CHECK(api.set_presence(api.friends(), "status", "In the caves"));
    CHECK(request(server, "richPresence").value("status", "") == "In the caves");

    // Stats go under the emulator's lower-cased names, and only when they change.
    CHECK(api.set_stat_int(stats, "STAT_KILLS", 5));
    CHECK(request(server, "statsUpdated").value("stats", Json()) == (Json{{"stat_kills", 5}}));
    CHECK(api.set_stat_int(stats, "STAT_KILLS", 5));
    CHECK(api.set_stat_float(stats, "STAT_ACCURACY", 0.5f));
    CHECK(request(server, "statsUpdated").value("stats", Json()) == (Json{{"stat_accuracy", 0.5}}));
    CHECK(api.reset_stats(stats, false));
    const Json reset = request(server, "statsUpdated").value("stats", Json());
    CHECK(reset == (Json{{"stat_kills", 0}, {"stat_accuracy", 0.0}}));
    CHECK(reset["stat_kills"].is_number_integer() && reset["stat_accuracy"].is_number_float());
    const auto first = store(api, stats);
    CHECK(std::count(first.begin(), first.end(), "ACH_ONE") == 1);
    CHECK(std::count(first.begin(), first.end(), "ACH_UNDEFINED") == 0);
    request(server, "saveFlush");

    // The engine sends the game's own unlock back, then one made elsewhere. Only
    // the second is news to the game, and it is not sent back.
    for (const char *name : {"ACH_ONE", "ACH_UNDEFINED", "ACH_THREE"}) {
        server.send(Json{{"jsonrpc", "2.0"}, {"method", "achievementUnlocked"}, {"params", {{"apiName", name}}}}.dump());
    }
    std::vector<std::string> unused;
    CHECK(eventually([&] {
        pump(api, unused);
        bool achieved = false;
        return api.get_achievement(stats, "ACH_THREE", &achieved) && achieved;
    }));
    const auto second = store(api, stats);
    CHECK(std::count(second.begin(), second.end(), "ACH_ONE") == 0);
    CHECK(std::count(second.begin(), second.end(), "ACH_THREE") == 1);
    CHECK(std::count(second.begin(), second.end(), "ACH_UNDEFINED") == 0);
    request(server, "saveFlush");  // an echo would have come first

    CHECK(time_of([&] { api.shutdown(); }) < milliseconds(3000));
    CHECK(server.closed_by_client());

    // Games may initialise again.
    REQUIRE(api.init());
    expect_identity(server);
    api.shutdown();
    CHECK(server.closed_by_client());
}

// The same calls with nobody to report to.
void play_without_lapis(const Api &api)
{
    const std::string endpoints[] = {"", mock::unique_endpoint()};  // none, then unreachable
    for (const std::string &endpoint : endpoints) {
        set_lapis(endpoint, endpoint.empty() ? "" : kToken);
        const auto took = time_of([&] {
            REQUIRE(api.init());
            void *const stats = api.stats();
            CHECK(api.set_achievement(stats, "ACH_ONE"));
            CHECK(!api.set_achievement(stats, "ACH_UNDEFINED"));
            CHECK(api.set_presence(api.friends(), "status", "In the caves"));
            CHECK(api.set_stat_int(stats, "STAT_KILLS", 3));
            CHECK(api.store_stats(stats));
            api.run_callbacks();
            api.shutdown();
        });
        CHECK(took < milliseconds(5000));
    }
}

}  // namespace

int main(int argc, char **argv)
{
    if (argc < 4) {
        std::printf("usage: emu_smoke <library> <exports.txt> <work folder> [--offline]\n");
        return 2;
    }
    const bool offline = argc > 4 && std::string(argv[4]) == "--offline";
    // None of these may steer the emulator away from the work folder.
    for (const char *name : {"GseAppPath", "GseSavePath", "GseExeDir", "SteamAppId", "SteamGameId"}) {
        set_variable(name, "");
    }
    try {
        const fs::path work = fs::absolute(fs::path(argv[3]) / (offline ? "offline" : "online"));
        const fs::path copy = set_up(fs::absolute(argv[1]), work);
        void *const library = load(copy);
        REQUIRE(library != nullptr);
        check_exports(library, argv[2]);
        const Api api = resolve_api(library);
        if (offline) {
            play_without_lapis(api);
        } else {
            play_with_lapis(api);
        }
        CHECK(fs::exists(work / "saves"));
    } catch (const testing::Abort &) {
    } catch (const std::exception &error) {
        ++testing::failures();
        std::printf("  FAILED threw: %s\n", error.what());
    }
    std::printf("emu_smoke%s: %d failures\n", offline ? " --offline" : "", testing::failures().load());
    return testing::failures() == 0 ? 0 : 1;
}

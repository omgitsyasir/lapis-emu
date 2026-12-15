// Speaks to the engine as a game would and prints what comes back. Start it from
// a real Lapis, or with LAPIS_IPC_ENDPOINT and LAPIS_IPC_TOKEN set by hand.
//
//   lapis_rpc_probe [seconds] [--suspend]
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

#include "lapis/rpc/client.hpp"

namespace {

using namespace lapis::rpc;

const char* name_of(State state) {
    switch (state) {
        case State::Disabled: return "disabled";
        case State::Connecting: return "connecting";
        case State::Connected: return "connected";
        case State::Stopped: return "stopped";
    }
    return "?";
}

const char* name_of(Notification::Type type) {
    switch (type) {
        case Notification::Type::AchievementUnlocked: return "achievementUnlocked";
        case Notification::Type::Suspended: return "suspended";
        case Notification::Type::Resumed: return "resumed";
    }
    return "?";
}

}  // namespace

int main(int argc, char** argv) {
    int seconds = 5;
    bool suspend = false;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--suspend") == 0) {
            suspend = true;
        } else {
            seconds = std::atoi(argv[i]);
        }
    }

    Client client;
    if (!client.start()) {
        std::printf("disabled: LAPIS_IPC_ENDPOINT and LAPIS_IPC_TOKEN are needed\n");
        return 1;
    }
    client.user_identity({"steam", "76561198000000000", "39734272", "Probe", "480"});
    client.achievement_unlocked({"steam", "PROBE_UNLOCK", std::nullopt, std::nullopt});
    client.achievement_unlocked({"steam", "PROBE_PROGRESS", std::nullopt, Progress{3, 10}});
    client.rich_presence({"steam", "Probing", {{"level", "1"}}});
    client.save_flush("steam");
    client.stats_updated({"steam", {{"probe_runs", 1}}});

    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
    State shown = State::Disabled;
    while (std::chrono::steady_clock::now() < end) {
        const State state = client.state();
        if (state != shown) {
            shown = state;
            std::printf("state %s %s\n", name_of(state), client.game_id().c_str());
        }
        if (suspend && state == State::Connected && client.suspend_request("steam")) {
            suspend = false;
        }
        Notification told;
        while (client.poll_notification(told)) {
            std::printf("notification %s %s %s\n", name_of(told.type), told.api_name.c_str(),
                        told.unlocked_at.c_str());
        }
        std::fflush(stdout);
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    client.stop();

    const Diagnostics diagnostics = client.diagnostics();
    std::printf("sent %llu, dropped %llu, last error '%s'\n",
                static_cast<unsigned long long>(diagnostics.sent),
                static_cast<unsigned long long>(diagnostics.dropped),
                diagnostics.last_error_code.c_str());
    return 0;
}

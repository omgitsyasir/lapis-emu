#include "lapis/rpc/client.hpp"

#include <utility>

#include "sanitize.hpp"
#include "session.hpp"

namespace lapis::rpc {
namespace {

using Lock = std::lock_guard<std::mutex>;

// Queues a sanitized message and wakes the I/O thread.
bool submit(detail::Shared& shared, detail::Message message) {
    {
        const Lock lock(shared.mutex);
        if (shared.stopping || shared.state == State::Stopped) {
            return false;
        }
        shared.outbox.push(std::move(message));
    }
    shared.waker.wake();
    return true;
}

}  // namespace

Client::Client(Config config, Options options) noexcept {
    try {
        if (config.valid()) {
            shared_ = std::make_shared<detail::Shared>(std::move(config), options);
        }
    } catch (...) {
        shared_.reset();
    }
}

Client::~Client() {
    stop();
}

bool Client::start() noexcept {
    if (!shared_) {
        return false;
    }
    try {
        const Lock life(shared_->lifecycle);
        {
            const Lock lock(shared_->mutex);
            if (shared_->stopping || shared_->state == State::Stopped) {
                return false;
            }
            if (shared_->started) {
                return true;
            }
        }
        if (!shared_->waker.open()) {
            return false;
        }
        worker_ = std::thread(detail::run_session, shared_);
        const Lock lock(shared_->mutex);
        shared_->started = true;
        return true;
    } catch (...) {
        return false;
    }
}

void Client::stop() noexcept {
    if (!shared_) {
        return;
    }
    try {
        const Lock life(shared_->lifecycle);
        {
            const Lock lock(shared_->mutex);
            if (!shared_->stopping) {
                shared_->stopping = true;
                shared_->flush_deadline = detail::Clock::now() + shared_->options.stop_flush;
            }
        }
        shared_->waker.wake();
        if (worker_.joinable()) {
            bool exited = false;
            {
                std::unique_lock<std::mutex> lock(shared_->mutex);
                exited = shared_->exited_signal.wait_for(lock, shared_->options.stop_wait,
                                                         [this] { return shared_->exited; });
            }
            // A thread left behind keeps its own hold on what it uses.
            if (exited) {
                worker_.join();
            } else {
                worker_.detach();
            }
        }
        const Lock lock(shared_->mutex);
        shared_->state = State::Stopped;
        if (!shared_->started) {
            shared_->outbox.clear();
        }
    } catch (...) {
    }
}

State Client::state() const noexcept {
    if (!shared_) {
        return State::Disabled;
    }
    try {
        const Lock lock(shared_->mutex);
        return shared_->stopping ? State::Stopped : shared_->state;
    } catch (...) {
        return State::Stopped;
    }
}

std::string Client::game_id() const noexcept {
    if (!shared_) {
        return {};
    }
    try {
        const Lock lock(shared_->mutex);
        return shared_->game_id;
    } catch (...) {
        return {};
    }
}

bool Client::user_identity(const UserIdentity& identity) noexcept {
    if (!shared_) {
        return false;
    }
    try {
        UserIdentity message = identity;
        return detail::sanitize(message) && submit(*shared_, std::move(message));
    } catch (...) {
        return false;
    }
}

bool Client::achievement_unlocked(const Achievement& achievement) noexcept {
    if (!shared_) {
        return false;
    }
    try {
        Achievement message = achievement;
        return detail::sanitize(message, std::chrono::system_clock::now()) &&
               submit(*shared_, std::move(message));
    } catch (...) {
        return false;
    }
}

bool Client::rich_presence(const RichPresence& presence) noexcept {
    if (!shared_) {
        return false;
    }
    try {
        RichPresence message = presence;
        return detail::sanitize(message) && submit(*shared_, std::move(message));
    } catch (...) {
        return false;
    }
}

bool Client::stats_updated(const Stats& stats) noexcept {
    if (!shared_) {
        return false;
    }
    try {
        Stats message = stats;
        return detail::sanitize(message) && submit(*shared_, std::move(message));
    } catch (...) {
        return false;
    }
}

bool Client::save_flush(std::string_view platform) noexcept {
    if (!shared_) {
        return false;
    }
    try {
        detail::SaveFlush message{std::string(platform)};
        return detail::normalize_platform(message.platform) &&
               submit(*shared_, std::move(message));
    } catch (...) {
        return false;
    }
}

bool Client::suspend_request(std::string_view platform) noexcept {
    if (!shared_) {
        return false;
    }
    try {
        detail::Suspend message{std::string(platform)};
        if (!detail::normalize_platform(message.platform)) {
            return false;
        }
        {
            const Lock lock(shared_->mutex);
            if (shared_->stopping || shared_->state != State::Connected) {
                return false;
            }
            shared_->outbox.push(std::move(message));
        }
        shared_->waker.wake();
        return true;
    } catch (...) {
        return false;
    }
}

bool Client::poll_notification(Notification& out) noexcept {
    if (!shared_) {
        return false;
    }
    try {
        const Lock lock(shared_->mutex);
        if (shared_->notifications.empty()) {
            return false;
        }
        out = std::move(shared_->notifications.front());
        shared_->notifications.pop_front();
        return true;
    } catch (...) {
        return false;
    }
}

Diagnostics Client::diagnostics() const noexcept {
    if (!shared_) {
        return {};
    }
    try {
        const Lock lock(shared_->mutex);
        return Diagnostics{shared_->sent, shared_->rejected + shared_->outbox.dropped(),
                           shared_->last_error_code};
    } catch (...) {
        return {};
    }
}

}  // namespace lapis::rpc

#include "outbox.hpp"

#include <algorithm>
#include <utility>

namespace lapis::rpc::detail {
namespace {

constexpr std::size_t kMaxPlatforms = 8;

struct Key {
    std::string operator()(const UserIdentity& m) const { return "identity:" + m.platform; }
    std::string operator()(const Suspend& m) const { return "suspend:" + m.platform; }
    std::string operator()(const Achievement& m) const {
        return "achievement:" + m.platform + ":" + m.api_name;
    }
    std::string operator()(const RichPresence& m) const { return "presence:" + m.platform; }
    std::string operator()(const SaveFlush& m) const { return "saveFlush:" + m.platform; }
};

std::string key_of(const Message& message) {
    return std::visit(Key{}, message);
}

bool same(const RichPresence& a, const RichPresence& b) {
    return a.status == b.status && a.fields == b.fields;
}

bool is_progress(const Achievement& a) {
    return a.progress && a.progress->current < a.progress->max;
}

// What one entry holds after `newer` arrives for the key of `older`.
Message merge(Message older, Message newer) {
    auto* before = std::get_if<Achievement>(&older);
    auto* after = std::get_if<Achievement>(&newer);
    if (before != nullptr && after != nullptr && !is_progress(*before)) {
        // An unlock is never replaced by progress, and the first time it
        // happened is the one to keep.
        if (is_progress(*after) || (before->unlocked_at && after->unlocked_at &&
                                    *before->unlocked_at < *after->unlocked_at)) {
            return older;
        }
    }
    return newer;
}

}  // namespace

Outbox::Outbox(std::size_t max_pending, std::chrono::milliseconds presence_interval)
    : max_pending_(std::max<std::size_t>(max_pending, 1)),
      presence_interval_(presence_interval) {}

Outbox::Platform* Outbox::platform(const std::string& name) {
    const auto found = platforms_.find(name);
    if (found != platforms_.end()) {
        return &found->second;
    }
    if (platforms_.size() >= kMaxPlatforms) {
        return nullptr;
    }
    return &platforms_[name];
}

void Outbox::insert(Queue::iterator position, std::string key, Message message) {
    if (queue_.size() >= max_pending_) {
        const auto oldest = std::find_if(queue_.begin(), queue_.end(), [](const Entry& entry) {
            return !std::holds_alternative<UserIdentity>(entry.message);
        });
        ++dropped_;
        if (oldest == queue_.end()) {
            return;
        }
        if (const auto* presence = std::get_if<RichPresence>(&oldest->message)) {
            // Forgotten, so that the same snapshot can be handed over again.
            const auto known = platforms_.find(presence->platform);
            if (known != platforms_.end()) {
                known->second.presence.reset();
            }
        }
        const bool was_position = oldest == position;
        const auto next = erase(oldest);
        if (was_position) {
            position = next;
        }
    }
    const auto at = queue_.insert(position, Entry{key, std::move(message)});
    index_.emplace(std::move(key), at);
}

Outbox::Queue::iterator Outbox::erase(Queue::iterator position) {
    index_.erase(position->key);
    return queue_.erase(position);
}

void Outbox::push(Message message) {
    if (const auto* identity = std::get_if<UserIdentity>(&message)) {
        if (Platform* known = platform(identity->platform)) {
            known->identity = *identity;
        }
    } else if (const auto* presence = std::get_if<RichPresence>(&message)) {
        if (Platform* known = platform(presence->platform)) {
            if (known->presence && same(*known->presence, *presence)) {
                return;
            }
            known->presence = *presence;
        }
    }
    std::string key = key_of(message);
    const auto pending = index_.find(key);
    if (pending == index_.end()) {
        insert(queue_.end(), std::move(key), std::move(message));
    } else {
        Message& held = pending->second->message;
        held = merge(std::move(held), std::move(message));
    }
}

bool Outbox::paced(const Message& message, Clock::time_point now) const {
    const auto* presence = std::get_if<RichPresence>(&message);
    if (presence == nullptr) {
        return false;
    }
    const auto known = platforms_.find(presence->platform);
    return known != platforms_.end() && known->second.presence_sent &&
           now - *known->second.presence_sent < presence_interval_;
}

std::optional<Message> Outbox::take(Clock::time_point now, bool flushing) {
    if (flushing) {
        discard_suspends();
    }
    auto chosen = std::find_if(queue_.begin(), queue_.end(), [](const Entry& entry) {
        return std::holds_alternative<UserIdentity>(entry.message);
    });
    if (chosen == queue_.end()) {
        chosen = std::find_if(queue_.begin(), queue_.end(), [](const Entry& entry) {
            return std::holds_alternative<Suspend>(entry.message);
        });
    }
    if (chosen == queue_.end()) {
        chosen = std::find_if(queue_.begin(), queue_.end(), [&](const Entry& entry) {
            return flushing || !paced(entry.message, now);
        });
    }
    if (chosen == queue_.end()) {
        return std::nullopt;
    }
    // Built in place: a local Message moved into the result draws a false
    // -Wfree-nonheap-object from GCC 15 on its destructor.
    std::optional<Message> out(std::move(chosen->message));
    erase(chosen);
    if (const auto* presence = std::get_if<RichPresence>(&*out)) {
        if (Platform* known = platform(presence->platform)) {
            known->presence_sent = now;
        }
    }
    return out;
}

std::optional<Clock::time_point> Outbox::next_eligible() const {
    std::optional<Clock::time_point> next;
    for (const Entry& entry : queue_) {
        const auto* presence = std::get_if<RichPresence>(&entry.message);
        if (presence == nullptr) {
            continue;
        }
        const auto known = platforms_.find(presence->platform);
        if (known == platforms_.end() || !known->second.presence_sent) {
            continue;
        }
        const auto at = *known->second.presence_sent + presence_interval_;
        if (!next || at < *next) {
            next = at;
        }
    }
    return next;
}

void Outbox::requeue(Message message) {
    if (std::holds_alternative<Suspend>(message)) {
        ++dropped_;
        return;
    }
    std::string key = key_of(message);
    const auto pending = index_.find(key);
    if (pending == index_.end()) {
        // It was the oldest, so it goes back to the front.
        insert(queue_.begin(), std::move(key), std::move(message));
    } else {
        Message& held = pending->second->message;
        held = merge(std::move(message), std::move(held));
    }
}

void Outbox::replay() {
    for (const auto& [name, known] : platforms_) {
        if (known.identity && index_.count("identity:" + name) == 0) {
            insert(queue_.end(), "identity:" + name, *known.identity);
        }
        if (known.presence && index_.count("presence:" + name) == 0) {
            insert(queue_.end(), "presence:" + name, *known.presence);
        }
    }
}

void Outbox::discard_suspends() {
    for (auto entry = queue_.begin(); entry != queue_.end();) {
        if (std::holds_alternative<Suspend>(entry->message)) {
            entry = erase(entry);
            ++dropped_;
        } else {
            ++entry;
        }
    }
}

void Outbox::disconnected() {
    discard_suspends();
}

void Outbox::clear() {
    dropped_ += queue_.size();
    queue_.clear();
    index_.clear();
}

}  // namespace lapis::rpc::detail

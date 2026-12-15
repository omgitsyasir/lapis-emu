#include "sanitize.hpp"

#include <algorithm>
#include <cmath>
#include <ctime>

namespace lapis::rpc::detail {
namespace {

// The length of the valid UTF-8 sequence starting at `at`, or 0.
std::size_t sequence_length(std::string_view text, std::size_t at) {
    const auto byte = [&](std::size_t i) { return static_cast<unsigned char>(text[i]); };
    const unsigned char lead = byte(at);
    if (lead < 0x80) {
        return 1;
    }
    std::size_t length = 0;
    unsigned char low = 0x80;
    unsigned char high = 0xBF;
    if (lead >= 0xC2 && lead <= 0xDF) {
        length = 2;
    } else if (lead >= 0xE0 && lead <= 0xEF) {
        length = 3;
        low = lead == 0xE0 ? 0xA0 : 0x80;   // no overlong forms
        high = lead == 0xED ? 0x9F : 0xBF;  // no surrogates
    } else if (lead >= 0xF0 && lead <= 0xF4) {
        length = 4;
        low = lead == 0xF0 ? 0x90 : 0x80;
        high = lead == 0xF4 ? 0x8F : 0xBF;
    } else {
        return 0;
    }
    if (text.size() - at < length || byte(at + 1) < low || byte(at + 1) > high) {
        return 0;
    }
    for (std::size_t i = at + 2; i < at + length; ++i) {
        if (byte(i) < 0x80 || byte(i) > 0xBF) {
            return 0;
        }
    }
    return length;
}

}  // namespace

bool normalize_platform(std::string& platform) {
    if (platform.empty() || platform.size() > 32) {
        return false;
    }
    for (char& c : platform) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) {
            return false;
        }
    }
    return true;
}

bool valid_store_id(std::string_view id) {
    if (id.empty() || id.size() > 128 || id.front() == '.' || id.back() == '.' ||
        id.find("..") != std::string_view::npos) {
        return false;
    }
    return std::all_of(id.begin(), id.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
               c == '-' || c == '_' || c == '.' || c == '@';
    });
}

bool valid_app_id(std::string_view id) {
    if (id.empty() || id.size() > kMaxAppId) {
        return false;
    }
    return std::all_of(id.begin(), id.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
               c == '-' || c == '_' || c == '.';
    });
}

std::string to_utf8(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t at = 0; at < text.size();) {
        const std::size_t length = sequence_length(text, at);
        if (length == 0) {
            out += "\xEF\xBF\xBD";
            ++at;
        } else {
            out.append(text.substr(at, length));
            at += length;
        }
    }
    return out;
}

std::string truncate_utf8(std::string_view text, std::size_t max) {
    // A game may hand over far more than is kept; look at no more than needed.
    std::string out = to_utf8(text.substr(0, max + 4));
    if (out.size() <= max) {
        return out;
    }
    std::size_t cut = max;
    while (cut > 0 && (static_cast<unsigned char>(out[cut]) & 0xC0) == 0x80) {
        --cut;
    }
    out.resize(cut);
    return out;
}

std::string safe_code(std::string_view code, std::string_view token) {
    const bool plain = std::all_of(code.begin(), code.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
               c == '.' || c == '_' || c == '-';
    });
    const bool kept = plain && code.size() <= 64 && code.find(token) == std::string_view::npos;
    return std::string(kept ? code : "unknown");
}

std::string format_rfc3339(std::chrono::system_clock::time_point time) {
    const std::time_t seconds = std::chrono::system_clock::to_time_t(time);
    std::tm parts{};
#ifdef _WIN32
    if (gmtime_s(&parts, &seconds) != 0) {
        return {};
    }
#else
    if (gmtime_r(&seconds, &parts) == nullptr) {
        return {};
    }
#endif
    if (parts.tm_year < -1900 || parts.tm_year > 9999 - 1900) {
        return {};
    }
    char text[32];
    const std::size_t length = std::strftime(text, sizeof(text), "%Y-%m-%dT%H:%M:%SZ", &parts);
    return std::string(text, length);
}

bool sanitize(UserIdentity& identity) {
    if (!normalize_platform(identity.platform) || !valid_store_id(identity.user_id) ||
        (!identity.account_id.empty() && !valid_store_id(identity.account_id))) {
        return false;
    }
    identity.display_name = truncate_utf8(identity.display_name, kMaxText);
    if (!identity.app_id.empty() && !valid_app_id(identity.app_id)) {
        identity.app_id.clear();
    }
    return true;
}

bool sanitize(Achievement& achievement, std::chrono::system_clock::time_point now) {
    if (!normalize_platform(achievement.platform) || achievement.api_name.empty() ||
        achievement.api_name.size() > kMaxText) {
        return false;
    }
    // Never truncated: a shorter identifier would be another achievement.
    achievement.api_name = to_utf8(achievement.api_name);
    if (achievement.api_name.size() > kMaxText) {
        return false;
    }
    const auto& progress = achievement.progress;
    // The engine refuses a max of 0, and sending it as an unlock would invent one.
    if (progress && progress->max == 0) {
        return false;
    }
    if (progress && progress->current < progress->max) {
        achievement.unlocked_at.reset();
    } else if (!achievement.unlocked_at) {
        achievement.unlocked_at = now;
    }
    return true;
}

bool sanitize(RichPresence& presence) {
    if (!normalize_platform(presence.platform)) {
        return false;
    }
    presence.status = truncate_utf8(presence.status, kMaxText);
    std::map<std::string, std::string> fields;
    for (const auto& [key, value] : presence.fields) {
        if (fields.size() == kMaxFields) {
            break;
        }
        if (key.size() > kMaxFieldKey) {
            continue;
        }
        std::string name = to_utf8(key);
        if (name.size() <= kMaxFieldKey) {
            fields.emplace(std::move(name), truncate_utf8(value, kMaxText));
        }
    }
    presence.fields = std::move(fields);
    return true;
}

bool sanitize(Stats& stats) {
    if (!normalize_platform(stats.platform)) {
        return false;
    }
    std::map<std::string, StatValue> values;
    for (const auto& [key, value] : stats.values) {
        // Never truncated: a shorter name is another stat.
        if (key.empty() || key.size() > kMaxText) {
            continue;
        }
        if (value.kind == StatValue::Kind::Real && !std::isfinite(value.real)) {
            continue;
        }
        std::string name = to_utf8(key);
        if (name.size() <= kMaxText) {
            values[std::move(name)] = value;
        }
    }
    stats.values = std::move(values);
    return !stats.values.empty();
}

}  // namespace lapis::rpc::detail

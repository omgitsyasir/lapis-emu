#include "steam_settings.hpp"

#include <cstdint>
#include <set>

#include "language.hpp"
#include "paths.hpp"

namespace lapis_prepare {
namespace {

using ordered = nlohmann::ordered_json;

// One character of a UTF-8 string: its code point and its bytes. A byte that does not start a
// valid sequence is kept as a character of its own (U+FFFD).
struct Char {
    std::uint32_t code;
    std::string bytes;
};

std::vector<Char> decode(const std::string &text) {
    std::vector<Char> chars;
    std::size_t i = 0;
    while (i < text.size()) {
        auto byte = static_cast<unsigned char>(text[i]);
        std::size_t length = byte < 0x80 ? 1 : (byte >> 5) == 0x6 ? 2 : (byte >> 4) == 0xE ? 3
                                              : (byte >> 3) == 0x1E ? 4 : 0;
        std::uint32_t code = length == 1 ? byte : length == 2 ? (byte & 0x1Fu)
                                              : length == 3 ? (byte & 0x0Fu) : (byte & 0x07u);
        bool valid = length != 0 && i + length <= text.size();
        for (std::size_t k = 1; valid && k < length; ++k) {
            auto next = static_cast<unsigned char>(text[i + k]);
            valid = (next & 0xC0) == 0x80;
            code = (code << 6) | (next & 0x3Fu);
        }
        if (!valid) {
            chars.push_back({0xFFFD, text.substr(i, 1)});
            ++i;
            continue;
        }
        chars.push_back({code, text.substr(i, length)});
        i += length;
    }
    return chars;
}

bool is_control(std::uint32_t c) { return c <= 0x1F || (c >= 0x7F && c <= 0x9F); }

// Unicode White_Space, as Rust's str::trim uses it.
bool is_white_space(std::uint32_t c) {
    return (c >= 0x09 && c <= 0x0D) || c == 0x20 || c == 0x85 || c == 0xA0 || c == 0x1680 ||
           (c >= 0x2000 && c <= 0x200A) || c == 0x2028 || c == 0x2029 || c == 0x202F ||
           c == 0x205F || c == 0x3000;
}

void trim(std::vector<Char> &chars) {
    std::size_t begin = 0;
    std::size_t end = chars.size();
    while (begin < end && is_white_space(chars[begin].code)) ++begin;
    while (end > begin && is_white_space(chars[end - 1].code)) --end;
    chars = std::vector<Char>(chars.begin() + static_cast<std::ptrdiff_t>(begin),
                              chars.begin() + static_cast<std::ptrdiff_t>(end));
}

std::vector<Char> cleaned(const std::string &text) {
    std::vector<Char> kept;
    for (Char &c : decode(text)) {
        if (!is_control(c.code) && c.code != '=') {
            kept.push_back(std::move(c));
        }
    }
    trim(kept);
    return kept;
}

std::string encode(const std::vector<Char> &chars) {
    std::string text;
    for (const Char &c : chars) {
        text += c.bytes;
    }
    return text;
}

constexpr std::uint64_t kSteamIdBase = 76561197960265728ULL;

// The SteamID64 of a personal account, trimmed; nothing for anything else.
std::optional<std::string> personal_steam_id(const std::string &user_id) {
    std::vector<Char> chars = decode(user_id);
    trim(chars);
    std::string id = encode(chars);
    if (id.empty() || id.size() > 20) {
        return std::nullopt;
    }
    std::uint64_t value = 0;
    for (char c : id) {
        if (c < '0' || c > '9') {
            return std::nullopt;
        }
        auto digit = static_cast<std::uint64_t>(c - '0');
        if (value > (UINT64_MAX - digit) / 10) {
            return std::nullopt;
        }
        value = value * 10 + digit;
    }
    if (value <= kSteamIdBase || value - kSteamIdBase > 0xFFFFFFFFULL) {
        return std::nullopt;
    }
    return id;
}

std::string dump(const ordered &value) {
    return value.dump(2, ' ', false, nlohmann::json::error_handler_t::replace);
}

std::string stat_default(const nlohmann::json &value) {
    if (value.is_string()) {
        return value.get<std::string>();
    }
    if (value.is_number()) {
        return value.dump();
    }
    return "0";
}

}  // namespace

bool valid_app_id(const std::string &id) {
    if (id.empty() || id.size() > 10) {
        return false;
    }
    bool non_zero = false;
    for (char c : id) {
        if (c < '0' || c > '9') {
            return false;
        }
        non_zero = non_zero || c != '0';
    }
    return non_zero;
}

std::optional<std::string> app_id_from_canonical(const std::string &canonical) {
    static const std::string prefix = "steam:";
    if (canonical.compare(0, prefix.size(), prefix) != 0) {
        return std::nullopt;
    }
    std::string id = canonical.substr(prefix.size());
    if (!valid_app_id(id)) {
        return std::nullopt;
    }
    return id;
}

std::string clean(const std::string &text) { return encode(cleaned(text)); }

std::string clean_account_name(const std::string &text) {
    std::vector<Char> chars = cleaned(text);
    while (!chars.empty() &&
           (chars[0].code == '[' || chars[0].code == '#' || chars[0].code == ';')) {
        chars.erase(chars.begin());
        trim(chars);
    }
    if (chars.size() > kMaxNameChars) {
        chars.resize(kMaxNameChars);
        trim(chars);
    }
    return encode(chars);
}

std::string user_ini(const PrepareRequest &request) {
    std::string text = "[user::general]\n";
    const auto &identity = request.store_identity;
    if (identity && identity->platform == "steam") {
        if (auto id = personal_steam_id(identity->user_id)) {
            std::string name = clean_account_name(identity->display_name.value_or(""));
            text += "account_name=" + (name.empty() ? std::string(kDefaultName) : name) + "\n";
            text += "account_steamid=" + *id + "\n";
        }
    }
    text += "language=" + map_language(request.language) + "\n";
    return text;
}

std::string app_ini(const std::vector<Dlc> &dlc) {
    std::string text = "[app::dlcs]\nunlock_all=0\n";
    std::set<std::string> listed;
    for (const Dlc &entry : dlc) {
        auto id = app_id_from_canonical(entry.canonical_id);
        if (!entry.owned || !id || !listed.insert(*id).second) {
            continue;
        }
        text += *id + "=" + clean(entry.name.value_or("")) + "\n";
    }
    return text;
}

std::string achievements_json(const std::vector<Achievement> &achievements,
                              const std::vector<std::string> &icon_values) {
    ordered list = ordered::array();
    for (std::size_t i = 0; i < achievements.size(); ++i) {
        const Achievement &a = achievements[i];
        ordered entry = ordered::object();
        entry["name"] = a.api_name;
        entry["displayName"] = a.name.value_or(a.api_name);
        entry["description"] = a.description.value_or("");
        entry["hidden"] = a.hidden ? "1" : "0";
        entry["icon"] = i < icon_values.size() ? icon_values[i] : std::string();
        entry["icongray"] = "";
        list.push_back(std::move(entry));
    }
    return dump(list);
}

std::optional<std::string> stats_json(const std::vector<Stat> &stats, const Log &log) {
    ordered list = ordered::array();
    for (std::size_t i = 0; i < stats.size(); ++i) {
        std::string type = stats[i].type;
        for (char &c : type) {
            c = (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
        }
        if (type != "int" && type != "float" && type != "avgrate") {
            if (log) {
                log("stat " + std::to_string(i) + " skipped: unknown type");
            }
            continue;
        }
        ordered entry = ordered::object();
        entry["name"] = stats[i].api_name;
        entry["type"] = type;
        entry["default"] = stat_default(stats[i].default_value);
        entry["global"] = "0";
        list.push_back(std::move(entry));
    }
    if (list.empty()) {
        return std::nullopt;
    }
    return dump(list);
}

std::string icon_file_name(std::size_t index, const std::string &icon_path) {
    std::string name = std::to_string(index);
    std::size_t slash = icon_path.find_last_of("/\\");
    std::string file = slash == std::string::npos ? icon_path : icon_path.substr(slash + 1);
    std::size_t dot = file.rfind('.');
    if (dot == std::string::npos || dot == 0) {
        return name;
    }
    std::string ext = file.substr(dot + 1);
    if (ext.empty() || ext.size() > 8) {
        return name;
    }
    for (char &c : ext) {
        c = (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))) {
            return name;
        }
    }
    return name + "." + ext;
}

std::vector<PlannedFile> plan_files(const PrepareRequest &request,
                                    const std::vector<std::string> &dirs,
                                    const std::vector<bool> &icon_usable, const Log &log) {
    std::string app_id = app_id_from_canonical(request.canonical_id).value_or("");
    std::vector<std::string> icons(request.achievements.size());
    for (std::size_t i = 0; i < icons.size(); ++i) {
        if (i < icon_usable.size() && icon_usable[i]) {
            icons[i] = std::string(kImages) + "/" +
                       icon_file_name(i, *request.achievements[i].icon_path);
        }
    }
    std::optional<std::string> achievements;
    if (!request.achievements.empty()) {
        achievements = achievements_json(request.achievements, icons);
    }
    std::optional<std::string> stats = stats_json(request.stats, log);
    std::string user = user_ini(request);
    std::string app = app_ini(request.dlc);
    std::vector<PlannedFile> files;
    for (const std::string &dir : dirs) {
        std::string base = (dir.empty() ? std::string() : dir + "/") + kSettings + "/";
        files.push_back({base + kAppIdFile, app_id + "\n", std::nullopt});
        files.push_back({base + "configs.user.ini", user, std::nullopt});
        files.push_back({base + "configs.app.ini", app, std::nullopt});
        if (achievements) {
            files.push_back({base + "achievements.json", *achievements, std::nullopt});
            for (std::size_t i = 0; i < icons.size(); ++i) {
                if (!icons[i].empty()) {
                    files.push_back({base + icons[i], std::string(),
                                     from_utf8(*request.achievements[i].icon_path)});
                }
            }
        }
        if (stats) {
            files.push_back({base + "stats.json", *stats, std::nullopt});
        }
    }
    return files;
}

}  // namespace lapis_prepare

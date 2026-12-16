#include "language.hpp"

#include <cctype>
#include <initializer_list>
#include <vector>

namespace lapis_prepare {
namespace {

bool is_space(char c) { return c == ' ' || (c >= '\t' && c <= '\r'); }

bool is_letter(char c) { return c >= 'a' && c <= 'z'; }

bool is_digit(char c) { return c >= '0' && c <= '9'; }

bool all_of(const std::string &text, bool (*test)(char)) {
    for (char c : text) {
        if (!test(c)) {
            return false;
        }
    }
    return !text.empty();
}

bool one_of(const std::string &value, std::initializer_list<const char *> options) {
    for (const char *option : options) {
        if (value == option) {
            return true;
        }
    }
    return false;
}

struct Tag {
    std::string primary;
    std::string script;  // 4 letters, or empty
    std::string region;  // 2 letters or 3 digits, or empty
};

Tag split(const std::string &text) {
    std::vector<std::string> parts(1);
    for (char c : text) {
        if (c == '-') {
            parts.emplace_back();
        } else {
            parts.back() += c;
        }
    }
    Tag tag{parts[0], {}, {}};
    for (std::size_t i = 1; i < parts.size(); ++i) {
        const std::string &part = parts[i];
        if (part.size() == 4 && all_of(part, is_letter) && tag.script.empty() &&
            tag.region.empty()) {
            tag.script = part;
        } else if (((part.size() == 2 && all_of(part, is_letter)) ||
                    (part.size() == 3 && all_of(part, is_digit))) &&
                   tag.region.empty()) {
            tag.region = part;
        }
        // Variants and extensions are ignored.
    }
    return tag;
}

const char *spanish(const std::string &region) {
    bool latin_america =
        one_of(region, {"419", "ar", "bo", "cl", "co", "cr", "cu", "do", "ec", "gt", "hn",
                        "mx", "ni", "pa", "pe", "pr", "py", "sv", "us", "uy", "ve"});
    return latin_america ? "latam" : "spanish";
}

const char *chinese(const Tag &tag) {
    if (tag.script == "hant" || (tag.script.empty() && one_of(tag.region, {"tw", "hk", "mo"}))) {
        return "tchinese";
    }
    return "schinese";
}

struct Simple {
    const char *code;
    const char *name;
};

constexpr Simple kSimple[] = {
    {"en", "english"},   {"de", "german"},    {"fr", "french"},     {"it", "italian"},
    {"ja", "japanese"},  {"ko", "koreana"},   {"pl", "polish"},     {"ru", "russian"},
    {"tr", "turkish"},   {"uk", "ukrainian"}, {"nl", "dutch"},      {"sv", "swedish"},
    {"da", "danish"},    {"no", "norwegian"}, {"nb", "norwegian"},  {"nn", "norwegian"},
    {"fi", "finnish"},   {"cs", "czech"},     {"hu", "hungarian"},  {"th", "thai"},
    {"vi", "vietnamese"}, {"ar", "arabic"},   {"el", "greek"},      {"ro", "romanian"},
    {"bg", "bulgarian"}, {"id", "indonesian"}, {"in", "indonesian"}};

}  // namespace

std::string map_language(const std::optional<std::string> &tag) {
    if (!tag) {
        return kDefaultLanguage;
    }
    std::string text = *tag;
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end && is_space(text[begin])) ++begin;
    while (end > begin && is_space(text[end - 1])) --end;
    text = text.substr(begin, end - begin);
    for (char &c : text) {
        c = c == '_' ? '-' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    for (const char *name : kSteamLanguages) {
        if (text == name) {
            return name;
        }
    }
    Tag parts = split(text);
    if (parts.primary == "es") {
        return spanish(parts.region);
    }
    if (parts.primary == "pt") {
        return parts.region == "br" ? "brazilian" : "portuguese";
    }
    if (parts.primary == "zh") {
        return chinese(parts);
    }
    for (const Simple &entry : kSimple) {
        if (parts.primary == entry.code) {
            return entry.name;
        }
    }
    return kDefaultLanguage;
}

}  // namespace lapis_prepare

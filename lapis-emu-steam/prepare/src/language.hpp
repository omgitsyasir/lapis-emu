// The host's UI language (a BCP 47 tag) as one of the names the Steam API uses.
#ifndef LAPIS_PREPARE_LANGUAGE_HPP
#define LAPIS_PREPARE_LANGUAGE_HPP

#include <array>
#include <optional>
#include <string>

namespace lapis_prepare {

inline constexpr std::array<const char *, 30> kSteamLanguages = {
    "english",    "german",    "french",  "spanish",  "latam",     "italian",
    "japanese",   "koreana",   "polish",  "brazilian", "portuguese", "russian",
    "schinese",   "tchinese",  "turkish", "ukrainian", "dutch",     "swedish",
    "danish",     "norwegian", "finnish", "czech",    "hungarian", "thai",
    "vietnamese", "arabic",    "greek",   "romanian", "bulgarian", "indonesian"};

inline constexpr const char *kDefaultLanguage = "english";

// A Steam language name; "english" when the tag is absent or has no Steam language.
std::string map_language(const std::optional<std::string> &tag);

}  // namespace lapis_prepare

#endif

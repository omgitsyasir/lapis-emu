// The steam_settings/ files the emulator reads, made from a prepare request. Pure: no I/O.
// A port of lapis-launcher's emulator_files.rs, without its 256 KiB cap.
#ifndef LAPIS_PREPARE_STEAM_SETTINGS_HPP
#define LAPIS_PREPARE_STEAM_SETTINGS_HPP

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "errors.hpp"
#include "request.hpp"

namespace lapis_prepare {

inline constexpr const char *kSettings = "steam_settings";
inline constexpr const char *kAppIdFile = "steam_appid.txt";
inline constexpr const char *kImages = "achievement_images";
inline constexpr const char *kDefaultName = "Player";
inline constexpr std::size_t kMaxNameChars = 32;

// 1 to 10 ASCII digits, not all zeros.
bool valid_app_id(const std::string &id);
// "70" of "steam:70"; nothing for another namespace or an invalid id.
std::optional<std::string> app_id_from_canonical(const std::string &canonical);

// Drops control characters and '=', then trims white space at both ends.
std::string clean(const std::string &text);
// clean(), no leading '[', '#' or ';', at most 32 characters.
std::string clean_account_name(const std::string &text);

std::string user_ini(const PrepareRequest &request);
std::string app_ini(const std::vector<Dlc> &dlc);
// icon_values[i] is the "icon" member of achievement i ("" for none).
std::string achievements_json(const std::vector<Achievement> &achievements,
                              const std::vector<std::string> &icon_values);
// Nothing when no stat is written; unknown types are skipped with a log line.
std::optional<std::string> stats_json(const std::vector<Stat> &stats, const Log &log);
// "<index>.<ext>" with the source's extension lower-cased, or "<index>" when it has none.
std::string icon_file_name(std::size_t index, const std::string &icon_path);

struct PlannedFile {
    std::string rel_path;  // '/'-separated, relative to the staging folder
    std::string text;
    std::optional<std::filesystem::path> copy_from;  // an icon to copy instead of text
};

// Every file to write, per folder in `dirs` order. icon_usable[i] says whether achievement i's
// icon is copied. The request's app id must be valid.
std::vector<PlannedFile> plan_files(const PrepareRequest &request,
                                    const std::vector<std::string> &dirs,
                                    const std::vector<bool> &icon_usable, const Log &log);

}  // namespace lapis_prepare

#endif

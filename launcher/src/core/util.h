// Budokai 3 (Recomp) launcher: small helpers shared by the core and the screens.
#pragma once
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace b3 {
namespace fs = std::filesystem;

std::string trim(const std::string& s);
std::string lower(std::string s);
bool starts_with(const std::string& s, const std::string& p);
bool ends_with(const std::string& s, const std::string& p);
std::vector<std::string> split_lines(const std::string& s);

std::optional<std::string> read_file(const fs::path& p, size_t max_bytes = 64u << 20);
// Writes via a temporary file and rename, so a crash never leaves a half-written file.
bool write_file_atomic(const fs::path& p, const std::string& data);

std::string human_size(uint64_t bytes);             // "2.4 GB"
std::string human_duration(double seconds);         // "1 h 05 min", "4 min", "35 s"
std::string now_stamp();                            // "2026-12-24_1630" (local time)
std::string now_readable();                         // "2026-12-24 16:30"
int64_t unix_now();

// Folders. The program folder holds the launcher, install-engine.sh, setup.sh and VERSION (replaced on update).
// The data folder holds everything the player makes and keeps: the built game, saves, settings, logs.
fs::path home_dir();
fs::path program_dir();                             // folder of this executable (B3_PROGRAM_DIR overrides)
fs::path data_dir();                                // $XDG_DATA_HOME/budokai3-recomp (B3_DATA_DIR overrides)
fs::path game_dir();                                // data_dir()/game  (B3_GAME_DIR overrides)
fs::path work_dir();                                // data_dir()/work: build files (B3_WORK overrides; else set_build_location)
void set_build_location(const fs::path& root);      // Beta 2: "" = default; else work_dir() = root/budokai3-recomp-build
// Beta 3 "game files": the disc files (2.4 GB) may live on another drive. The saves (game/disc/mc0, mc1), settings and the
// built game always stay in game_dir().
void set_disc_location(const fs::path& root);       // "" = game/disc; else root/budokai3-recomp-disc
fs::path wanted_disc_dir();                         // where the disc files should be (the setting)
fs::path disc_files_dir();                          // where they are now: game/disc-location.txt says, else game/disc
fs::path logs_dir();                                // data_dir()/logs
fs::path backups_dir();                             // data_dir()/save-backups
std::string program_version();                      // program_dir()/VERSION, or "dev"

// True if 'p' is strictly inside 'root' (after making both absolute and normal). Used before every delete.
bool is_inside(const fs::path& p, const fs::path& root);
uint64_t folder_bytes(const fs::path& p);            // size of everything in it; 0 if it isn't there
}  // namespace b3

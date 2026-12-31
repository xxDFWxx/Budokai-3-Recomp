// Beta 2: "where to build". Lists the places the build files can go: internal storage and every mounted SD card or
// external drive, with free space and whether the drive can hold build files at all. Only the build files move; the
// game (with its disc files) and the saves stay on internal storage, because the game runs worse reading from an SD
// card (round 47: movie reads from the card stalled the game).
#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace b3 {
struct Mount {
    std::string device, dir, fstype;
};
// Parses /proc/self/mounts text ("device dir fstype options 0 0", with \040 for spaces).
std::vector<Mount> parse_mounts(const std::string& text);

struct StorageOption {
    std::string label;   // "Internal storage", "SD card (SD_1.5_TB)", "External drive (Backup)"
    std::filesystem::path root;  // "" for internal (= the default build folder); else the drive's mount folder
    std::string kind;    // "internal", "sd", "usb", "other"
    std::string fstype;
    uint64_t free_bytes = 0;
    bool usable = true;
    std::string note;    // one line for the player: why not usable, or what to expect
    bool fs_ok = true;     // a Linux filesystem (Beta 3: kept so the game files can be judged by their own rules)
    bool can_write = true;
};

// Filesystems that can hold the build (Linux permissions and links). exFAT, FAT and NTFS can't.
bool build_filesystem_ok(const std::string& fstype);

// mounts: parsed /proc/self/mounts. media_roots: folders whose direct children are removable-drive mount points
// (SteamOS: /run/media/<user> and /run/media). free_of / writable: injectable for tests.
std::vector<StorageOption> storage_options(const std::vector<Mount>& mounts, const std::vector<std::filesystem::path>& media_roots,
                                           const std::filesystem::path& internal_dir,
                                           const std::function<uint64_t(const std::filesystem::path&)>& free_of,
                                           const std::function<bool(const std::filesystem::path&)>& writable);
// The real thing: reads /proc/self/mounts, statvfs, access().
std::vector<StorageOption> storage_options_here();

// Why the chosen build location can't be used right now ("" = fine). location: LauncherConfig::build_location.
// A drive that isn't plugged in must never be "created" as an empty folder under /run/media.
std::string build_location_problem(const std::string& location, const std::vector<StorageOption>& options);
// Beta 3: the same list judged for the game files (2.4 GB of disc files): usable and notes by their own needs, not the build's.
std::vector<StorageOption> game_files_options(std::vector<StorageOption> options);
// Beta 3: the same for the game files (LauncherConfig::disc_location). Pass game_files_options(...).
std::string disc_location_problem(const std::string& location, const std::vector<StorageOption>& options);
constexpr uint64_t kDiscFilesBytes = 2400ull * 1000 * 1000;  // the disc files alone, when they're on their own drive

// Space needed by each part, from install-engine.sh's numbers (12 GB in all).
constexpr uint64_t kBuildFilesBytes = 8300ull * 1000 * 1000;  // build files 7 GB + tools and their cache 1.3 GB
constexpr uint64_t kGameFilesBytes = 2900ull * 1000 * 1000;   // disc files 2.4 GB + the game 0.5 GB (+ saves)

// Free-space check when the build files and the game may be on different drives. same_drive: both on one drive.
struct SpaceCheck {
    bool ok = true;
    std::vector<std::string> problems;
};
SpaceCheck check_space_split(bool same_drive, uint64_t free_build, uint64_t free_game, uint64_t used_build, uint64_t used_game);
}  // namespace b3

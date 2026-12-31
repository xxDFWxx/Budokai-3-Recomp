// Beta 3: mods and texture packs, the launcher side. The game's mod loader reads <mods>/enabled.txt (one mod folder
// per line, in load order, later lines win); this lists the mods folder and writes that file.
#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace b3 {
namespace fs = std::filesystem;

fs::path mods_dir();      // data_dir()/mods (handed to the game as PS2X_MODS_DIR)
fs::path textures_dir();  // data_dir()/textures (PS2X_TEXTURES_DIR); packs go in <it>/SLUS-20998/replacements

struct ModInfo {
    std::string folder;               // folder name inside the mods folder
    std::string name, author, version;  // from mod.txt (name falls back to the folder name)
    bool enabled = false;
    uint64_t files = 0;               // replacement files inside (not counting top-level files like mod.txt, or modes/)
};

// Every mod folder: the enabled ones first, in enabled.txt's order, then the rest alphabetically. Folders named in
// enabled.txt that don't exist are dropped (and dropped from the file on the next save).
std::vector<ModInfo> list_mods(const fs::path& dir);
// enabled.txt's contents for this list (enabled mods in list order).
std::string enabled_text(const std::vector<ModInfo>& mods);
// Writes enabled.txt (new file, then renamed over the old one). Creates the mods folder if needed.
bool save_enabled(const fs::path& dir, const std::vector<ModInfo>& mods, std::string* err);
// Texture pack folder for the game, and whether any pack files are in it.
fs::path texture_pack_dir();  // textures_dir()/SLUS-20998/replacements
uint64_t count_files(const fs::path& dir, uint64_t stop_at = 100000);
}  // namespace b3

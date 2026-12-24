// Memory card backups. The game keeps its cards in game/disc/mc0 and mc1 (as in the alpha).
// Rules: back up before every install, update, restore and uninstall; check every copy; never delete a card
// that hasn't been copied and checked first.
#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace b3 {
namespace fs = std::filesystem;

struct SaveBackup {
    fs::path path;
    std::string label;   // "2026-12-24 16:30 (before update)"
    uint64_t bytes = 0;
};

fs::path card_dir(int slot);                       // game_dir()/disc/mc<slot>
bool cards_have_data();
// Copies mc0/mc1 into backups_dir()/<stamp>-<reason>/ and checks the copy byte for byte. Returns the folder.
bool backup_saves(const std::string& reason, fs::path* out, std::string* err);
std::vector<SaveBackup> list_backups();            // newest first
// Backs up the current cards first ("before-restore"), then replaces them with the backup's.
bool restore_saves(const SaveBackup& b, std::string* err);
// Byte-for-byte comparison of two folders (same files, same contents).
bool same_tree(const fs::path& a, const fs::path& b);

// Alpha installs (install.sh's <package>/game with .installed and saves in disc/mc0, mc1), so their saves can be
// brought across. Looks a few folders deep under 'roots' (default: home, Downloads, Desktop, Games, SD cards).
// Only folders whose cards hold files; never our own game folder.
std::vector<fs::path> find_alpha_installs(const std::vector<fs::path>& roots = {}, int max_depth = 3);
// Copies an alpha install's cards into ours. Our current cards are backed up first; a copy of the imported cards
// also goes into the backups ("from-alpha"). The old folder is only read.
bool import_alpha_saves(const fs::path& old_game, std::string* err);
}  // namespace b3

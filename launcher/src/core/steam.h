// Steam and desktop integration, starting the game, logs, uninstall.
#pragma once
#include <filesystem>
#include <string>

#include "shortcuts.h"

namespace b3 {
namespace fs = std::filesystem;

inline constexpr const char* kSteamName = "Budokai 3 (Recomp)";  // decided 2026-12-24

bool started_from_steam();     // Steam sets SteamGameId / SteamEnv for everything it starts
bool in_game_mode();           // gamescope (Steam Deck Game Mode, Big Picture on gamescope)
bool game_installed();         // game_dir() has ps2EntryRunner, run.sh and .installed

fs::path desktop_entry_path(); // ~/.local/share/applications/budokai3-recomp.desktop
bool write_desktop_entry(std::string* err);
// What adding would do: nothing (already there), change the old entry, or add a new one. Read-only.
ShortcutPlan steam_plan();
// Carries the plan out. Add: SteamOS's steamos-add-to-steam with the menu entry. Reuse: closes Steam, changes the old entry,
// starts Steam again (Steam rewrites its list while running). Can take a minute. false + *err (what to do by hand) if it can't.
bool add_to_steam(const ShortcutPlan& plan, std::string* err);

// Replaces this process with game/run.sh (so Steam keeps tracking the game). Only returns on failure.
bool exec_game(bool debug, std::string* err);
// Copies the newest game log and install log to ~/Desktop/budokai3-logs-<stamp>/. Returns the folder.
bool copy_logs_to_desktop(fs::path* out, std::string* err);
fs::path newest_install_log();

// Opens a folder or web page in Desktop Mode (xdg-open). In Game Mode there's nothing to open it with.
bool open_external(const std::string& what);

// Removes the built game, logs, downloads and the build files. With keep_saves, the saves are backed up
// first and the save-backups folder stays. Never touches the player's ISO or anything outside our folders.
bool uninstall(bool keep_saves, std::string* summary, std::string* err);
}  // namespace b3

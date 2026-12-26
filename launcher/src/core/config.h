// The two settings files: game/settings.txt (read by the game) and launcher.ini (the launcher's own choices).
#pragma once
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace b3 {
namespace fs = std::filesystem;

// game/settings.txt, same format install-engine.sh writes: "key = value    # comment".
struct PictureSettings {
    std::string widescreen = "4:3";  // 4:3, 16:10, 16:9, auto
    int upscale = 1;                 // 1, 2, 3
};
struct Choice { std::string value, label, detail; };
const std::vector<Choice>& widescreen_choices();
const std::vector<Choice>& upscale_choices();

PictureSettings parse_picture_settings(const std::string& text);
// Replaces the two values in 'old_text' (keeping comments and other lines), or writes a fresh file if empty.
std::string render_picture_settings(const std::string& old_text, const PictureSettings& s);
PictureSettings load_picture_settings(const fs::path& file);
bool save_picture_settings(const fs::path& file, const PictureSettings& s);

// launcher.ini in the data folder. Unknown keys are kept.
struct LauncherConfig {
    bool always_show_screen = false;  // decided 2026-12-24: straight into the game after the first run
    bool check_updates = true;        // decided: on, notify only, never downloads without permission
    bool debug_mode = false;          // B3_DEBUG=1 for bug reports
    std::string disc_path;            // the ISO the game was built from
    bool install_in_progress = false; // set while install-engine.sh runs; a later start offers "Resume"
    std::string snooze_version;       // "Not now" on this version...
    int64_t snooze_until = 0;         // ...until this time (unix seconds)
    std::string pending_update_archive;  // downloaded and checked, waiting to be unpacked
    bool rebuild_pending = false;     // program files replaced; install-engine.sh must run again
    std::map<std::string, std::string> extra;
};
LauncherConfig parse_launcher_config(const std::string& text);
std::string render_launcher_config(const LauncherConfig& c);
fs::path launcher_config_path();
LauncherConfig load_launcher_config();
bool save_launcher_config(const LauncherConfig& c);
}  // namespace b3

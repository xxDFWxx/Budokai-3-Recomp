// The two settings files: game/settings.txt (read by the game) and launcher.ini (the launcher's own choices).
#pragma once
#include <array>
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
    // Beta 2: graphics, colour and sound. Defaults are the original look and full volume. Keys and accepted values
    // match the game's reader (beta2/graphics/player_settings.cpp).
    bool fxaa = false;
    bool sharpen = false;
    int sharpen_strength = 50;       // 0..100
    int brightness = 50, contrast = 50, saturation = 50, gamma = 50;  // 0..100, 50 = unchanged
    int volume = 100;                // 0..100
    bool low_delay = false;          // sound_timing: false = steady (200 ms queued), true = low_delay (100 ms, as Beta 1)
    bool rumble = true;              // vibration on/off
    int rumble_strength = 100;       // 0..100
    // Beta 3: texture packs (on: use a pack if one is installed) and saving the game's textures for pack makers.
    bool texture_packs = true;
    bool texture_dump = false;
    bool keep_pitch = false;          // Beta 3 (A2): catching up keeps the music's pitch (SoundTouch time-stretch)
    // Beta 3 (A5): "" = the default (the button gives itself; the Beta 1/2 keys).
    std::array<std::string, 16> button_to{};
    std::array<std::string, 16> keys{};
};
std::string button_target(const PictureSettings& s, int i);   // the name button i gives
void step_button(PictureSettings& s, int i, int direction);    // cycles through the 16 buttons
std::string keys_of(const PictureSettings& s, int i);         // the key list in use for button i
void set_keys(PictureSettings& s, int i, const std::string& list);
void reset_controls(PictureSettings& s);
bool controls_changed(const PictureSettings& s);
// Beta 3 (A5) controls, as the game reads them (runtime host/controls.cpp): button_<name> = which PS2 button this one gives,
// keys_<name> = keyboard keys ("none", or up to 4 names separated by spaces). Index = control_buttons() order.
struct ControlButton { const char* name; const char* label; const char* deck; const char* default_keys; };
const std::vector<ControlButton>& control_buttons();
const std::vector<std::pair<const char*, int>>& key_names();  // game key name -> raylib key code
int key_code_of(const std::string& name);                     // 0 if unknown
std::string key_name_of(int code);                            // "" if the game has no name for it
std::string key_label(const std::string& name);               // "X", "Space", "Left shift", "Keypad 0"
bool valid_key_list(const std::string& v);
std::string normal_key_list(const std::string& v);            // lower case, single spaces, duplicates removed
struct Choice { std::string value, label, detail; };
const std::vector<Choice>& widescreen_choices();
const std::vector<Choice>& upscale_choices();

// The "Graphics and sound" screen: one row per value, adjusted with left/right.
struct OptionRow { std::string key, label, detail; };
const std::vector<OptionRow>& game_option_rows();
std::string option_value_label(const PictureSettings& s, const std::string& key);  // e.g. "On", "8x", "60"
void step_option(PictureSettings& s, const std::string& key, int direction);      // +1 / -1, clamped (no wrap)
void reset_colour(PictureSettings& s);                                            // brightness..gamma back to 50
bool colour_changed(const PictureSettings& s);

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
    // Beta 2: where the build files go. Empty = the default (inside the data folder on internal storage). Otherwise a
    // folder on another drive; the build folder is <build_location>/budokai3-recomp-build. The game and saves stay put.
    std::string build_location;
    // Beta 3: where the disc files go. Empty = game/disc on internal storage; otherwise a drive's folder, and the disc files
    // are in <disc_location>/budokai3-recomp-disc. Saves, settings and the built game stay internal.
    std::string disc_location;
    std::map<std::string, std::string> extra;
};
LauncherConfig parse_launcher_config(const std::string& text);
std::string render_launcher_config(const LauncherConfig& c);
fs::path launcher_config_path();
LauncherConfig load_launcher_config();
bool save_launcher_config(const LauncherConfig& c);
}  // namespace b3

#include "config.h"

#include <cstdlib>
#include <sstream>

#include "util.h"

namespace b3 {
const std::vector<Choice>& widescreen_choices() {
    static const std::vector<Choice> c = {
        {"4:3", "4:3", "Like the original game"},
        {"16:10", "16:10", "Fills the Steam Deck screen (camera widened)"},
        {"16:9", "16:9", "Fills most TVs and monitors (camera widened)"},
        {"auto", "Auto", "Follows the game window's shape"},
    };
    return c;
}
const std::vector<Choice>& upscale_choices() {
    static const std::vector<Choice> c = {
        {"1", "1x", "The PS2's own resolution (fastest)"},
        {"2", "2x", "Sharper (full speed on a Steam Deck)"},
        {"3", "3x", "Sharpest (heavy stages may dip slightly on a Steam Deck)"},
    };
    return c;
}

static bool valid_ws(const std::string& v) {
    for (const auto& c : widescreen_choices()) if (c.value == v) return true;
    return false;
}

static std::string value_of(const std::string& line, std::string* key) {
    std::string l = line;
    if (auto h = l.find('#'); h != std::string::npos) l.resize(h);
    auto eq = l.find('=');
    if (eq == std::string::npos) return "";
    *key = trim(l.substr(0, eq));
    return trim(l.substr(eq + 1));
}

PictureSettings parse_picture_settings(const std::string& text) {
    PictureSettings s;
    for (const auto& line : split_lines(text)) {
        std::string key, v = value_of(line, &key);
        if (key == "widescreen" && valid_ws(v)) s.widescreen = v;
        if (key == "upscale" && (v == "1" || v == "2" || v == "3")) s.upscale = v[0] - '0';
    }
    return s;
}

std::string render_picture_settings(const std::string& old_text, const PictureSettings& s) {
    const std::string ws_line = "widescreen = " + s.widescreen +
                                "    # 4:3 (original), 16:10 (Steam Deck screen), 16:9 (most TVs/monitors), auto (follows the window)";
    const std::string up_line = "upscale = " + std::to_string(s.upscale) + "    # 1 (PS2 resolution), 2, 3 (sharper)";
    if (trim(old_text).empty()) {
        return "# Budokai 3 recomp settings, written by the launcher on " + now_readable() +
               ". Change them in the launcher's Settings,\n"
               "# or edit this file. A Steam launch option wins over this file, e.g.  PS2X_WIDESCREEN=16:9 %command%\n"
               "# Wide shapes widen the camera; movies stay 4:3 with side bars; health bars, text and menus are stretched sideways for now (known issue).\n" +
               ws_line + "\n" + up_line + "\n";
    }
    std::string out;
    bool have_ws = false, have_up = false;
    for (const auto& line : split_lines(old_text)) {
        std::string key;
        value_of(line, &key);
        if (key == "widescreen") { out += ws_line + "\n"; have_ws = true; }
        else if (key == "upscale") { out += up_line + "\n"; have_up = true; }
        else out += line + "\n";
    }
    if (!have_ws) out += ws_line + "\n";
    if (!have_up) out += up_line + "\n";
    return out;
}

PictureSettings load_picture_settings(const fs::path& file) {
    return parse_picture_settings(read_file(file, 1 << 16).value_or(""));
}

bool save_picture_settings(const fs::path& file, const PictureSettings& s) {
    const std::string old = read_file(file, 1 << 16).value_or("");
    return write_file_atomic(file, render_picture_settings(old, s));
}

static bool as_bool(const std::string& v) { return v == "1" || lower(v) == "true" || lower(v) == "yes"; }

LauncherConfig parse_launcher_config(const std::string& text) {
    LauncherConfig c;
    for (const auto& line : split_lines(text)) {
        std::string t = trim(line);
        if (t.empty() || t[0] == '#') continue;
        auto eq = t.find('=');
        if (eq == std::string::npos) continue;
        std::string k = trim(t.substr(0, eq)), v = trim(t.substr(eq + 1));
        if (k == "always_show_screen") c.always_show_screen = as_bool(v);
        else if (k == "check_updates") c.check_updates = as_bool(v);
        else if (k == "debug_mode") c.debug_mode = as_bool(v);
        else if (k == "disc_path") c.disc_path = v;
        else if (k == "install_in_progress") c.install_in_progress = as_bool(v);
        else if (k == "snooze_version") c.snooze_version = v;
        else if (k == "snooze_until") c.snooze_until = std::strtoll(v.c_str(), nullptr, 10);
        else if (k == "pending_update_archive") c.pending_update_archive = v;
        else if (k == "rebuild_pending") c.rebuild_pending = as_bool(v);
        else c.extra[k] = v;
    }
    return c;
}

std::string render_launcher_config(const LauncherConfig& c) {
    std::ostringstream o;
    o << "# Budokai 3 (Recomp) launcher settings. Written by the launcher; safe to edit while it's closed.\n";
    o << "always_show_screen = " << (c.always_show_screen ? 1 : 0) << "\n";
    o << "check_updates = " << (c.check_updates ? 1 : 0) << "\n";
    o << "debug_mode = " << (c.debug_mode ? 1 : 0) << "\n";
    o << "disc_path = " << c.disc_path << "\n";
    o << "install_in_progress = " << (c.install_in_progress ? 1 : 0) << "\n";
    o << "snooze_version = " << c.snooze_version << "\n";
    o << "snooze_until = " << c.snooze_until << "\n";
    o << "pending_update_archive = " << c.pending_update_archive << "\n";
    o << "rebuild_pending = " << (c.rebuild_pending ? 1 : 0) << "\n";
    for (const auto& [k, v] : c.extra) o << k << " = " << v << "\n";
    return o.str();
}

fs::path launcher_config_path() { return data_dir() / "launcher.ini"; }
LauncherConfig load_launcher_config() { return parse_launcher_config(read_file(launcher_config_path(), 1 << 16).value_or("")); }
bool save_launcher_config(const LauncherConfig& c) { return write_file_atomic(launcher_config_path(), render_launcher_config(c)); }
}  // namespace b3

#include "config.h"

#include <algorithm>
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

const std::vector<OptionRow>& game_option_rows() {
    static const std::vector<OptionRow> r = {
        {"sharpen", "Sharpening", "Crisper edges (AMD CAS). Off is the original look"},
        {"sharpen_strength", "Sharpening strength", "How strong the sharpening is, when it's on"},
        {"fxaa", "Smooth edges (FXAA)", "Softens jagged edges a little"},
        {"brightness", "Brightness", "50 is the original"},
        {"contrast", "Contrast", "50 is the original"},
        {"saturation", "Colour strength", "50 is the original"},
        {"gamma", "Gamma", "50 is the original"},
        {"volume", "Volume", "The game's sound, 0 to 100"},
        {"sound_timing", "Sound timing", "Steady: smoothest music. Low delay: choose this if hits sound late"},
        {"rumble", "Vibration", "Controller vibration (Steam's own vibration setting also applies)"},
        {"rumble_strength", "Vibration strength", "How strong the vibration is, when it's on"},
    };
    return r;
}

static int* int_field(PictureSettings& s, const std::string& key) {
    if (key == "sharpen_strength") return &s.sharpen_strength;
    if (key == "brightness") return &s.brightness;
    if (key == "contrast") return &s.contrast;
    if (key == "saturation") return &s.saturation;
    if (key == "gamma") return &s.gamma;
    if (key == "volume") return &s.volume;
    if (key == "rumble_strength") return &s.rumble_strength;
    return nullptr;
}

std::string option_value_label(const PictureSettings& s, const std::string& key) {
    if (key == "sharpen") return s.sharpen ? "On" : "Off";
    if (key == "fxaa") return s.fxaa ? "On" : "Off";
    if (key == "rumble") return s.rumble ? "On" : "Off";
    if (key == "sound_timing") return s.low_delay ? "Low delay" : "Steady (default)";
    if (int* v = int_field(const_cast<PictureSettings&>(s), key)) return std::to_string(*v);
    return "";
}

void step_option(PictureSettings& s, const std::string& key, int direction) {
    const int d = direction > 0 ? 1 : -1;
    if (key == "sharpen") { s.sharpen = !s.sharpen; return; }
    if (key == "fxaa") { s.fxaa = !s.fxaa; return; }
    if (key == "rumble") { s.rumble = !s.rumble; return; }
    if (key == "sound_timing") { s.low_delay = !s.low_delay; return; }
    if (int* v = int_field(s, key)) {
        const int step = (key == "volume" || key == "rumble_strength") ? 10 : 5;
        *v = std::clamp(*v + d * step, 0, 100);
    }
}

void reset_colour(PictureSettings& s) { s.brightness = s.contrast = s.saturation = s.gamma = 50; }
bool colour_changed(const PictureSettings& s) {
    return s.brightness != 50 || s.contrast != 50 || s.saturation != 50 || s.gamma != 50;
}

// Same rule as the game's reader: plain decimal digits (at most 3), within 0..100.
static bool parse_percent(const std::string& v, int* out) {
    if (v.empty() || v.size() > 3) return false;
    for (char ch : v) if (ch < '0' || ch > '9') return false;
    const int n = std::atoi(v.c_str());
    if (n > 100) return false;
    *out = n;
    return true;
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
        key = lower(key);  // the game reads key names in any case
        if (key == "widescreen" && valid_ws(v)) s.widescreen = v;
        if (key == "upscale" && (v == "1" || v == "2" || v == "3")) s.upscale = v[0] - '0';
        if (key == "fxaa" && (v == "on" || v == "off")) s.fxaa = v == "on";
        if (key == "sharpen" && (v == "on" || v == "off")) s.sharpen = v == "on";
        if (key == "rumble" && (v == "on" || v == "off")) s.rumble = v == "on";
        if (key == "texture_packs" && (v == "on" || v == "off")) s.texture_packs = v == "on";
        if (key == "texture_dump" && (v == "on" || v == "off")) s.texture_dump = v == "on";
        if (key == "sound_timing" && (v == "steady" || v == "smooth200")) s.low_delay = false;
        if (key == "sound_timing" && (v == "low_delay" || v == "classic")) s.low_delay = true;
        if (int* f = int_field(s, key)) parse_percent(v, f);
    }
    return s;
}

namespace {
// The Beta 2 lines: key, the value as written, whether it's the default, and its comment.
struct Line { std::string key, value; bool is_default; std::string comment; };
std::vector<Line> beta2_lines(const PictureSettings& s) {
    return {
        {"fxaa", s.fxaa ? "on" : "off", !s.fxaa, "off or on: smooths jagged edges"},
        {"sharpen", s.sharpen ? "on" : "off", !s.sharpen, "off or on: sharper picture (CAS)"},
        {"sharpen_strength", std::to_string(s.sharpen_strength), s.sharpen_strength == 50, "0 to 100, when sharpen is on"},
        {"brightness", std::to_string(s.brightness), s.brightness == 50, "0 to 100, 50 is the original"},
        {"contrast", std::to_string(s.contrast), s.contrast == 50, "0 to 100, 50 is the original"},
        {"saturation", std::to_string(s.saturation), s.saturation == 50, "0 to 100, 50 is the original"},
        {"gamma", std::to_string(s.gamma), s.gamma == 50, "0 to 100, 50 is the original"},
        {"volume", std::to_string(s.volume), s.volume == 100, "0 to 100"},
        {"sound_timing", s.low_delay ? "low_delay" : "steady", !s.low_delay, "steady (smoothest music) or low_delay (if hits sound late)"},
        {"rumble", s.rumble ? "on" : "off", s.rumble, "on or off: controller vibration"},
        {"rumble_strength", std::to_string(s.rumble_strength), s.rumble_strength == 100, "0 to 100, when rumble is on"},
        {"texture_packs", s.texture_packs ? "on" : "off", s.texture_packs, "on or off: use a texture pack if one is installed"},
        {"texture_dump", s.texture_dump ? "on" : "off", !s.texture_dump, "off or on: save the game's textures for pack makers (slow)"},
    };
}
}  // namespace

std::string render_picture_settings(const std::string& old_text, const PictureSettings& s) {
    const std::string ws_line = "widescreen = " + s.widescreen +
                                "    # 4:3 (original), 16:10 (Steam Deck screen), 16:9 (most TVs/monitors), auto (follows the window)";
    const std::string up_line = "upscale = " + std::to_string(s.upscale) + "    # 1 (PS2 resolution), 2, 3 (sharper)";
    const std::vector<Line> extra = beta2_lines(s);
    auto line_of = [](const Line& l) { return l.key + " = " + l.value + "    # " + l.comment; };
    // Beta 2 keys are only written when they differ from the default, or were already in the file, so a Beta 1 style
    // file stays as it was until the player changes something.
    if (trim(old_text).empty()) {
        std::string out = "# Budokai 3 recomp settings, written by the launcher on " + now_readable() +
                          ". Change them in the launcher's Settings,\n"
                          "# or edit this file. A Steam launch option wins over this file, e.g.  PS2X_WIDESCREEN=16:9 %command%\n"
                          "# Wide shapes widen the camera; movies stay 4:3 with side bars; health bars, text and menus are stretched sideways for now (known issue).\n" +
                          ws_line + "\n" + up_line + "\n";
        for (const auto& l : extra) if (!l.is_default) out += line_of(l) + "\n";
        return out;
    }
    std::string out;
    bool have_ws = false, have_up = false;
    std::vector<bool> have(extra.size(), false);
    for (const auto& line : split_lines(old_text)) {
        std::string key;
        value_of(line, &key);
        key = lower(key);
        if (key == "widescreen") { if (!have_ws) out += ws_line + "\n"; have_ws = true; continue; }
        if (key == "upscale") { if (!have_up) out += up_line + "\n"; have_up = true; continue; }
        bool handled = false;
        for (size_t i = 0; i < extra.size(); ++i) {
            if (key != extra[i].key) continue;
            if (!have[i]) out += line_of(extra[i]) + "\n";  // one line per key, at the first place it appeared
            have[i] = true;
            handled = true;
        }
        if (!handled) out += line + "\n";
    }
    if (!have_ws) out += ws_line + "\n";
    if (!have_up) out += up_line + "\n";
    for (size_t i = 0; i < extra.size(); ++i)
        if (!have[i] && !extra[i].is_default) out += line_of(extra[i]) + "\n";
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
        else if (k == "build_location") c.build_location = v;
        else if (k == "disc_location") c.disc_location = v;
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
    if (!c.build_location.empty()) o << "build_location = " << c.build_location << "\n";
    if (!c.disc_location.empty()) o << "disc_location = " << c.disc_location << "\n";
    for (const auto& [k, v] : c.extra) o << k << " = " << v << "\n";
    return o.str();
}

fs::path launcher_config_path() { return data_dir() / "launcher.ini"; }
LauncherConfig load_launcher_config() { return parse_launcher_config(read_file(launcher_config_path(), 1 << 16).value_or("")); }
bool save_launcher_config(const LauncherConfig& c) { return write_file_atomic(launcher_config_path(), render_launcher_config(c)); }
}  // namespace b3

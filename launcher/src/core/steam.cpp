#include "mods.h"
#include "steam.h"

#include <unistd.h>

#include <cstdlib>
#include <vector>

#include "proc.h"
#include "saves.h"
#include "util.h"

namespace b3 {
static std::string env(const char* n) {
    const char* v = std::getenv(n);
    return v ? v : "";
}

bool started_from_steam() { return !env("SteamGameId").empty() || env("SteamEnv") == "1" || !env("SteamAppId").empty(); }
bool in_game_mode() { return !env("GAMESCOPE_WAYLAND_DISPLAY").empty() || lower(env("XDG_CURRENT_DESKTOP")) == "gamescope"; }

bool game_installed() {
    std::error_code ec;
    const fs::path g = game_dir();
    return fs::exists(g / "ps2EntryRunner", ec) && fs::exists(g / "run.sh", ec) && fs::exists(g / ".installed", ec);
}

fs::path desktop_entry_path() { return home_dir() / ".local" / "share" / "applications" / "budokai3-recomp.desktop"; }

static std::string launcher_exe() {
    std::error_code ec;
    fs::path p = fs::read_symlink("/proc/self/exe", ec);
    return ec ? (program_dir() / "budokai3-launcher").string() : p.string();
}

bool write_desktop_entry(std::string* err) {
    const std::string body = std::string("[Desktop Entry]\nType=Application\nName=") + kSteamName +
                             "\nComment=Dragon Ball Z Budokai 3, built from your own disc\n"
                             "Exec=\"" + launcher_exe() + "\"\nPath=" + program_dir().string() +
                             "\nTerminal=false\nCategories=Game;\n";
    if (!write_file_atomic(desktop_entry_path(), body)) {
        if (err) *err = "Couldn't write " + desktop_entry_path().string();
        return false;
    }
    return true;
}

ShortcutPlan steam_plan() { return plan_shortcut(steam_dir(), kSteamName, launcher_exe()); }

static bool steam_running() { return run_and_wait({"pgrep", "-x", "steam"}, nullptr, 5) == 0; }

static bool start_steam() {
    // Its own systemd unit, so Steam doesn't end with this program.
    return run_and_wait({"systemd-run", "--user", "--collect", "--quiet", "steam", "-silent"}, nullptr, 10) == 0;
}

static bool reuse_shortcut(const ShortcutPlan& plan, std::string* err) {
    if (in_game_mode()) {
        if (err) *err = "Steam has to close for this, so do it in Desktop Mode: start this program there with Select held.";
        return false;
    }
    const bool was_running = steam_running();
    if (was_running) {
        run_and_wait({"steam", "-shutdown"}, nullptr, 20);
        for (int i = 0; i < 90 && steam_running(); i++) sleep(1);
        if (steam_running()) {
            if (err) *err = "Steam didn't close, so its list wasn't changed. Close Steam (Steam > Exit), then try again.";
            return false;
        }
    }
    const bool ok = apply_shortcut_plan(plan, kSteamName, launcher_exe(), program_dir().string() + "/", desktop_entry_path().string(), err);
    if (was_running && !start_steam() && ok) {
        if (err) *err = "The shortcut now starts this version. Steam didn't open again by itself: please open it.";
        return false;
    }
    return ok;
}

bool add_to_steam(const ShortcutPlan& plan, std::string* err) {
    if (plan.kind == ShortcutPlan::AlreadyThere) return true;
    if (!write_desktop_entry(err)) return false;
    if (plan.kind == ShortcutPlan::Reuse) return reuse_shortcut(plan, err);
    // steamos-add-to-steam is part of SteamOS; it asks the running Steam to add the entry.
    if (run_and_wait({"steamos-add-to-steam", desktop_entry_path().string()}, nullptr, 30) == 0) return true;
    if (err)
        *err = "Couldn't add it automatically. In Desktop Mode: open Steam, Games > Add a Non-Steam Game to My Library, "
               "tick \"" + std::string(kSteamName) + "\", then Add Selected Programs.";
    return false;
}

bool exec_game(bool debug, std::string* err) {
    const fs::path g = game_dir();
    const fs::path run = g / "run.sh";
    std::error_code ec;
    if (!fs::exists(run, ec)) { if (err) *err = "The game isn't built yet (game/run.sh is missing)."; return false; }
    if (chdir(g.c_str()) != 0) { if (err) *err = "Can't open " + g.string(); return false; }
    if (debug) setenv("B3_DEBUG", "1", 1);
    // Beta 3: where the game finds mods and texture packs (a Steam launch option still wins).
    setenv("PS2X_MODS_DIR", mods_dir().c_str(), 0);
    setenv("PS2X_TEXTURES_DIR", textures_dir().c_str(), 0);
    const std::string r = run.string();
    execl("/bin/bash", "bash", r.c_str(), static_cast<char*>(nullptr));
    if (err) *err = "Couldn't start the game.";
    return false;
}

fs::path newest_install_log() {
    fs::path best;
    std::error_code ec;
    for (auto& e : fs::directory_iterator(logs_dir(), ec)) {
        const std::string n = e.path().filename().string();
        if (starts_with(n, "install-") && (best.empty() || n > best.filename().string())) best = e.path();
    }
    return best;
}

bool copy_logs_to_desktop(fs::path* out, std::string* err) {
    std::error_code ec;
    fs::path desk = home_dir() / "Desktop";
    if (!fs::is_directory(desk, ec)) desk = home_dir();
    const fs::path dst = desk / ("budokai3-logs-" + now_stamp());
    fs::create_directories(dst, ec);
    int copied = 0;
    for (const fs::path& f : {game_dir() / "budokai3-log.txt", game_dir() / "budokai3-log.txt.1", newest_install_log(),
                              game_dir() / "settings.txt"}) {
        if (f.empty() || !fs::exists(f, ec)) continue;
        fs::copy_file(f, dst / f.filename(), fs::copy_options::overwrite_existing, ec);
        if (!ec) copied++;
    }
    if (copied == 0) {
        fs::remove(dst, ec);
        if (err) *err = "There are no logs yet. Start the game once (with Bug report mode on, for the most detail).";
        return false;
    }
    if (out) *out = dst;
    return true;
}

bool open_external(const std::string& what) {
    if (in_game_mode()) return false;
    std::string out;
    return run_and_wait({"xdg-open", what}, &out, 10) == 0;
}

bool uninstall(bool keep_saves, std::string* summary, std::string* err) {
    std::error_code ec;
    const fs::path data = data_dir();
    // Our own folder names only, so a wrong environment variable can never point this at something else.
    if (data.filename() != "budokai3-recomp" && std::getenv("B3_DATA_DIR") == nullptr) {
        if (err) *err = "Unexpected data folder " + data.string() + "; nothing was removed.";
        return false;
    }
    fs::path backup;
    if (cards_have_data() && !backup_saves("uninstall", &backup, err)) return false;
    std::vector<fs::path> remove = {game_dir(), logs_dir(), data / "downloads", data / "update-staging", data / "work"};
    if (!keep_saves) remove.push_back(backups_dir());
    // Beta 2: build files moved to another drive (Settings > Build files). Only our own folder name is ever removed there.
    const fs::path moved = work_dir();
    const bool moved_ok = moved != data / "work" && moved.filename() == "budokai3-recomp-build";
    if (moved_ok) remove.push_back(moved);
    // Beta 3: disc files on another drive (Settings > Game files). Again only our own folder name, and read before game/ goes.
    const fs::path disc_elsewhere = disc_files_dir();
    const bool disc_ok = disc_elsewhere != game_dir() / "disc" && disc_elsewhere.filename() == "budokai3-recomp-disc";
    if (disc_ok) remove.push_back(disc_elsewhere);
    std::string done;
    for (const auto& p : remove) {
        if (!fs::exists(p, ec)) continue;
        if (!is_inside(p, data) && !(moved_ok && p == moved) && !(disc_ok && p == disc_elsewhere)) continue;
        fs::remove_all(p, ec);
        if (ec) { if (err) *err = "Couldn't remove " + p.string() + ": " + ec.message(); return false; }
        done += "  " + p.string() + "\n";
    }
    // The alpha's menu entry has the same file name: remove it only if it's ours.
    if (read_file(desktop_entry_path(), 1 << 16).value_or("").find(launcher_exe()) != std::string::npos) fs::remove(desktop_entry_path(), ec);
    fs::remove(data / "launcher.ini", ec);
    if (summary) {
        *summary = "Removed:\n" + done;
        if (keep_saves && !backup.empty()) *summary += "Your saves are kept in " + backups_dir().string() + "\n";
        *summary += "Still there: this program's folder (" + program_dir().string() + ", delete it yourself if you like), "
                    "your disc image, and the Steam shortcut (remove it in Steam: Manage > Remove non-Steam game).";
    }
    return true;
}
}  // namespace b3

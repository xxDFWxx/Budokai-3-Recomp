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

bool add_to_steam(std::string* err) {
    if (!write_desktop_entry(err)) return false;
    std::string out;
    // steamos-add-to-steam is part of SteamOS; it asks the running Steam to add the entry.
    if (run_and_wait({"steamos-add-to-steam", desktop_entry_path().string()}, &out, 30) == 0) return true;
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
    std::vector<fs::path> remove = {game_dir(), logs_dir(), data / "downloads", data / "update-staging"};
    const fs::path work = program_dir() / "work";
    if (fs::exists(program_dir() / "install.sh", ec) && fs::exists(program_dir() / "VERSION", ec)) remove.push_back(work);
    if (!keep_saves) remove.push_back(backups_dir());
    std::string done;
    for (const auto& p : remove) {
        if (!fs::exists(p, ec)) continue;
        const bool ours = is_inside(p, data) || (p == work && is_inside(work, program_dir()));
        if (!ours) continue;
        fs::remove_all(p, ec);
        if (ec) { if (err) *err = "Couldn't remove " + p.string() + ": " + ec.message(); return false; }
        done += "  " + p.string() + "\n";
    }
    fs::remove(desktop_entry_path(), ec);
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

#include "util.h"

#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <sstream>

namespace b3 {

std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) a++;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) b--;
    return s.substr(a, b - a);
}

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool starts_with(const std::string& s, const std::string& p) { return s.compare(0, p.size(), p) == 0; }
bool ends_with(const std::string& s, const std::string& p) {
    return s.size() >= p.size() && s.compare(s.size() - p.size(), p.size(), p) == 0;
}

std::vector<std::string> split_lines(const std::string& s) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (c == '\n') { out.push_back(cur); cur.clear(); }
        else if (c != '\r') cur += c;
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

std::optional<std::string> read_file(const fs::path& p, size_t max_bytes) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return std::nullopt;
    std::string data;
    char buf[65536];
    while (f && data.size() < max_bytes) {
        f.read(buf, sizeof buf);
        data.append(buf, static_cast<size_t>(f.gcount()));
    }
    if (data.size() > max_bytes) data.resize(max_bytes);
    return data;
}

bool write_file_atomic(const fs::path& p, const std::string& data) {
    std::error_code ec;
    if (p.has_parent_path()) fs::create_directories(p.parent_path(), ec);
    fs::path tmp = p;
    tmp += ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) return false;
        f.write(data.data(), static_cast<std::streamsize>(data.size()));
        f.flush();
        if (!f) return false;
    }
    fs::rename(tmp, p, ec);
    if (ec) { fs::remove(tmp, ec); return false; }
    return true;
}

std::string human_size(uint64_t bytes) {
    char buf[64];
    const double gb = bytes / 1e9, mb = bytes / 1e6;
    if (gb >= 1.0) std::snprintf(buf, sizeof buf, "%.1f GB", gb);
    else if (mb >= 1.0) std::snprintf(buf, sizeof buf, "%.0f MB", mb);
    else std::snprintf(buf, sizeof buf, "%llu KB", static_cast<unsigned long long>((bytes + 999) / 1000));
    return buf;
}

std::string human_duration(double seconds) {
    if (seconds < 0) seconds = 0;
    const long s = static_cast<long>(seconds + 0.5);
    char buf[64];
    if (s < 60) std::snprintf(buf, sizeof buf, "%ld s", s);
    else if (s < 3600) std::snprintf(buf, sizeof buf, "%ld min", (s + 30) / 60);
    else std::snprintf(buf, sizeof buf, "%ld h %02ld min", s / 3600, (s % 3600) / 60);
    return buf;
}

static std::string fmt_time(const char* f) {
    std::time_t t = std::time(nullptr);
    std::tm tm{};
    localtime_r(&t, &tm);
    char buf[64];
    std::strftime(buf, sizeof buf, f, &tm);
    return buf;
}
std::string now_stamp() { return fmt_time("%Y-%m-%d_%H%M%S"); }
std::string now_readable() { return fmt_time("%Y-%m-%d %H:%M"); }
int64_t unix_now() { return static_cast<int64_t>(std::time(nullptr)); }

static std::string env(const char* name) {
    const char* v = std::getenv(name);
    return v ? v : "";
}

fs::path home_dir() {
    std::string h = env("HOME");
    return h.empty() ? fs::path("/tmp") : fs::path(h);
}

fs::path program_dir() {
    if (std::string o = env("B3_PROGRAM_DIR"); !o.empty()) return fs::absolute(o);
    std::error_code ec;
    fs::path exe = fs::read_symlink("/proc/self/exe", ec);
    if (ec) return fs::current_path();
    return exe.parent_path();
}

fs::path data_dir() {
    if (std::string o = env("B3_DATA_DIR"); !o.empty()) return fs::absolute(o);
    std::string x = env("XDG_DATA_HOME");
    fs::path base = x.empty() ? home_dir() / ".local" / "share" : fs::path(x);
    return base / "budokai3-recomp";
}

fs::path game_dir() {
    if (std::string o = env("B3_GAME_DIR"); !o.empty()) return fs::absolute(o);
    return data_dir() / "game";
}
namespace {
fs::path g_build_location;  // set once at start-up from the launcher config
}
void set_build_location(const fs::path& root) { g_build_location = root; }
fs::path work_dir() {
    if (std::string o = env("B3_WORK"); !o.empty()) return fs::absolute(o);
    if (!g_build_location.empty()) return g_build_location / "budokai3-recomp-build";
    return data_dir() / "work";
}
namespace {
fs::path g_disc_location;  // Beta 3: set at start-up from the launcher config
}
void set_disc_location(const fs::path& root) { g_disc_location = root; }
fs::path wanted_disc_dir() {
    return g_disc_location.empty() ? game_dir() / "disc" : g_disc_location / "budokai3-recomp-disc";
}
fs::path disc_files_dir() {
    // install-engine.sh writes this file when it moves the disc files, and removes it when they come back.
    if (auto t = read_file(game_dir() / "disc-location.txt", 4096)) {
        std::string line = t->substr(0, t->find('\n'));
        line = trim(line);
        if (!line.empty()) return fs::path(line);
    }
    return game_dir() / "disc";
}
fs::path logs_dir() { return data_dir() / "logs"; }
fs::path backups_dir() { return data_dir() / "save-backups"; }

std::string program_version() {
    auto v = read_file(program_dir() / "VERSION", 256);
    if (!v) return "dev";
    std::string t = trim(*v);
    return t.empty() ? "dev" : t;
}

uint64_t folder_bytes(const fs::path& p) {
    uint64_t n = 0;
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(p, fs::directory_options::skip_permission_denied, ec);
         !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        std::error_code e2;
        if (it->is_regular_file(e2) && !it->is_symlink(e2)) n += it->file_size(e2);
    }
    return n;
}

bool is_inside(const fs::path& p, const fs::path& root) {
    std::error_code ec;
    fs::path a = fs::weakly_canonical(fs::absolute(p), ec);
    if (ec) return false;
    fs::path r = fs::weakly_canonical(fs::absolute(root), ec);
    if (ec) return false;
    auto ai = a.begin();
    for (auto ri = r.begin(); ri != r.end(); ++ri, ++ai) {
        if (ri->empty()) continue;  // trailing separator
        if (ai == a.end() || *ai != *ri) return false;
    }
    // strictly inside: at least one more component
    while (ai != a.end() && ai->empty()) ++ai;
    return ai != a.end();
}

}  // namespace b3

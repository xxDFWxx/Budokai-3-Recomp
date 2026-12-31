#include "storage.h"

#include <sys/statvfs.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <set>
#include <sstream>

#include "util.h"

namespace fs = std::filesystem;

namespace b3 {
namespace {
// /proc/mounts escapes space, tab, newline and backslash as \040 \011 \012 \134.
std::string unescape(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '\\' && i + 3 < s.size() && std::isdigit(static_cast<unsigned char>(s[i + 1])) &&
            std::isdigit(static_cast<unsigned char>(s[i + 2])) && std::isdigit(static_cast<unsigned char>(s[i + 3]))) {
            out += static_cast<char>((s[i + 1] - '0') * 64 + (s[i + 2] - '0') * 8 + (s[i + 3] - '0'));
            i += 3;
        } else {
            out += s[i];
        }
    }
    return out;
}

std::string kind_of(const std::string& device) {
    const std::string d = device.substr(device.rfind('/') == std::string::npos ? 0 : device.rfind('/') + 1);
    if (starts_with(d, "mmcblk")) return "sd";
    if (starts_with(d, "sd")) return "usb";
    return "other";
}

// The mount whose folder is the longest prefix of p (the drive p is on).
const Mount* mount_of(const std::vector<Mount>& mounts, const fs::path& p) {
    const std::string s = p.lexically_normal().string();
    const Mount* best = nullptr;
    size_t best_len = 0;
    for (const auto& m : mounts) {
        const std::string d = m.dir == "/" ? "/" : m.dir;
        const bool under = s == d || (d == "/" ? true : starts_with(s, d + "/"));
        if (under && d.size() >= best_len) { best = &m; best_len = d.size(); }
    }
    return best;
}
}  // namespace

std::vector<Mount> parse_mounts(const std::string& text) {
    std::vector<Mount> out;
    for (const auto& line : split_lines(text)) {
        std::istringstream s(line);
        Mount m;
        if (!(s >> m.device >> m.dir >> m.fstype)) continue;
        m.device = unescape(m.device);
        m.dir = unescape(m.dir);
        out.push_back(m);
    }
    return out;
}

bool build_filesystem_ok(const std::string& fstype) {
    static const std::set<std::string> ok = {"ext4", "ext3", "ext2", "btrfs", "xfs", "f2fs"};
    return ok.count(fstype) != 0;
}

std::vector<StorageOption> storage_options(const std::vector<Mount>& mounts, const std::vector<fs::path>& media_roots,
                                           const fs::path& internal_dir, const std::function<uint64_t(const fs::path&)>& free_of,
                                           const std::function<bool(const fs::path&)>& writable) {
    std::vector<StorageOption> out;
    StorageOption in;
    in.label = "Internal storage";
    in.kind = "internal";
    if (const Mount* m = mount_of(mounts, internal_dir)) in.fstype = m->fstype;
    in.free_bytes = free_of(internal_dir);
    in.note = "The default, and the fastest to build on";
    out.push_back(in);

    std::set<std::string> seen;
    for (const auto& root : media_roots) {
        const std::string r = root.lexically_normal().string();
        for (const auto& m : mounts) {
            // A removable drive: mounted directly inside one of the media folders.
            if (fs::path(m.dir).parent_path().lexically_normal().string() != r) continue;
            if (!seen.insert(m.dir).second) continue;
            StorageOption o;
            o.root = m.dir;
            o.kind = kind_of(m.device);
            o.fstype = m.fstype;
            const std::string name = fs::path(m.dir).filename().string();
            o.label = (o.kind == "sd" ? "SD card (" : "External drive (") + name + ")";
            o.free_bytes = free_of(o.root);
            o.fs_ok = build_filesystem_ok(m.fstype);
            o.can_write = o.fs_ok && writable(o.root);
            if (!build_filesystem_ok(m.fstype)) {
                o.usable = false;
                static const std::set<std::string> windows = {"exfat", "vfat", "msdos", "fat", "ntfs", "ntfs3", "fuseblk"};
                o.note = windows.count(m.fstype)
                             ? "Can't hold build files: this drive uses " + m.fstype +
                                   ", which can't store Linux permissions or links. Fine for backups."
                             : "Can't hold build files: " + m.fstype + " drives aren't supported for the build.";
            } else if (!writable(o.root)) {
                o.usable = false;
                o.note = "Can't write to this drive";
            } else if (o.free_bytes < kBuildFilesBytes &&
                       !std::filesystem::exists(o.root / "budokai3-recomp-build")) {
                o.usable = false;
                o.note = "Not enough free space: the build files need about " + human_size(kBuildFilesBytes);
            } else if (o.kind == "sd") {
                o.note = "Saves space on internal storage; building can be slower. The game itself stays on internal storage";
            } else {
                o.note = "Keep it plugged in: updates need the build files. The game itself stays on internal storage";
            }
            out.push_back(o);
        }
    }
    return out;
}

std::vector<StorageOption> storage_options_here() {
    const std::string text = read_file("/proc/self/mounts", 1 << 20).value_or("");
    std::vector<fs::path> roots = {"/run/media"};
    const char* user = std::getenv("USER");
    if (user && *user) roots.insert(roots.begin(), fs::path("/run/media") / user);
    auto free_of = [](const fs::path& p) -> uint64_t {
        fs::path q = p;
        std::error_code ec;
        while (!q.empty() && !fs::exists(q, ec)) q = q.parent_path();
        struct statvfs st{};
        if (q.empty() || statvfs(q.c_str(), &st) != 0) return 0;
        return uint64_t(st.f_bavail) * st.f_frsize;
    };
    auto writable = [](const fs::path& p) { return access(p.c_str(), W_OK) == 0; };
    return storage_options(parse_mounts(text), roots, data_dir(), free_of, writable);
}

namespace {
// "/a/b/" and "/a/b" are the same folder.
fs::path tidy(const fs::path& p) {
    fs::path n = p.lexically_normal();
    return n.has_filename() || n == n.root_path() ? n : n.parent_path();
}
}  // namespace

namespace {
std::string location_problem(const std::string& location, const std::vector<StorageOption>& options, const std::string& what,
                             const std::string& setting) {
    if (location.empty()) return "";
    for (const auto& o : options) {
        if (o.root.empty() || tidy(o.root) != tidy(location)) continue;
        if (!o.usable) return "The " + what + " are set to go to " + o.label + ", but " + o.note + ". Choose another place in Settings > " + setting + ".";
        return "";
    }
    return "The drive chosen for the " + what + " (" + location + ") isn't connected. Plug it in, or choose another place in Settings > " +
           setting + ".";
}
}  // namespace

std::vector<StorageOption> game_files_options(std::vector<StorageOption> options) {
    for (auto& o : options) {
        if (o.root.empty()) { o.usable = true; o.note = "The default"; continue; }
        if (!o.fs_ok) {
            o.usable = false;
            o.note = "Can't hold the game files: this drive uses " + o.fstype + ". Use a Linux-formatted drive (SteamOS formats SD cards that way)";
        } else if (!o.can_write) {
            o.usable = false;
            o.note = "Can't write to this drive";
        } else if (o.free_bytes < kDiscFilesBytes && !std::filesystem::exists(o.root / "budokai3-recomp-disc")) {
            o.usable = false;
            o.note = "Not enough free space: the game files need about " + human_size(kDiscFilesBytes);
        } else {
            o.usable = true;
            o.note = std::string("Saves about 2.4 GB of internal storage. ") +
                     (o.kind == "sd" ? "The card must be in to play" : "The drive must be plugged in to play");
        }
    }
    return options;
}

std::string build_location_problem(const std::string& location, const std::vector<StorageOption>& options) {
    return location_problem(location, options, "build files", "Build files");
}
std::string disc_location_problem(const std::string& location, const std::vector<StorageOption>& options) {
    return location_problem(location, options, "game files", "Game files");
}

SpaceCheck check_space_split(bool same_drive, uint64_t free_build, uint64_t free_game, uint64_t used_build, uint64_t used_game) {
    SpaceCheck c;
    auto still = [](uint64_t need, uint64_t used) { return used + 2000000000ull >= need ? 2000000000ull : need - used; };
    if (same_drive) {
        const uint64_t need = still(kBuildFilesBytes + kGameFilesBytes, used_build + used_game);
        if (free_build < need) {
            c.ok = false;
            c.problems.push_back("Not enough free space: " + human_size(free_build) + " free, the build needs about " + human_size(need) +
                                 ". Free " + human_size(need - free_build) + " and try again.");
        }
        return c;
    }
    const uint64_t need_b = still(kBuildFilesBytes, used_build), need_g = still(kGameFilesBytes, used_game);
    if (free_build < need_b) {
        c.ok = false;
        c.problems.push_back("Not enough free space for the build files: " + human_size(free_build) + " free, they need about " +
                             human_size(need_b) + ". Free some space there, or choose another place in Settings.");
    }
    if (free_game < need_g) {
        c.ok = false;
        c.problems.push_back("Not enough free space on internal storage for the game: " + human_size(free_game) + " free, it needs about " +
                             human_size(need_g) + ". Free " + human_size(need_g - free_game) + " and try again.");
    }
    return c;
}
}  // namespace b3

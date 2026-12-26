#include "disc.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <set>

#include "sha256.h"
#include "util.h"

namespace b3 {
namespace {
constexpr uint32_t kSector = 2048;
constexpr uint64_t kMinIsoBytes = 1500ull * 1024 * 1024;  // same floor as install-engine.sh
uint32_t le32(const uint8_t* p) { return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24); }
}  // namespace

bool IsoReader::read_at(uint64_t offset, void* buf, size_t len) {
    if (offset + len > size_) return false;
    std::ifstream f(path_, std::ios::binary);
    if (!f) return false;
    f.seekg(static_cast<std::streamoff>(offset));
    f.read(static_cast<char*>(buf), static_cast<std::streamsize>(len));
    return static_cast<size_t>(f.gcount()) == len;
}

bool IsoReader::open(const fs::path& p, std::string* err) {
    path_ = p.string();
    std::error_code ec;
    size_ = fs::file_size(p, ec);
    if (ec) { if (err) *err = "can't read the file"; return false; }
    uint8_t pvd[kSector];
    if (!read_at(16ull * kSector, pvd, kSector)) { if (err) *err = "too small to be a disc image"; return false; }
    if (pvd[0] != 1 || std::memcmp(pvd + 1, "CD001", 5) != 0) {
        if (err) *err = "not an ISO 9660 disc image (BIN/CUE, CHD and CSO need converting to ISO first)";
        return false;
    }
    const uint8_t* rr = pvd + 156;  // root directory record
    root_.name = "";
    root_.lba = le32(rr + 2);
    root_.size = le32(rr + 10);
    root_.dir = true;
    return true;
}

std::vector<IsoReader::Entry> IsoReader::list(const Entry& dir) {
    std::vector<Entry> out;
    if (!dir.dir || dir.size == 0 || dir.size > (16u << 20)) return out;
    std::string data(dir.size, '\0');
    if (!read_at(uint64_t(dir.lba) * kSector, data.data(), dir.size)) return out;
    const uint8_t* d = reinterpret_cast<const uint8_t*>(data.data());
    size_t pos = 0;
    while (pos < data.size()) {
        const uint8_t n = d[pos];
        if (n == 0) { pos = (pos / kSector + 1) * kSector; continue; }
        if (n < 34 || pos + n > data.size()) break;
        const uint8_t* r = d + pos;
        const uint8_t nlen = r[32];
        if (33u + nlen > n) break;
        std::string name(reinterpret_cast<const char*>(r + 33), nlen);
        pos += n;
        if (nlen == 1 && (name[0] == 0 || name[0] == 1)) continue;  // "." and ".."
        if (auto semi = name.find(';'); semi != std::string::npos) name.resize(semi);
        Entry e;
        e.dir = (r[25] & 2) != 0;
        if (!e.dir && !name.empty() && name.back() == '.') name.pop_back();
        e.name = name;
        e.lba = le32(r + 2);
        e.size = le32(r + 10);
        out.push_back(e);
    }
    return out;
}

std::optional<IsoReader::Entry> IsoReader::find(const std::string& path) {
    Entry cur = root_;
    size_t start = 0;
    while (start <= path.size()) {
        size_t slash = path.find('/', start);
        std::string part = path.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
        bool found = false;
        for (const auto& e : list(cur)) {
            if (lower(e.name) == lower(part)) { cur = e; found = true; break; }
        }
        if (!found) return std::nullopt;
        if (slash == std::string::npos) return cur;
        start = slash + 1;
    }
    return std::nullopt;
}

std::optional<std::string> IsoReader::read(const Entry& e, size_t max_bytes) {
    if (e.dir || e.size > max_bytes) return std::nullopt;
    std::string data(e.size, '\0');
    if (!read_at(uint64_t(e.lba) * kSector, data.data(), e.size)) return std::nullopt;
    return data;
}

std::string serial_from_system_cnf(const std::string& cnf) {
    for (const auto& raw : split_lines(cnf)) {
        std::string line = trim(raw);
        if (!starts_with(lower(line), "boot2")) continue;
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string v = trim(line.substr(eq + 1));
        auto bs = v.find_last_of("\\/:");
        if (bs != std::string::npos) v = v.substr(bs + 1);
        if (auto semi = v.find(';'); semi != std::string::npos) v.resize(semi);
        return trim(v);
    }
    return "";
}

std::string region_of_serial(const std::string& s) {
    const std::string p = s.substr(0, 4);
    if (p == "SLUS" || p == "SCUS") return "USA";
    if (p == "SLES" || p == "SCES" || p == "SCED") return "Europe";
    if (p == "SLPS" || p == "SLPM" || p == "SCPS" || p == "SLKA") return "Japan/Asia";
    return "";
}

static void finish_verdict(DiscInfo& info, const std::optional<std::string>& elf_sha) {
    if (!elf_sha) {
        info.verdict = DiscVerdict::Unreadable;
        info.message = "Couldn't read the game program on this disc image. Is the copy complete?";
        return;
    }
    info.elf_sha256 = *elf_sha;
    const bool allow_deluxe = [] { const char* v = std::getenv("B3_ALLOW_DELUXE"); return v && std::string(v) == "1"; }();
    if (*elf_sha == kElfSha256GreatestHits) {
        info.verdict = DiscVerdict::Supported;
        info.message = "Dragon Ball Z: Budokai 3, USA Greatest Hits. Supported.";
    } else if (*elf_sha == kElfSha256Deluxe) {
        info.verdict = allow_deluxe ? DiscVerdict::Supported : DiscVerdict::Deluxe;
        info.message = allow_deluxe ? "Deluxe test disc (B3_ALLOW_DELUXE=1)."
                                    : "This is a modified (Deluxe) disc. This release supports the USA Greatest Hits disc only.";
    } else {
        info.verdict = DiscVerdict::OtherVersion;
        info.message = "This is Budokai 3 (USA), but not the Greatest Hits version, or it has been modified. "
                       "This release supports the USA Greatest Hits disc only.";
    }
}

DiscInfo check_disc(const fs::path& iso) {
    DiscInfo info;
    info.path = iso;
    std::error_code ec;
    info.size_bytes = fs::file_size(iso, ec);
    if (ec) { info.message = "Can't read this file."; return info; }
    if (info.size_bytes < kMinIsoBytes) {
        info.message = "This file is only " + human_size(info.size_bytes) + ". A Budokai 3 disc image is 2.3-4.3 GB. Is the copy complete?";
        return info;
    }
    IsoReader r;
    std::string err;
    if (!r.open(iso, &err)) { info.message = "Can't use this file: " + err + "."; return info; }
    if (auto cnf_e = r.find("SYSTEM.CNF")) {
        if (auto cnf = r.read(*cnf_e, 4096)) info.boot_serial = serial_from_system_cnf(*cnf);
    }
    auto elf_e = r.find(kElfName);
    if (!elf_e) {
        if (!info.boot_serial.empty() && info.boot_serial != kElfName) {
            info.verdict = DiscVerdict::OtherRegion;
            std::string region = region_of_serial(info.boot_serial);
            info.message = "This disc is " + info.boot_serial + (region.empty() ? "" : " (" + region + ")") +
                           ". This release supports the USA Greatest Hits disc (SLUS-20998) only.";
        } else {
            info.verdict = DiscVerdict::NotBudokai3;
            info.message = "This disc image doesn't contain Budokai 3 (USA).";
        }
        return info;
    }
    auto elf = r.read(*elf_e, 32u << 20);
    finish_verdict(info, elf ? std::optional<std::string>(sha256_hex(*elf)) : std::nullopt);
    return info;
}

DiscInfo check_disc_folder(const fs::path& dir) {
    DiscInfo info;
    info.path = dir;
    if (auto cnf = read_file(dir / "SYSTEM.CNF", 4096)) info.boot_serial = serial_from_system_cnf(*cnf);
    if (!fs::exists(dir / kElfName)) {
        info.verdict = DiscVerdict::NotBudokai3;
        info.message = "This folder has no SLUS_209.98.";
        return info;
    }
    finish_verdict(info, sha256_file(dir / kElfName));
    return info;
}

std::vector<fs::path> default_scan_roots() {
    const fs::path h = home_dir();
    std::vector<fs::path> roots = {h / "Downloads", h / "Games", h / "Desktop", h / "Documents", h / "Emulation", h};
    std::error_code ec;
    // SD cards and USB drives: /run/media/<user>/<label> (SteamOS) and /run/media/<label> (older SteamOS)
    for (const char* base : {"/run/media", "/media"}) {
        for (auto& e : fs::directory_iterator(base, fs::directory_options::skip_permission_denied, ec)) {
            if (!e.is_directory(ec)) continue;
            roots.push_back(e.path());
        }
    }
    roots.push_back(program_dir());
    roots.push_back(program_dir().parent_path());
    return roots;
}

std::vector<FoundIso> scan_for_isos(const std::vector<fs::path>& roots, int max_depth, size_t max_dirs) {
    std::vector<FoundIso> out;
    std::set<std::string> seen_files, seen_dirs;
    size_t dirs = 0;
    std::error_code ec;
    struct Item { fs::path p; int depth; };
    std::vector<Item> stack;
    for (auto it = roots.rbegin(); it != roots.rend(); ++it) stack.push_back({*it, 0});
    while (!stack.empty() && dirs < max_dirs) {
        Item cur = stack.back();
        stack.pop_back();
        fs::path canon = fs::weakly_canonical(cur.p, ec);
        if (ec || !seen_dirs.insert(canon.string()).second) continue;
        dirs++;
        for (auto& e : fs::directory_iterator(canon, fs::directory_options::skip_permission_denied, ec)) {
            const std::string name = e.path().filename().string();
            if (name.empty() || name[0] == '.') continue;  // hidden folders (Steam's own, caches)
            if (e.is_symlink(ec)) continue;
            if (e.is_directory(ec)) {
                // Skip big folders that never hold a disc image the player put there.
                static const std::set<std::string> skip = {"steamapps", "compatdata", "shadercache", "node_modules",
                                                           "budokai3-recomp", "work", "generated"};
                if (cur.depth + 1 <= max_depth && !skip.count(name)) stack.push_back({e.path(), cur.depth + 1});
            } else if (e.is_regular_file(ec) && ends_with(lower(name), ".iso")) {
                uint64_t sz = e.file_size(ec);
                if (ec || sz < kMinIsoBytes) continue;
                fs::path fp = fs::weakly_canonical(e.path(), ec);
                if (!seen_files.insert(fp.string()).second) continue;
                auto t = fs::last_write_time(e.path(), ec);
                int64_t mt = ec ? 0 : std::chrono::duration_cast<std::chrono::seconds>(t.time_since_epoch()).count();
                out.push_back({fp, sz, mt});
            }
        }
    }
    // Names that look like Budokai 3 first, then newest first.
    auto score = [](const FoundIso& f) {
        std::string n = lower(f.path.filename().string());
        return (n.find("budokai") != std::string::npos ? 2 : 0) + (n.find("3") != std::string::npos ? 1 : 0);
    };
    std::stable_sort(out.begin(), out.end(), [&](const FoundIso& a, const FoundIso& b) {
        int sa = score(a), sb = score(b);
        if (sa != sb) return sa > sb;
        return a.mtime > b.mtime;
    });
    return out;
}
}  // namespace b3

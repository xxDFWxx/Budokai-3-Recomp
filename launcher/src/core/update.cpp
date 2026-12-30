#include <cstring>
#include <sstream>
#include "update.h"

#include <cctype>
#include <cstdlib>
#include <regex>

#include "json.h"
#include "sha256.h"
#include "util.h"

namespace b3 {
std::optional<Version> parse_version(const std::string& raw) {
    std::string s = lower(trim(raw));
    if (!s.empty() && s[0] == 'v') s = s.substr(1);
    static const std::regex pre(R"(^(alpha|beta|rc)[-_.]?(\d+(?:\.\d+)*)$)");
    static const std::regex rel(R"(^(\d+(?:\.\d+)*)$)");
    std::smatch m;
    Version v;
    std::string nums;
    if (std::regex_match(s, m, pre)) {
        v.stage = m[1] == "alpha" ? 0 : m[1] == "beta" ? 1 : 2;
        nums = m[2];
    } else if (std::regex_match(s, m, rel)) {
        v.stage = 3;
        nums = m[1];
    } else {
        return std::nullopt;
    }
    size_t start = 0;
    while (start <= nums.size()) {
        size_t dot = nums.find('.', start);
        v.nums.push_back(std::stoi(nums.substr(start, dot == std::string::npos ? std::string::npos : dot - start)));
        if (dot == std::string::npos) break;
        start = dot + 1;
    }
    return v;
}

int compare_versions(const Version& a, const Version& b) {
    if (a.stage != b.stage) return a.stage < b.stage ? -1 : 1;
    for (size_t i = 0; i < std::max(a.nums.size(), b.nums.size()); i++) {
        int x = i < a.nums.size() ? a.nums[i] : 0, y = i < b.nums.size() ? b.nums[i] : 0;
        if (x != y) return x < y ? -1 : 1;
    }
    return 0;
}

bool is_newer(const std::string& candidate, const std::string& current) {
    auto c = parse_version(candidate);
    if (!c) return false;
    auto cur = parse_version(current);
    if (!cur) return current == "dev" ? false : true;  // a developer build never nags; an odd version accepts anything known
    return compare_versions(*c, *cur) > 0;
}

std::optional<ReleaseInfo> newest_release(const std::string& releases_json, const std::string& current) {
    Json root;
    if (!parse_json(releases_json, &root) || root.type != Json::Array) return std::nullopt;
    std::optional<ReleaseInfo> best;
    std::optional<Version> best_v;
    for (const auto& r : root.arr) {
        if (r.type != Json::Object || r.boolean("draft")) continue;
        const std::string tag = r.str("tag_name");
        auto v = parse_version(tag);
        if (!v || !is_newer(tag, current)) continue;
        ReleaseInfo info;
        info.tag = tag;
        info.name = r.str("name").empty() ? tag : r.str("name");
        info.notes = r.str("body");
        info.page_url = r.str("html_url");
        if (const Json* assets = r.get("assets"); assets && assets->type == Json::Array) {
            for (const auto& a : assets->arr) {
                const std::string n = a.str("name");
                const std::string ln = lower(n);
                if (info.archive_url.empty() && (ends_with(ln, ".tar.xz") || ends_with(ln, ".tar.gz") || ends_with(ln, ".tar.zst"))) {
                    info.archive_name = n;
                    info.archive_url = a.str("browser_download_url");
                    info.archive_size = static_cast<uint64_t>(a.num("size"));
                }
            }
            // the checksum that belongs to the archive: "<archive>.sha256", else the only .sha256
            for (const auto& a : assets->arr) {
                const std::string n = a.str("name");
                if (!info.archive_name.empty() && n == info.archive_name + ".sha256") info.checksum_url = a.str("browser_download_url");
            }
            if (info.checksum_url.empty())
                for (const auto& a : assets->arr)
                    if (ends_with(lower(a.str("name")), ".sha256")) { info.checksum_url = a.str("browser_download_url"); break; }
        }
        if (!info.usable()) continue;  // e.g. the alpha releases, which have no launcher archive
        if (!best || compare_versions(*v, *best_v) > 0) { best = info; best_v = v; }
    }
    return best;
}

bool should_offer(const LauncherConfig& c, const ReleaseInfo& r, int64_t now) {
    if (c.snooze_version == r.tag && now < c.snooze_until) return false;
    return true;
}

void snooze(LauncherConfig& c, const ReleaseInfo& r, int64_t now) {
    c.snooze_version = r.tag;
    c.snooze_until = now + 24 * 3600;
}

static std::vector<std::string> curl_base() {
    std::vector<std::string> a = {"curl", "-fsSL", "--proto", "=https", "--tlsv1.2", "-H", "Accept: application/vnd.github+json",
                                  "-H", "User-Agent: budokai3-recomp-launcher"};
    // B3_RELEASES_URL (testing only) may use file:// addresses for an offline update rehearsal.
    if (std::getenv("B3_RELEASES_URL")) a.erase(a.begin() + 2, a.begin() + 4);
    return a;
}

void UpdateCheck::start(const std::string& current_version) {
    current_ = current_version;
    body_.clear();
    result_.reset();
    finished_ = failed_ = false;
    auto argv = curl_base();
    // B3_RELEASES_URL: testing only (a local file:// copy of the releases JSON, to rehearse an update offline).
    const char* test_url = std::getenv("B3_RELEASES_URL");
    argv.insert(argv.end(), {"--max-time", "8", test_url ? test_url : kReleasesApi});
    running_ = proc_.start(argv);
    if (!running_) { finished_ = failed_ = true; }
}

void UpdateCheck::update() {
    if (!running_) return;
    body_ += proc_.poll_raw();
    if (body_.size() > (4u << 20)) { proc_.terminate(); }
    if (proc_.running()) return;
    body_ += proc_.poll_raw();
    running_ = false;
    finished_ = true;
    if (proc_.exit_code() != 0) { failed_ = true; return; }  // offline, GitHub down: the game just starts
    result_ = newest_release(body_, current_);
}

std::string checksum_from_text(const std::string& text) {
    static const std::regex h(R"(\b([0-9a-fA-F]{64})\b)");
    std::smatch m;
    if (std::regex_search(text, m, h)) return lower(m[1]);
    return "";
}

bool UpdateDownload::start(const ReleaseInfo& r, std::string* err) {
    rel_ = r;
    const fs::path dir = data_dir() / "downloads";
    std::error_code ec;
    fs::create_directories(dir, ec);
    // The archive name comes from GitHub; keep only a plain file name.
    std::string name = fs::path(r.archive_name).filename().string();
    if (name.empty() || name == "." || name == "..") name = "update.tar.xz";
    final_ = dir / name;
    partial_ = dir / (name + ".partial");
    fs::remove(partial_, ec);
    auto argv = curl_base();
    argv.insert(argv.end(), {"--max-time", "3600", "--retry", "2", "-o", partial_.string(), r.archive_url});
    running_ = proc_.start(argv);
    finished_ = ok_ = false;
    error_.clear();
    if (!running_ && err) *err = "couldn't start curl";
    return running_;
}

void UpdateDownload::update() {
    if (!running_) return;
    proc_.poll_raw();
    if (proc_.running()) return;
    running_ = false;
    finished_ = true;
    std::error_code ec;
    if (proc_.exit_code() != 0) {
        error_ = "The download failed. Check the internet connection and try again.";
        fs::remove(partial_, ec);
        return;
    }
    std::string sums;
    auto argv = curl_base();
    argv.insert(argv.end(), {"--max-time", "30", rel_.checksum_url});
    if (run_and_wait(argv, &sums, 40) != 0) {
        error_ = "Couldn't download the checksum file. Try again.";
        fs::remove(partial_, ec);
        return;
    }
    const std::string want = checksum_from_text(sums);
    const auto got = sha256_file(partial_);
    if (want.empty() || !got || *got != want) {
        error_ = "The download doesn't match its checksum, so it wasn't used. Try again; if it keeps happening, report it.";
        fs::remove(partial_, ec);
        return;
    }
    fs::rename(partial_, final_, ec);
    if (ec) { error_ = "Couldn't save the download: " + ec.message(); return; }
    ok_ = true;
}

void UpdateDownload::cancel() {
    if (!running_) return;
    proc_.terminate();
    running_ = false;
    finished_ = true;
    error_ = "Download stopped.";
    std::error_code ec;
    fs::remove(partial_, ec);
}

double UpdateDownload::fraction() const {
    if (rel_.archive_size == 0) return 0;
    std::error_code ec;
    const auto sz = fs::file_size(partial_, ec);
    if (ec) return ok_ ? 1.0 : 0.0;
    return std::min(1.0, double(sz) / double(rel_.archive_size));
}

bool archive_paths_safe(const std::vector<std::string>& entries, std::string* top) {
    std::string first;
    for (std::string e : entries) {
        e = trim(e);
        if (e.empty()) continue;
        if (e[0] == '/') return false;
        while (starts_with(e, "./")) e = e.substr(2);
        if (e.empty()) continue;
        for (const auto& part : fs::path(e)) if (part == "..") return false;
        const std::string head = e.substr(0, e.find('/'));
        if (first.empty()) first = head;
        if (head != first) return false;
    }
    if (first.empty()) return false;
    if (top) *top = first;
    return true;
}

static bool same_contents(const fs::path& a, const fs::path& b) {
    std::error_code ec;
    if (fs::is_symlink(b, ec) || !fs::is_regular_file(b, ec) || fs::file_size(a, ec) != fs::file_size(b, ec) || ec) return false;
    const auto x = sha256_file(a), y = sha256_file(b);
    return x && y && *x == *y;
}

bool apply_update(const fs::path& archive, const fs::path& program_dir, std::string* err) {
    auto fail = [&](const std::string& m) { if (err) *err = m; return false; };
    std::string listing;
    if (run_and_wait({"tar", "-tf", archive.string()}, &listing, 300) != 0) return fail("The update archive can't be read.");
    std::string top;
    if (!archive_paths_safe(split_lines(listing), &top)) return fail("The update archive has an unexpected layout; it wasn't used.");
    const fs::path staging = data_dir() / "update-staging";
    std::error_code ec;
    if (is_inside(staging, data_dir())) fs::remove_all(staging, ec);
    fs::create_directories(staging, ec);
    if (run_and_wait({"tar", "-xf", archive.string(), "-C", staging.string()}, nullptr, 900) != 0)
        return fail("Unpacking the update failed. Is the drive full?");
    const fs::path src = staging / top;
    for (const char* need : {"install-engine.sh", "setup.sh", "VERSION", "budokai3-launcher"})
        if (!fs::exists(src / need)) return fail(std::string("The update archive has no ") + need + "; it wasn't used.");
    // Replace file by file. Removing first gives the new file a new inode, so the running launcher keeps its old one.
    for (auto it = fs::recursive_directory_iterator(src, ec); it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (ec) return fail("Reading the unpacked update failed: " + ec.message());
        const fs::path rel = fs::relative(it->path(), src, ec);
        const fs::path dst = program_dir / rel;
        if (it->is_directory()) { fs::create_directories(dst, ec); continue; }
        // A file that didn't change is left alone, so it keeps its date: the game's build compiles some of these files, and
        // a new date would make it compile them again.
        if (same_contents(it->path(), dst)) { fs::permissions(dst, fs::status(it->path()).permissions(), ec); continue; }
        if (fs::exists(dst, ec) && !fs::is_directory(dst, ec)) fs::remove(dst, ec);
        fs::copy_file(it->path(), dst, fs::copy_options::overwrite_existing, ec);
        if (ec) return fail("Couldn't replace " + rel.string() + ": " + ec.message() +
                            ". The program folder may be read-only; your saves and the game are untouched.");
        fs::permissions(dst, fs::status(it->path()).permissions(), ec);
    }
    if (is_inside(staging, data_dir())) fs::remove_all(staging, ec);
    return true;
}
std::string notes_as_plain_text(const std::string& markdown, const std::string& release_name) {
    std::string out;
    std::istringstream in(markdown);
    std::string line;
    bool first_content = true;
    int blanks = 0;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::string t = line;
        // Headings: "## Title" -> "Title".
        size_t h = 0;
        while (h < t.size() && t[h] == '#') ++h;
        const bool heading = h > 0 && h < t.size() && t[h] == ' ';
        if (heading) t = t.substr(h + 1);
        // [text](link) -> text
        for (size_t open = t.find('['); open != std::string::npos; open = t.find('[', open + 1)) {
            const size_t close = t.find("](", open);
            if (close == std::string::npos) break;
            const size_t end = t.find(')', close + 2);
            if (end == std::string::npos) break;
            t = t.substr(0, open) + t.substr(open + 1, close - open - 1) + t.substr(end + 1);
        }
        // Bold, italic-underscore pairs and code marks.
        for (const char* mark : {"**", "__", "`"}) {
            for (size_t p = t.find(mark); p != std::string::npos; p = t.find(mark, p)) t.erase(p, std::strlen(mark));
        }
        if (trim(t).empty()) {
            if (!out.empty()) ++blanks;
            continue;
        }
        if (first_content && heading && lower(trim(t)) == lower(trim(release_name))) {
            first_content = false;
            continue;
        }
        first_content = false;
        if (!out.empty()) out += blanks ? "\n\n" : "\n";
        blanks = 0;
        out += t;
    }
    return out;
}
}  // namespace b3

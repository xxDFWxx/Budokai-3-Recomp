// Update check (notify only), download with checksum, and unpacking. Decided 2026-12-24: the launcher checks
// GitHub on start, offers the new version, and never downloads anything without the player choosing "Update now".
#pragma once
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "config.h"
#include "proc.h"

namespace b3 {
namespace fs = std::filesystem;

inline constexpr const char* kReleasesApi = "https://api.github.com/repos/xxDFWxx/Budokai-3-Recomp/releases?per_page=10";
inline constexpr const char* kReleasesPage = "https://github.com/xxDFWxx/Budokai-3-Recomp/releases";
inline constexpr const char* kIssuesPage = "https://github.com/xxDFWxx/Budokai-3-Recomp/issues";

// "alpha-2" < "beta-1" < "rc-1" < "1.0" (also "v1.0.1", "beta1", "beta-1.2"). nullopt = not a version we know.
struct Version {
    int stage = 0;  // 0 alpha, 1 beta, 2 rc, 3 release
    std::vector<int> nums;
};
std::optional<Version> parse_version(const std::string& s);
int compare_versions(const Version& a, const Version& b);  // <0, 0, >0
bool is_newer(const std::string& candidate, const std::string& current);

struct ReleaseInfo {
    std::string tag, name, notes, page_url;
    std::string archive_name, archive_url, checksum_url;
    uint64_t archive_size = 0;
    bool usable() const { return !archive_url.empty() && !checksum_url.empty(); }
};
// Newest non-draft release newer than 'current' that carries a launcher archive, from GitHub's releases JSON.
std::optional<ReleaseInfo> newest_release(const std::string& releases_json, const std::string& current);
bool should_offer(const LauncherConfig& c, const ReleaseInfo& r, int64_t now);
void snooze(LauncherConfig& c, const ReleaseInfo& r, int64_t now);  // "Not now": until the next version or a day later

class UpdateCheck {
public:
    void start(const std::string& current_version);
    void update();
    bool running() const { return running_; }
    bool finished() const { return finished_; }
    const std::optional<ReleaseInfo>& result() const { return result_; }  // empty = up to date or check failed
    bool failed() const { return failed_; }

private:
    Process proc_;
    std::string body_, current_;
    bool running_ = false, finished_ = false, failed_ = false;
    std::optional<ReleaseInfo> result_;
};

// Downloads the archive (and its .sha256), then checks it. Only started by the player's "Update now".
class UpdateDownload {
public:
    bool start(const ReleaseInfo& r, std::string* err);
    void update();
    bool running() const { return running_; }
    bool succeeded() const { return ok_; }
    bool failed() const { return finished_ && !ok_; }
    void cancel();
    double fraction() const;   // 0..1 from the file size so far
    const std::string& error() const { return error_; }
    fs::path archive() const { return final_; }

private:
    Process proc_;
    ReleaseInfo rel_;
    fs::path partial_, final_;
    bool running_ = false, finished_ = false, ok_ = false;
    std::string error_;
};

// The first 64-hex-digit word in a .sha256 file ("<hash>  <name>").
std::string checksum_from_text(const std::string& text);
// Release notes are Markdown (GitHub shows them formatted); the launcher shows plain text. Drops heading marks, bold,
// italics and code marks, turns [text](link) into text, keeps "- " bullets, drops a first heading that just repeats the
// release name (the screen's title already says it), and collapses runs of blank lines.
std::string notes_as_plain_text(const std::string& markdown, const std::string& release_name);
// Archive entries must all sit in one top folder, with no absolute paths and no "..".
bool archive_paths_safe(const std::vector<std::string>& entries, std::string* top);
// Unpacks into a staging folder, checks it holds a launcher, install-engine.sh, setup.sh and VERSION, then replaces the program
// files one by one (removing each old file first, so the running launcher isn't overwritten in place).
// Files not in the archive (work/, backups/) are left alone.
bool apply_update(const fs::path& archive, const fs::path& program_dir, std::string* err);
}  // namespace b3

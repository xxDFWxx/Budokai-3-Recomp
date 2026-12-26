// Finding and checking the player's disc image. Reads only; never changes the ISO.
#pragma once
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace b3 {
namespace fs = std::filesystem;

// The one executable this release supports (USA Greatest Hits, SLUS-20998). Same values as install-engine.sh/setup.sh.
inline constexpr const char* kElfSha256GreatestHits =
    "6056c2ebc55b6452acc2cc95164a11a4bf7238f095e212f1c47ba4459f7d4379";
inline constexpr const char* kElfSha256Deluxe =  // maintainer's own use only (B3_ALLOW_DELUXE=1)
    "b3de2d5e17b2374abcc2a61a430752edf862544ad6dad081bba7abd3d96dd81a";
inline constexpr const char* kElfName = "SLUS_209.98";

// Minimal ISO 9660 reader (PS2 DVD images use plain ISO 9660, single-extent files).
class IsoReader {
public:
    struct Entry {
        std::string name;  // without ";1"
        uint32_t lba = 0;
        uint32_t size = 0;
        bool dir = false;
    };
    bool open(const fs::path& p, std::string* err);
    std::vector<Entry> list(const Entry& dir);
    const Entry& root() const { return root_; }
    std::optional<Entry> find(const std::string& path);           // "SYSTEM.CNF", "USR/DATA_CMN.AFS"
    std::optional<std::string> read(const Entry& e, size_t max_bytes);

private:
    bool read_at(uint64_t offset, void* buf, size_t len);
    std::string path_;
    uint64_t size_ = 0;
    Entry root_;
};

enum class DiscVerdict {
    Supported,        // USA Greatest Hits: go
    Deluxe,           // the maintainer's modded disc: refused unless B3_ALLOW_DELUXE=1
    OtherVersion,     // SLUS_209.98 present but a different checksum (original USA print or modified)
    OtherRegion,      // boots another serial (Europe, Japan, ...)
    NotBudokai3,      // a readable ISO without Budokai 3 on it
    Unreadable,       // not an ISO 9660 image, too small, or a read error
};

struct DiscInfo {
    fs::path path;
    DiscVerdict verdict = DiscVerdict::Unreadable;
    std::string boot_serial;  // from SYSTEM.CNF, e.g. "SLUS_209.98"
    std::string elf_sha256;
    uint64_t size_bytes = 0;
    std::string message;      // one line for the player
};

DiscInfo check_disc(const fs::path& iso);
// Same check for an already extracted disc folder (the alpha's game/disc).
DiscInfo check_disc_folder(const fs::path& dir);
std::string serial_from_system_cnf(const std::string& cnf);  // "cdrom0:\\SLUS_209.98;1" -> "SLUS_209.98"
std::string region_of_serial(const std::string& serial);     // "USA", "Europe", "Japan", "" if unknown

// Disc images the player probably means: *.iso over 1.5 GB in the usual places, newest first.
struct FoundIso {
    fs::path path;
    uint64_t size_bytes = 0;
    int64_t mtime = 0;
};
std::vector<fs::path> default_scan_roots();
std::vector<FoundIso> scan_for_isos(const std::vector<fs::path>& roots, int max_depth = 3, size_t max_dirs = 4000);
}  // namespace b3

// Mod loader core (Beta 3+ prep): serve replacement files in place of entries in the game's AFS archives, without
// changing the player's disc files. The game reads an archive's table of contents (TOC), then reads entries by
// offset; this overlay answers those reads with a patched TOC and the replacement data.
//
// Works at the level of "bytes at an offset inside one archive file". The runtime calls read() for any read that
// falls inside a registered archive (it knows which file a read is for, or maps the disc sector to it).
//
// Learned from the general idea of Burst Limit Recompiled's virtual archive; no code copied (its repo has no licence).
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace b3mod {
struct AfsEntry {
    uint32_t offset = 0, size = 0;
    std::string name;  // from the name table, if the archive has one
};

// Reads 'len' bytes at 'offset' of the original archive into 'out'. Returns false past the end or on error.
using ReadFn = std::function<bool(uint64_t offset, uint32_t len, uint8_t* out)>;

// Parses an AFS archive's header, entry table and (if present) name table.
bool parse_afs(const ReadFn& read, uint64_t file_size, std::vector<AfsEntry>* entries, std::string* err);

class AfsOverlay {
public:
    // 'appended_base': where data that doesn't fit its original slot goes, as an offset inside the archive.
    //   0 = just past the end of the original file (right when the runtime reads by file);
    //   a runtime that reads by disc sector from one image must pass an offset past the end of the disc instead,
    //   so appended data can't collide with the next file on the disc.
    bool open(const ReadFn& read, uint64_t file_size, std::string* err, uint64_t appended_base = 0);
    const std::vector<AfsEntry>& entries() const { return entries_; }
    int find(const std::string& name) const;  // entry index by name (case-insensitive), -1 if none

    // Queue a replacement. Data that fits the original slot (rounded up to 2048 bytes) is served in place;
    // bigger data is appended. Replacing the same entry again overrides the earlier one (later mods win).
    bool replace(int index, std::vector<uint8_t> data, std::string* err);
    bool replace(const std::string& name, std::vector<uint8_t> data, std::string* err);
    bool build(std::string* err);  // lays out appended data and patches the TOC; call after all replace()

    // The virtual archive: original bytes, with the patched TOC and replacement data spliced in.
    bool read(uint64_t offset, uint32_t len, uint8_t* out) const;
    uint64_t virtual_size() const { return virtual_size_; }
    size_t replacement_count() const { return repl_.size(); }

private:
    struct Placed { uint64_t start; std::vector<uint8_t> data; uint64_t slot_end; };
    ReadFn base_;
    uint64_t file_size_ = 0, appended_base_ = 0, virtual_size_ = 0;
    std::vector<AfsEntry> entries_;
    uint64_t toc_pos_ = 0;        // where the entry table starts (8)
    uint64_t names_ptr_pos_ = 0;  // where the name-table pointer is stored
    uint64_t names_off_ = 0, names_size_ = 0;
    std::map<int, std::vector<uint8_t>> repl_;
    std::vector<Placed> placed_;
    std::map<uint64_t, uint8_t> patched_;  // patched TOC/name-table bytes by offset (small)
    bool built_ = false;
};
}  // namespace b3mod

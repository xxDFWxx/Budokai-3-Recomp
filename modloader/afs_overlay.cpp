#include "afs_overlay.h"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace b3mod {
namespace {
constexpr uint32_t kSector = 2048;
constexpr uint32_t kNameEntry = 48;  // name[32] + six uint16 date fields + uint32 size
uint32_t le32(const uint8_t* p) { return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24); }
uint64_t round_up(uint64_t v) { return (v + kSector - 1) / kSector * kSector; }
std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
}  // namespace

bool parse_afs(const ReadFn& read, uint64_t file_size, std::vector<AfsEntry>* entries, std::string* err) {
    auto fail = [&](const char* m) { if (err) *err = m; return false; };
    uint8_t h[8];
    if (file_size < 16 || !read(0, 8, h)) return fail("too small to be an AFS archive");
    if (std::memcmp(h, "AFS\0", 4) != 0) return fail("not an AFS archive");
    const uint32_t count = le32(h + 4);
    if (count == 0 || count > 1000000 || 8ull + count * 8ull + 8 > file_size) return fail("bad entry count");
    std::vector<uint8_t> t(count * 8u + 8u);
    if (!read(8, static_cast<uint32_t>(t.size()), t.data())) return fail("can't read the entry table");
    entries->assign(count, {});
    for (uint32_t i = 0; i < count; i++) {
        (*entries)[i].offset = le32(&t[i * 8]);
        (*entries)[i].size = le32(&t[i * 8 + 4]);
        if (uint64_t((*entries)[i].offset) + (*entries)[i].size > file_size) return fail("an entry runs past the end of the file");
    }
    // The name table pointer usually follows the entry table; some archives keep it just before the first entry.
    uint32_t noff = le32(&t[count * 8]), nsize = le32(&t[count * 8 + 4]);
    if (noff == 0 && (*entries)[0].offset >= 8) {
        uint8_t p[8];
        if (read((*entries)[0].offset - 8, 8, p)) { noff = le32(p); nsize = le32(p + 4); }
    }
    if (noff && nsize >= count * kNameEntry && uint64_t(noff) + nsize <= file_size) {
        std::vector<uint8_t> n(count * kNameEntry);
        if (read(noff, static_cast<uint32_t>(n.size()), n.data())) {
            for (uint32_t i = 0; i < count; i++) {
                const char* s = reinterpret_cast<const char*>(&n[i * kNameEntry]);
                (*entries)[i].name.assign(s, strnlen(s, 32));
            }
        }
    }
    return true;
}

bool AfsOverlay::open(const ReadFn& read, uint64_t file_size, std::string* err, uint64_t appended_base) {
    base_ = read;
    file_size_ = file_size;
    if (!parse_afs(read, file_size, &entries_, err)) return false;
    toc_pos_ = 8;
    names_ptr_pos_ = 8 + uint64_t(entries_.size()) * 8;
    uint8_t p[8] = {};
    read(names_ptr_pos_, 8, p);
    names_off_ = le32(p);
    names_size_ = le32(p + 4);
    if (names_off_ == 0 && entries_[0].offset >= 8) {
        names_ptr_pos_ = entries_[0].offset - 8;
        read(names_ptr_pos_, 8, p);
        names_off_ = le32(p);
        names_size_ = le32(p + 4);
    }
    if (names_off_ + names_size_ > file_size_) names_off_ = names_size_ = 0;
    appended_base_ = appended_base ? round_up(appended_base) : round_up(file_size);
    if (appended_base_ < round_up(file_size)) { if (err) *err = "appended data must go past the end of the archive"; return false; }
    virtual_size_ = file_size_;
    repl_.clear();
    placed_.clear();
    patched_.clear();
    built_ = false;
    return true;
}

int AfsOverlay::find(const std::string& name) const {
    const std::string n = lower(name);
    for (size_t i = 0; i < entries_.size(); i++)
        if (!entries_[i].name.empty() && lower(entries_[i].name) == n) return static_cast<int>(i);
    return -1;
}

bool AfsOverlay::replace(int index, std::vector<uint8_t> data, std::string* err) {
    if (index < 0 || index >= static_cast<int>(entries_.size())) { if (err) *err = "no such entry"; return false; }
    if (data.size() > 0xFFFFFFFFull) { if (err) *err = "replacement too big"; return false; }
    repl_[index] = std::move(data);
    built_ = false;
    return true;
}

bool AfsOverlay::replace(const std::string& name, std::vector<uint8_t> data, std::string* err) {
    const int i = find(name);
    if (i < 0) { if (err) *err = "the archive has no entry named " + name; return false; }
    return replace(i, std::move(data), err);
}

bool AfsOverlay::build(std::string* err) {
    placed_.clear();
    patched_.clear();
    uint64_t next = appended_base_;
    auto put32 = [&](uint64_t at, uint32_t v) { for (int b = 0; b < 4; b++) patched_[at + b] = uint8_t(v >> (8 * b)); };
    for (auto& [idx, data] : repl_) {
        const AfsEntry& e = entries_[idx];
        const uint64_t slot = round_up(std::max<uint64_t>(e.size, 1));
        uint64_t start, slot_end;
        if (data.size() <= slot) {
            start = e.offset;  // fits: in place; the whole old slot is covered, so no old bytes show through
            slot_end = start + slot;
        } else {
            start = next;
            next = round_up(next + data.size());
            if (start > 0xFFFFFFFFull || next > 0xFFFFFFFFull + 1ull) {
                if (err) *err = "replacements don't fit in a 4 GB archive offset range";
                return false;
            }
            slot_end = next;
        }
        placed_.push_back({start, data, slot_end});
        put32(toc_pos_ + uint64_t(idx) * 8, static_cast<uint32_t>(start));
        put32(toc_pos_ + uint64_t(idx) * 8 + 4, static_cast<uint32_t>(data.size()));
        if (names_off_ && names_size_ >= entries_.size() * uint64_t(kNameEntry))
            put32(names_off_ + uint64_t(idx) * kNameEntry + 44, static_cast<uint32_t>(data.size()));
    }
    // Two in-place replacements can't overlap (their slots are separate entries); appended ones are laid out in turn.
    virtual_size_ = std::max<uint64_t>(file_size_, next == appended_base_ ? file_size_ : next);
    built_ = true;
    return true;
}

bool AfsOverlay::read(uint64_t offset, uint32_t len, uint8_t* out) const {
    if (!built_ && !repl_.empty()) return false;  // build() first
    if (offset + len > virtual_size_) return false;
    // Start from the original where it exists (zeros past its end), then splice replacements and patched bytes in.
    if (offset < file_size_) {
        const uint32_t n = static_cast<uint32_t>(std::min<uint64_t>(len, file_size_ - offset));
        if (!base_(offset, n, out)) return false;
        if (n < len) std::memset(out + n, 0, len - n);
    } else {
        std::memset(out, 0, len);
    }
    const uint64_t end = offset + len;
    for (const auto& p : placed_) {
        if (p.slot_end <= offset || p.start >= end) continue;
        // inside this replacement's slot: its data, zeros after it (the game reads 'size' bytes)
        const uint64_t a = std::max(offset, p.start), b = std::min(end, p.slot_end);
        for (uint64_t o = a; o < b; o++) {
            const uint64_t k = o - p.start;
            out[o - offset] = k < p.data.size() ? p.data[k] : 0;
        }
    }
    for (auto it = patched_.lower_bound(offset); it != patched_.end() && it->first < end; ++it) out[it->first - offset] = it->second;
    return true;
}
}  // namespace b3mod

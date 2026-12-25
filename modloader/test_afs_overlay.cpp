// Tests with a made-up AFS archive (no game data).
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "afs_overlay.h"
using namespace b3mod;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static void put32(std::vector<uint8_t>& b, size_t at, uint32_t v) { for (int i = 0; i < 4; i++) b[at + i] = uint8_t(v >> (8 * i)); }

// 3 entries at 0x800, 0x1000, 0x1800 ("alpha.bin" 100 B, "beta.bin" 3000 B, "gamma.bin" 10 B), name table at 0x3000.
static std::vector<uint8_t> make_afs(bool names_before_first = false) {
    std::vector<uint8_t> f(0x3800, 0);
    std::memcpy(f.data(), "AFS\0", 4);
    put32(f, 4, 3);
    const uint32_t off[3] = {0x800, 0x1000, 0x2000}, sz[3] = {100, 3000, 10};
    const char* names[3] = {"alpha.bin", "beta.bin", "gamma.bin"};
    for (int i = 0; i < 3; i++) {
        put32(f, 8 + i * 8, off[i]);
        put32(f, 12 + i * 8, sz[i]);
        for (uint32_t k = 0; k < sz[i]; k++) f[off[i] + k] = uint8_t('A' + i);
        std::memcpy(&f[0x3000 + i * 48], names[i], std::strlen(names[i]));
        put32(f, 0x3000 + i * 48 + 44, sz[i]);
    }
    if (names_before_first) { put32(f, 0x800 - 8, 0x3000); put32(f, 0x800 - 4, 3 * 48); }
    else { put32(f, 8 + 3 * 8, 0x3000); put32(f, 12 + 3 * 8, 3 * 48); }
    return f;
}

static ReadFn reader(const std::vector<uint8_t>& f) {
    return [&f](uint64_t o, uint32_t n, uint8_t* out) {
        if (o + n > f.size()) return false;
        std::memcpy(out, f.data() + o, n);
        return true;
    };
}

int main() {
    for (bool before : {false, true}) {
        auto f = make_afs(before);
        std::vector<AfsEntry> e;
        std::string err;
        CHECK(parse_afs(reader(f), f.size(), &e, &err));
        CHECK(e.size() == 3 && e[1].offset == 0x1000 && e[1].size == 3000 && e[2].name == "gamma.bin");
    }
    auto f = make_afs();
    AfsOverlay ov;
    std::string err;
    CHECK(ov.open(reader(f), f.size(), &err));
    CHECK(ov.find("BETA.BIN") == 1 && ov.find("nope") == -1);
    // a smaller file in place, a bigger one appended
    CHECK(ov.replace("alpha.bin", std::vector<uint8_t>(50, 'x'), &err));
    CHECK(ov.replace(2, std::vector<uint8_t>(5000, 'y'), &err));
    CHECK(!ov.replace("missing.bin", {1}, &err));
    CHECK(ov.build(&err));
    // the game parses the TOC through the overlay and sees the new sizes and offsets
    std::vector<AfsEntry> v;
    ReadFn vread = [&ov](uint64_t o, uint32_t n, uint8_t* out) { return ov.read(o, n, out); };
    CHECK(parse_afs(vread, ov.virtual_size(), &v, &err));
    CHECK(v[0].offset == 0x800 && v[0].size == 50);
    CHECK(v[1].offset == 0x1000 && v[1].size == 3000);          // untouched
    CHECK(v[2].offset == 0x3800 && v[2].size == 5000);          // appended just past the original end
    std::vector<uint8_t> buf(5000);
    CHECK(ov.read(v[0].offset, 50, buf.data()) && buf[0] == 'x' && buf[49] == 'x');
    CHECK(ov.read(v[0].offset + 50, 10, buf.data()) && buf[0] == 0);  // rest of the slot: zeros, not old data
    CHECK(ov.read(v[1].offset, 3000, buf.data()) && buf[0] == 'B' && buf[2999] == 'B');
    CHECK(ov.read(v[2].offset, 5000, buf.data()) && buf[0] == 'y' && buf[4999] == 'y');
    // the original archive itself is never changed
    CHECK(f[0x800] == 'A' && f[8] == 0x00 && f[9] == 0x08);
    // name table size patched too
    uint8_t nt[4];
    CHECK(ov.read(0x3000 + 2 * 48 + 44, 4, nt) && (nt[0] | (nt[1] << 8)) == 5000);
    // a small replacement for the big entry: none of the old bytes show anywhere in its old slot
    AfsOverlay ov4;
    CHECK(ov4.open(reader(f), f.size(), &err) && ov4.replace(1, std::vector<uint8_t>(10, 'w'), &err) && ov4.build(&err));
    std::vector<uint8_t> slot(4096);
    CHECK(ov4.read(0x1000, 4096, slot.data()) && slot[9] == 'w' && slot[10] == 0 && slot[2999] == 0 && slot[4095] == 0);
    // later mods win
    CHECK(ov.replace("alpha.bin", std::vector<uint8_t>(20, 'z'), &err) && ov.build(&err));
    CHECK(ov.read(0x800, 1, buf.data()) && buf[0] == 'z');
    // a disc-sector runtime puts appended data past the end of the disc instead
    AfsOverlay ov2;
    CHECK(ov2.open(reader(f), f.size(), &err, 0x100000));
    CHECK(ov2.replace(2, std::vector<uint8_t>(5000, 'q'), &err) && ov2.build(&err));
    ReadFn vread2 = [&ov2](uint64_t o, uint32_t n, uint8_t* out) { return ov2.read(o, n, out); };
    CHECK(parse_afs(vread2, ov2.virtual_size(), &v, &err) && v[2].offset == 0x100000);
    // bad input
    std::vector<uint8_t> junk(64, 0);
    CHECK(!parse_afs(reader(junk), junk.size(), &v, &err));
    AfsOverlay ov3;
    CHECK(!ov3.open(reader(f), f.size(), &err, 0x100));  // can't append inside the archive
    std::printf(fails ? "%d FAILED\n" : "all mod-loader checks passed\n", fails);
    return fails ? 1 : 0;
}

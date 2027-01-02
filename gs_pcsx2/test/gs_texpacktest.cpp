// Budokai 3 recomp: end-to-end test of texture packs (PCSX2's texture replacement through our bridge), with no game
// data: uploads a made-up 32x32 texture, draws it on a sprite every frame, and reads the picture back.
//   gs_texpacktest RESOURCES_DIR dump      PS2X_TEXTURE_DUMP=on: the texture should be saved under dumps/
//   gs_texpacktest RESOURCES_DIR replace   a pack replaces it: the sprite should turn the pack's colour
// Use PS2X_TEXTURES_DIR to point both runs at the same scratch folder.
#include "pcsx2gs_bridge.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

static void ad(std::vector<uint64_t> &q, uint64_t reg, uint64_t value) { q.push_back(value); q.push_back(reg); }

static void send(std::vector<uint64_t> &q)
{
    std::vector<uint64_t> pkt{(q.size() / 2) | (1ull << 15) | (1ull << 60), 0xE};
    pkt.insert(pkt.end(), q.begin(), q.end());
    pcsx2gs::transfer(3, pkt.data(), static_cast<uint32_t>(pkt.size() / 2));
    q.clear();
}

int main(int argc, char **argv)
{
    if (argc < 3) { std::fprintf(stderr, "usage: %s RESOURCES_DIR dump|replace\n", argv[0]); return 2; }
    const std::string mode = argv[2];
    pcsx2gs::Options opt;
    opt.resourcesDir = argv[1];
    if (!pcsx2gs::open(opt)) { std::puts("FAIL open"); return 1; }
    uint8_t *r = pcsx2gs::privRegs();
    auto w64 = [&](uint32_t off, uint64_t v) { std::memcpy(r + off, &v, 8); };
    w64(0x0000, 0x1u | (1u << 2) | (1u << 5) | (0xFFu << 8));
    w64(0x0020, 1);
    w64(0x0070, 10u << 9);
    w64(0x0080, 0x27cull | (0x32ull << 12) | (3ull << 23) | (0x9ffull << 32) | (0x1bfull << 44));

    // A 32x32 texture at block 0x2000: a checker of two greens, so its hash isn't that of a blank texture.
    constexpr uint64_t kTbp = 0x2000;
    std::vector<uint64_t> q;
    ad(q, 0x50, (kTbp << 32) | (1ull << 48) | (0ull << 56)); // BITBLTBUF DBP, DBW 1 (64 px), CT32
    ad(q, 0x51, 0);                                          // TRXPOS
    ad(q, 0x52, 32ull | (32ull << 32));                      // TRXREG 32x32
    ad(q, 0x53, 0);                                          // TRXDIR host -> local
    send(q);
    std::vector<uint32_t> tex(32 * 32);
    for (int y = 0; y < 32; ++y)
        for (int x = 0; x < 32; ++x)
            tex[y * 32 + x] = (((x / 4) + (y / 4)) & 1) ? 0x8000C000u : 0x80008000u; // A B G R
    std::vector<uint64_t> img{(tex.size() / 4) | (1ull << 15) | (2ull << 58), 0};   // IMAGE, NLOOP = qwords
    img.resize(2 + tex.size() / 2);
    std::memcpy(img.data() + 2, tex.data(), tex.size() * 4);
    pcsx2gs::transfer(3, img.data(), static_cast<uint32_t>(img.size() / 2));

    uint32_t lastPx = 0;
    bool seen = false;
    for (int frame = 0; frame < 120 && !seen; ++frame)
    {
        ad(q, 0x4C, 10ull << 16);                       // FRAME_1
        ad(q, 0x40, (639ull << 16) | (447ull << 48));   // SCISSOR_1
        ad(q, 0x18, 0);                                 // XYOFFSET_1
        ad(q, 0x47, (1ull << 16) | (1ull << 17));       // TEST_1
        ad(q, 0x4E, (0x8Cull) | (1ull << 32));          // ZBUF_1
        ad(q, 0x1A, 1);                                 // PRMODECONT
        ad(q, 0x00, 6);                                 // PRIM sprite
        ad(q, 0x01, 0x80000000u);                       // black background
        ad(q, 0x05, 0);
        ad(q, 0x05, (640ull << 4) | (448ull << 20));
        ad(q, 0x06, kTbp | (1ull << 14) | (0ull << 20) | (5ull << 26) | (5ull << 30) | (1ull << 34) | (1ull << 35));
        ad(q, 0x00, 6 | (1 << 4) | (1 << 8));           // PRIM sprite, TME, FST (UV)
        ad(q, 0x01, 0x80808080u);
        ad(q, 0x03, 0);                                 // UV 0,0
        ad(q, 0x05, (100ull << 4) | (100ull << 20));
        ad(q, 0x03, (32ull << 4) | (32ull << 20));      // UV 32,32
        ad(q, 0x05, (300ull << 4) | (200ull << 20));
        send(q);
        pcsx2gs::vsync(frame & 1, true);
        uint32_t w = 0, h = 0;
        std::vector<uint32_t> px;
        if (!pcsx2gs::readFrame(w, h, px) || w == 0) { std::puts("FAIL readFrame"); return 1; }
        lastPx = px[static_cast<size_t>(h * 150 / 448) * w + (w * 150 / 640)];
        const uint32_t red = lastPx & 0xFF, green = (lastPx >> 8) & 0xFF, blue = (lastPx >> 16) & 0xFF;
        if (mode == "replace" && red > 0xC0 && green < 0x40 && blue > 0xC0)
            seen = true; // the pack is magenta
        if (mode == "dump" && frame >= 10)
            break;
    }
    std::printf("pixel in the sprite after the last frame: %08x\n", lastPx);
    pcsx2gs::close(); // brings the counts up to date
    const pcsx2gs::TextureCounts c = pcsx2gs::textureCounts();
    std::printf("counts: loaded %u matched %u looked up %u pack files %u\n", c.loaded, c.matched, c.lookedUp, c.packFiles);
    pcsx2gs::textureSummary(); // a "[textures] ... at exit" line, or nothing without a pack
    if (mode == "replace")
    {
        std::puts(seen ? "PASS replaced" : "FAIL not replaced");
        const bool counted = seen && c.loaded == 1 && c.matched == 1 && c.lookedUp >= 1 && c.packFiles >= 1;
        if (seen)
            std::puts(counted ? "PASS counted" : "FAIL counts");
        return counted ? 0 : 1;
    }
    std::puts("dump run done (check the dumps folder)");
    return 0;
}

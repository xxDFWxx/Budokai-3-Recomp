// Budokai 3 recomp: self-test for the PCSX2 GS bridge. Draws a blue full-screen sprite and a red sprite at
// (100,100)-(300,200) into a 640x448 frame, presents it, reads the frame back and checks two pixels.
// Usage: gs_selftest RESOURCES_DIR [out.ppm]
#include "pcsx2gs_bridge.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

static void ad(std::vector<uint64_t> &q, uint64_t reg, uint64_t value) { q.push_back(value); q.push_back(reg); }

int main(int argc, char **argv)
{
    if (argc < 2) { std::fprintf(stderr, "usage: %s RESOURCES_DIR [out.ppm]\n", argv[0]); return 2; }
    pcsx2gs::Options opt;
    opt.resourcesDir = argv[1];
    if (!pcsx2gs::open(opt)) { std::puts("FAIL open"); return 1; }

    uint8_t *r = pcsx2gs::privRegs();
    auto w64 = [&](uint32_t off, uint64_t v) { std::memcpy(r + off, &v, 8); };
    w64(0x0000, 0x1u | (1u << 2) | (1u << 5) | (0xFFu << 8));            // PMODE: circuit 1, ALP=FF
    w64(0x0020, 1);                                                        // SMODE2: interlaced, field
    w64(0x0070, 10u << 9);                                                 // DISPFB1: FBP 0, FBW 10 (640), PSMCT32
    w64(0x0080, 0x27cull | (0x32ull << 12) | (3ull << 23) | (0x9ffull << 32) | (0x1bfull << 44)); // DISPLAY1 640x448

    std::vector<uint64_t> q;
    const uint64_t nreg = 1, regsAD = 0xE;
    auto sprite = [&](uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1, uint32_t rgba) {
        ad(q, 0x00, 6);                                  // PRIM sprite
        ad(q, 0x01, rgba);                               // RGBAQ
        ad(q, 0x05, (uint64_t(x0) << 4) | (uint64_t(y0) << 20));
        ad(q, 0x05, (uint64_t(x1) << 4) | (uint64_t(y1) << 20));
    };
    ad(q, 0x4C, 10ull << 16);                            // FRAME_1 FBP 0, FBW 10
    ad(q, 0x40, (639ull << 16) | (447ull << 48));        // SCISSOR_1
    ad(q, 0x18, 0);                                      // XYOFFSET_1
    ad(q, 0x47, (1ull << 16) | (1ull << 17));            // TEST_1 ZTE on, ZTST always
    ad(q, 0x4E, (0x8Cull) | (1ull << 32));               // ZBUF_1 ZBP 0x8C, ZMSK
    ad(q, 0x1A, 1);                                      // PRMODECONT
    sprite(0, 0, 640, 448, 0x80FF0000u);                 // blue (A,B,G,R from high to low)
    sprite(100, 100, 300, 200, 0x800000FFu);             // red
    const uint64_t nloop = q.size() / 2;
    std::vector<uint64_t> pkt{nloop | (1ull << 15) | (nreg << 60), regsAD};
    pkt.insert(pkt.end(), q.begin(), q.end());
    pcsx2gs::transfer(3, pkt.data(), static_cast<uint32_t>(pkt.size() / 2));
    pcsx2gs::vsync(0, true);

    uint32_t w = 0, h = 0;
    std::vector<uint32_t> px;
    if (!pcsx2gs::readFrame(w, h, px) || w == 0) { std::puts("FAIL readFrame"); return 1; }
    auto at = [&](uint32_t x, uint32_t y) { return px[static_cast<size_t>(y) * w + x]; };
    const uint32_t inRed = at(w * 150 / 640, h * 150 / 448), inBlue = at(w * 20 / 640, h * 20 / 448);
    std::printf("frame %ux%u pixel(150,150)=%08x pixel(20,20)=%08x\n", w, h, inRed, inBlue);
    if (argc > 2)
    {
        FILE *f = std::fopen(argv[2], "wb");
        std::fprintf(f, "P6 %u %u 255\n", w, h);
        for (uint32_t p : px) { uint8_t c[3] = {uint8_t(p), uint8_t(p >> 8), uint8_t(p >> 16)}; std::fwrite(c, 1, 3, f); }
        std::fclose(f);
    }
    const bool redOk = (inRed & 0xFF) > 0xC0 && ((inRed >> 16) & 0xFF) < 0x40;
    const bool blueOk = ((inBlue >> 16) & 0xFF) > 0xC0 && (inBlue & 0xFF) < 0x40;
    std::puts(redOk && blueOk ? "PASS colours" : "FAIL colours");

    // Asynchronous readback: first call starts a copy (returns false), next call returns that frame.
    std::vector<uint32_t> apx;
    uint32_t aw = 0, ah = 0;
    const bool a1 = pcsx2gs::readFrameAsync(aw, ah, apx);
    pcsx2gs::vsync(1, true);
    const bool a2 = pcsx2gs::readFrameAsync(aw, ah, apx);
    const bool asyncOk = !a1 && a2 && aw == w && ah == h && apx == px;
    std::printf("async readback: first=%d second=%d %ux%u same-as-sync=%d\n", a1, a2, aw, ah, a2 && apx == px);

    // Local -> host download through the FIFO: 16x2 pixels inside the red sprite and 16x2 in the blue area.
    auto download = [&](uint32_t x, uint32_t y, std::vector<uint32_t> &out) {
        std::vector<uint64_t> d;
        ad(d, 0x50, (0ull) | (10ull << 16) | (0ull << 24)); // SBP 0, SBW 10, SPSM CT32
        ad(d, 0x51, uint64_t(x) | (uint64_t(y) << 16));  // TRXPOS SSAX, SSAY
        ad(d, 0x52, 16ull | (2ull << 32));               // TRXREG 16 x 2
        ad(d, 0x53, 1);                                  // TRXDIR local -> host
        std::vector<uint64_t> dp{(d.size() / 2) | (1ull << 15) | (1ull << 60), 0xE};
        dp.insert(dp.end(), d.begin(), d.end());
        pcsx2gs::transfer(3, dp.data(), static_cast<uint32_t>(dp.size() / 2));
        out.assign(32, 0);
        pcsx2gs::readLocalMemory(out.data(), 8); // 32 pixels * 4 bytes = 8 quadwords
    };
    std::vector<uint32_t> red, blue;
    download(150, 150, red);
    download(20, 20, blue);
    bool dlOk = true;
    for (uint32_t v : red) dlOk &= (v & 0xFFFFFFu) == 0x0000FFu;
    for (uint32_t v : blue) dlOk &= (v & 0xFFFFFFu) == 0xFF0000u;
    std::printf("download: red[0]=%08x blue[0]=%08x all-match=%d\n", red[0], blue[0], dlOk);

    // Unsynced read (no GPU readback first): reported, not required to match.
    uint32_t uq[4] = {};
    pcsx2gs::readLocalMemoryUnsync(uq, 1, (10ull << 16), 150ull | (150ull << 16), 4ull | (1ull << 32));
    std::printf("unsync read at (150,150): %08x (after the download above, so GS memory is current)\n", uq[0]);

    const bool ok = redOk && blueOk && asyncOk && dlOk;
    std::puts(ok ? "PASS" : "FAIL");
    pcsx2gs::close();
    return ok ? 0 : 1;
}

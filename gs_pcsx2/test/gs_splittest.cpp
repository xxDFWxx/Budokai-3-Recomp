// Budokai 3 recomp: does PCSX2's GSState::Transfer resume a GIF packet that arrives in pieces? (round 37 crash check)
// Each case runs in its own child process with its own GS. Every piece is copied so that it ends exactly at the end of
// a readable page, followed by an unreadable page: any read past a piece faults at once. A case "PASS"es if the GS
// takes all pieces without faulting. Hand-made packets only (no game data).
// Round 37 fix check: every case must now pass, and the GS state after the pieces (PATH2 loop state, PRIM, primitives and
// draws counted by PCSX2) must equal the state after the same packet sent whole. Run once as is (whole-packet hold on, plus
// the Transfer guard) and once with PS2X_GS_HOLD_PACKETS=0 (the guard alone).
// Usage: gs_splittest RESOURCES_DIR
#include "pcsx2gs_bridge.h"
#include <csignal>
#include <cstdlib>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <sys/mman.h>
#include <sys/wait.h>
#include <ucontext.h>
#include <unistd.h>
#include <vector>

namespace pcsx2gs { void debugState(uint64_t out[9]); } // bridge test hook

namespace
{
    uint64_t *g_state = nullptr; // shared with the parent
    uint8_t *g_guard = nullptr;
    void onSegv(int, siginfo_t *si, void *uc)
    {
        const auto *ctx = static_cast<const ucontext_t *>(uc);
        char buf[160];
        const int n = std::snprintf(buf, sizeof buf, "  SIGSEGV at address %p (guard page starts %p, %s), rip=%p\n", si->si_addr,
                                    static_cast<void *>(g_guard),
                                    (si->si_addr >= g_guard && si->si_addr < g_guard + 4096) ? "IN the guard page: read past the piece" : "elsewhere",
                                    reinterpret_cast<void *>(ctx->uc_mcontext.gregs[REG_RIP]));
        (void)!write(2, buf, n);
        _exit(77);
    }

    // GIF tag, PACKED, with up to 16 register descriptors (low nibble first).
    void tag(std::vector<uint64_t> &q, uint32_t nloop, bool eop, const std::vector<uint8_t> &regs, uint32_t prim = 0)
    {
        uint64_t r = 0;
        for (size_t i = 0; i < regs.size(); ++i)
            r |= uint64_t(regs[i] & 0xF) << (4 * i);
        q.push_back(uint64_t(nloop) | (eop ? (1ull << 15) : 0) | (prim ? ((1ull << 46) | (uint64_t(prim) << 47)) : 0) | (uint64_t(regs.size() & 0xF) << 60));
        q.push_back(r);
    }
    // One packed quadword for register descriptor d (values chosen to be harmless).
    void data(std::vector<uint64_t> &q, uint8_t d, uint32_t i)
    {
        switch (d)
        {
        case 0x0: q.push_back(6); q.push_back(0); break;                                    // PRIM: sprite
        case 0x1: q.push_back(0x80u | (0x40u << 8)); q.push_back(0x80u | (0x80ull << 32)); break; // RGBAQ
        case 0xE: // A+D: loop i writes FOGCOL, TEXA, DIMX in turn, with values that depend on the loop and position
        {
            static uint32_t n = 0; const uint8_t addr[3] = {0x3d, 0x3b, 0x44};
            const uint64_t v = uint64_t((i * 16 + (++n & 15) + 1) * 0x0101u);
            q.push_back(v); q.push_back(addr[(i + n) % 3]); break;
        }
        default: q.push_back(uint64_t((100 + 10 * i) << 4) | (uint64_t((100 + 10 * i) << 4) << 32)); q.push_back(0); break; // XYZ2
        }
    }

    struct Case
    {
        const char *name;
        const char *expect;
        std::vector<uint8_t> regs;
        uint32_t nloop;
        std::vector<uint32_t> cuts; // piece sizes in quadwords (the tag counts as one); must add up to the packet
        uint32_t prim = 0;          // PRE + PRIM in the tag (0 = none)
    };

    int runCase(const char *res, const Case &c)
    {
        std::vector<uint64_t> pkt;
        tag(pkt, c.nloop, true, c.regs, c.prim);
        for (uint32_t l = 0; l < c.nloop; ++l)
            for (uint8_t d : c.regs)
                data(pkt, d, l);
        const uint32_t total = static_cast<uint32_t>(pkt.size() / 2);
        uint32_t sum = 0;
        for (uint32_t s : c.cuts)
            sum += s;
        if (sum != total)
        {
            std::printf("  bad case: pieces add up to %u, packet is %u quadwords\n", sum, total);
            return 2;
        }
        pcsx2gs::Options opt;
        opt.resourcesDir = res;
        if (!pcsx2gs::open(opt))
        {
            std::puts("  FAIL open");
            return 3;
        }
        // Two pages per piece: data at the end of the first, the second unreadable.
        uint8_t *area = static_cast<uint8_t *>(mmap(nullptr, 8192, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
        g_guard = area + 4096;
        mprotect(g_guard, 4096, PROT_NONE);
        struct sigaction sa{};
        sa.sa_sigaction = onSegv;
        sa.sa_flags = SA_SIGINFO;
        sigaction(SIGSEGV, &sa, nullptr);
        uint32_t at = 0;
        for (size_t i = 0; i < c.cuts.size(); ++i)
        {
            const uint32_t qw = c.cuts[i];
            uint8_t *dst = g_guard - qw * 16u;
            std::memcpy(dst, reinterpret_cast<const uint8_t *>(pkt.data()) + at * 16u, qw * 16u);
            std::printf("  piece %zu: %u quadword(s)\n", i + 1, qw);
            std::fflush(stdout);
            pcsx2gs::transfer(2, dst, qw); // path 2 = Transfer<1>, as in the crash
            at += qw;
        }
        pcsx2gs::debugState(g_state);
        pcsx2gs::vsync(0, true);
        pcsx2gs::close();
        return 0;
    }
}

int main(int argc, char **argv)
{
    if (argc < 2)
    {
        std::fprintf(stderr, "usage: %s RESOURCES_DIR\n", argv[0]);
        return 2;
    }
    const std::vector<uint8_t> two{0x0, 0x5};       // PRIM, XYZ2
    const std::vector<uint8_t> three{0x0, 0x1, 0x5}; // PRIM, RGBAQ, XYZ2
    const std::vector<Case> cases{
        {"A whole packet in one piece", "ok", two, 3, {7}},
        {"B cut between loops (piece 2 starts at a loop start)", "ok", two, 3, {3, 4}},
        {"C cut inside a loop, piece 2 holds all the rest", "ok", two, 3, {2, 5}},
        {"D cut inside a loop, piece 2 ends with that loop, more loops follow", "ok (read past before the fix)", two, 3, {2, 1, 4}},
        {"E cut inside a loop, piece 2 ends inside the same loop", "ok (read past before the fix)", three, 2, {2, 1, 4}},
        {"F cut inside a loop, piece 2 ends inside a LATER loop", "ok", three, 3, {2, 4, 4}},
        {"G cut inside a loop, piece 2 ends at a later loop end", "ok", three, 3, {2, 5, 3}},
        {"H like D, drawing sprites (PRE sprite, XYZ2 XYZ2)", "ok", {0x5, 0x5}, 3, {2, 1, 4}, 6},
        {"I like D with register writes (PRIM, A+D): every write must land", "ok", {0x0, 0xE}, 3, {2, 1, 4}},
        {"J like E with register writes (PRIM, A+D, A+D)", "ok", {0x0, 0xE, 0xE}, 2, {2, 1, 4}},
        {"K many small pieces (PRIM, A+D, A+D), 1 qw each", "ok", {0x0, 0xE, 0xE}, 3, {1, 1, 1, 1, 1, 1, 1, 1, 1, 1}},
    };
    g_state = static_cast<uint64_t *>(mmap(nullptr, 4096, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0));
    const char *hv = std::getenv("PS2X_GS_HOLD_PACKETS");
    std::printf("mode: whole-packet hold %s, Transfer guard on\n", (hv && hv[0] == '0') ? "OFF" : "on");
    int bad = 0;
    for (const Case &c : cases)
    {
        std::printf("case %s (expected: %s)\n", c.name, c.expect);
        std::fflush(stdout);
        // Reference: the same packet in one piece.
        Case whole = c;
        uint32_t total = 0;
        for (uint32_t s : c.cuts)
            total += s;
        whole.cuts = {total};
        uint64_t ref[9] = {}, got[9] = {};
        bool ok = false, fault = false, refOk = false;
        for (int pass = 0; pass < 2; ++pass)
        {
            std::memset(g_state, 0xff, 64);
            const pid_t pid = fork();
            if (pid == 0)
                _exit(runCase(argv[1], pass == 0 ? whole : c));
            int st = 0;
            waitpid(pid, &st, 0);
            if (pass == 0) { refOk = WIFEXITED(st) && WEXITSTATUS(st) == 0; std::memcpy(ref, g_state, sizeof ref); }
            else { ok = WIFEXITED(st) && WEXITSTATUS(st) == 0; fault = WIFEXITED(st) && WEXITSTATUS(st) == 77; std::memcpy(got, g_state, sizeof got); }
        }
        const bool same = refOk && ok && std::memcmp(ref, got, 5 * sizeof(uint64_t)) == 0 && got[5] == 0 &&
                          std::memcmp(ref + 6, got + 6, 3 * sizeof(uint64_t)) == 0;
        std::printf("  registers FOGCOL/TEXA/DIMX: pieces %llx %llx %llx, whole %llx %llx %llx\n", (unsigned long long)got[6],
                    (unsigned long long)got[7], (unsigned long long)got[8], (unsigned long long)ref[6], (unsigned long long)ref[7], (unsigned long long)ref[8]);
        std::printf("  result: %s; state after: nloop %llu reg %llu PRIM %llx prims %llu draws %llu held %llu (whole packet: nloop %llu reg %llu PRIM %llx prims %llu draws %llu) -> %s\n",
                    ok ? "no fault" : fault ? "READ PAST THE PIECE (fault)" : "other failure",
                    (unsigned long long)got[0], (unsigned long long)got[1], (unsigned long long)got[2], (unsigned long long)got[3],
                    (unsigned long long)got[4], (unsigned long long)got[5], (unsigned long long)ref[0], (unsigned long long)ref[1],
                    (unsigned long long)ref[2], (unsigned long long)ref[3], (unsigned long long)ref[4], same ? "PASS" : "FAIL");
        if (!same)
            ++bad;
    }
    std::printf("%s: %d of %zu case(s) failed\n", bad ? "SPLIT TEST FAILED" : "SPLIT TEST PASSED", bad, cases.size());
    return bad ? 1 : 0;
}

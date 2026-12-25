// Lockstep and speed test for generic stage 2 (PS2X_VU1_S2ANY=1) on Budokai 3's own VU1 microcode.
// usage: s2any_test SLUS_209.98 RUNS_PER_ENTRY [time]
//   check mode (default): run with PS2X_VU1_DIFF=arch; every run is repeated by the library's differential check
//   on the exact reference code and compared (registers, flags, timing, VU memory, GIF bytes, cycles).
//   time mode: no check; prints the time spent in VU1 runs (compare PS2X_VU1_S2ANY=1 against unset).
// Programs: VIF MPG chunks found in the executable, grouped into code images (new image when a chunk loads at 0).
// Runs: random states (as the runtime's offline test), entries at each image's chunk starts and after every
// E-bit pair's delay slot; a quarter of the runs are cut short and then resumed in slices until they end.
#include "vu1_aot_shared.h"
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>

namespace
{
uint64_t rng = 0x9E3779B97F4A7C15ull;
uint64_t rnd()
{
    rng ^= rng << 13;
    rng ^= rng >> 7;
    rng ^= rng << 17;
    return rng;
}
constexpr uint32_t kEdge[] = {
    0x00000000u, 0x80000000u, 0x00000001u, 0x80000001u, 0x007FFFFFu, 0x807FFFFFu, 0x00800000u, 0x80800000u,
    0x3F800000u, 0xBF800000u, 0x3F000000u, 0x7F7FFFFFu, 0xFF7FFFFFu, 0x7F800000u, 0xFF800000u, 0x7F800001u,
    0x7FC00000u, 0xFFC00000u, 0x7FFFFFFFu, 0xFFFFFFFFu, 0x4B000000u, 0x4B800001u, 0x4F000000u, 0xCF000001u,
    0x5F000000u, 0x7F000000u, 0x00FFFFFFu, 0x39800000u, 0x37FFFFFFu, 0x45800000u, 0x0000FFFFu, 0x00008000u};
uint32_t floatWord()
{
    const uint64_t r = rnd();
    switch (r & 7u)
    {
    case 0:
    case 1:
        return kEdge[(r >> 8) % (sizeof(kEdge) / 4)];
    case 2:
        return static_cast<uint32_t>(r >> 16);
    case 3:
        return static_cast<uint32_t>((r >> 16) & 0xFFu);
    default:
    {
        const float f = static_cast<float>(static_cast<int64_t>((r >> 16) % 2000001u) - 1000000) / 1000.0f;
        uint32_t b;
        std::memcpy(&b, &f, 4);
        return b;
    }
    }
}
int32_t viValue()
{
    const uint64_t r = rnd();
    if ((r & 15u) < 11u)
        return static_cast<int32_t>((r >> 8) & 0x3FFu);
    if ((r & 15u) < 14u)
        return static_cast<int32_t>((r >> 8) & 0xFFFFu);
    constexpr int32_t e[] = {0, 0xFFFF, 0x8000, 0x7FFF};
    return e[(r >> 8) & 3u];
}
void randomState(VU1State &s, uint8_t *data)
{
    auto f = [](float *v) { const uint32_t w = floatWord(); std::memcpy(v, &w, 4); };
    for (int r = 1; r < 32; ++r)
        for (int c = 0; c < 4; ++c)
            f(&s.vf[r][c]);
    for (int r = 1; r < 16; ++r)
        s.vi[r] = viValue();
    for (int c = 0; c < 4; ++c)
        f(&s.acc[c]);
    f(&s.q);
    f(&s.p);
    f(&s.i);
    s.r = 0x3F800000u | static_cast<uint32_t>(rnd() & 0x7FFFFFu);
    s.mac = static_cast<uint32_t>(rnd() & 0xFFFFu);
    s.status = static_cast<uint32_t>(rnd() & 0xFFFu);
    s.clip = static_cast<uint32_t>(rnd() & 0xFFFFFFu);
    for (uint32_t k = 0; k < PS2_VU1_DATA_SIZE; k += 4)
    {
        const uint32_t w = floatWord();
        std::memcpy(data + k, &w, 4);
    }
}

struct Image
{
    std::vector<std::pair<uint32_t, std::vector<uint8_t>>> chunks; // (VU address, bytes)
};

std::vector<Image> findImages(const std::vector<uint8_t> &elf)
{
    std::vector<Image> images;
    for (size_t off = 0; off + 4 <= elf.size(); off += 4)
    {
        uint32_t w;
        std::memcpy(&w, elf.data() + off, 4);
        if (((w >> 24) & 0x7Fu) != 0x4Au || ((off + 4) & 7u) != 0u)
            continue;
        const uint32_t num = ((w >> 16) & 0xFFu) ? ((w >> 16) & 0xFFu) : 256u;
        const uint32_t addr = (w & 0xFFFFu) * 8u;
        if (addr + num * 8u > PS2_VU1_CODE_SIZE || off + 4 + num * 8u > elf.size())
            continue;
        if (addr == 0u || images.empty())
            images.emplace_back();
        images.back().chunks.emplace_back(addr, std::vector<uint8_t>(elf.begin() + off + 4, elf.begin() + off + 4 + num * 8u));
    }
    return images;
}
} // namespace

int main(int argc, char **argv)
{
    using namespace vu1fast;
    if (argc < 3)
    {
        std::fprintf(stderr, "usage: %s SLUS_209.98 RUNS_PER_ENTRY [time]\n", argv[0]);
        return 2;
    }
    const bool timeMode = argc > 3 && std::strcmp(argv[3], "time") == 0;
    std::ifstream in(argv[1], std::ios::binary);
    const std::vector<uint8_t> elf((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const int runsPerEntry = std::atoi(argv[2]);
    std::vector<Image> images = findImages(elf);

    PS2Memory *mem = new PS2Memory();
    mem->initialize();
    GS *gs = new GS();
    if (argc > 3 && std::strcmp(argv[3], "offline") == 0)
    {
        // The runtime's own offline test (PS2X_VU1_OFFLINE_TEST=n, PS2X_VU1_DIFF=arch): every translated program
        // from each entry, n random states each; it starts at the first VU1 program start and ends the process.
        VU1Interpreter v(VU1Interpreter::Unit::VU1);
        v.execute(mem->getVU1Code(), PS2_VU1_CODE_SIZE, mem->getVU1Data(), PS2_VU1_DATA_SIZE, *gs, mem, 0, 0, 0, 100u);
        std::fflush(stderr);
        std::_Exit(0);
    }
    g_offlineTest = true; // nothing goes to a GS
    uint8_t *code = mem->getVU1Code();
    uint8_t *data = mem->getVU1Data();
    uint32_t w0;
    auto bump = [&] { std::memcpy(&w0, code, 4); mem->write32(PS2_VU1_CODE_BASE, w0); };
    g_inReference = true;
    VU1Interpreter *t = new VU1Interpreter(VU1Interpreter::Unit::VU1);
    g_inReference = false;

    uint64_t runs = 0, entriesTotal = 0, pairs = 0;
    double ns = 0.0;
    size_t seenImages = 0;
    std::vector<std::vector<uint8_t>> seen;
    for (const Image &img : images)
    {
        for (uint32_t k = 0; k < PS2_VU1_CODE_SIZE; k += 8)
        {
            const uint32_t pair[2] = {0x8000033cu, 0x400002ffu}; // NOP / NOP with the E bit
            std::memcpy(code + k, pair, 8);
        }
        std::vector<uint32_t> entries;
        for (const auto &c : img.chunks)
        {
            std::memcpy(code + c.first, c.second.data(), c.second.size());
            entries.push_back(c.first);
            for (uint32_t off = 0; off + 16u < c.second.size(); off += 8)
            {
                uint32_t upper;
                std::memcpy(&upper, c.second.data() + off + 4, 4);
                if (upper & 0x40000000u)
                    entries.push_back(c.first + off + 16u);
            }
        }
        std::vector<uint8_t> snapshot(code, code + PS2_VU1_CODE_SIZE);
        bool dup = false;
        for (const auto &s : seen)
            if (s == snapshot)
            {
                dup = true;
                break;
            }
        if (dup)
            continue;
        seen.push_back(std::move(snapshot));
        ++seenImages;
        bump();
        entriesTotal += entries.size();
        for (uint32_t e : entries)
            for (int i = 0; i < runsPerEntry; ++i)
            {
                randomState(t->state(), data);
                const uint32_t top = static_cast<uint32_t>(rnd() & 0x3FFu), itop = static_cast<uint32_t>(rnd() & 0x3FFu);
                const bool sliced = (rnd() & 3u) == 0u;
                const uint64_t p0 = g_runPairs;
                const auto t0 = std::chrono::steady_clock::now();
                const uint64_t mis0 = g_diffMismatches;
                std::vector<uint32_t> budgets;
                if (!sliced)
                {
                    t->execute(code, PS2_VU1_CODE_SIZE, data, PS2_VU1_DATA_SIZE, *gs, mem, e, top, itop, 20000u);
                    ++runs;
                    budgets.push_back(20000u);
                }
                else
                {
                    // Cut short, then resumed in slices: entries and exits of generic stage 2 at arbitrary pairs,
                    // with results still in flight.
                    const uint32_t b0 = 1u + static_cast<uint32_t>(rnd() % 40u);
                    budgets.push_back(b0);
                    t->execute(code, PS2_VU1_CODE_SIZE, data, PS2_VU1_DATA_SIZE, *gs, mem, e, top, itop, b0);
                    ++runs;
                    for (int s = 0; s < 400 && !g_lastRunEnded; ++s)
                    {
                        const uint32_t b = 1u + static_cast<uint32_t>(rnd() % 60u);
                        budgets.push_back(b);
                        const uint64_t m1 = g_diffMismatches;
                        t->resume(code, PS2_VU1_CODE_SIZE, data, PS2_VU1_DATA_SIZE, *gs, mem, top, itop, b);
                        ++runs;
                        if (g_diffMismatches != m1)
                            std::fprintf(stderr, "[s2test] mismatch in resume slice %d (budget %u)\n", s, b);
                    }
                }
                if (g_diffMismatches != mis0)
                {
                    std::fprintf(stderr, "[s2test] image %zu entry 0x%04x run %d sliced=%d budgets:", seenImages - 1, e, i, sliced ? 1 : 0);
                    for (uint32_t b : budgets)
                        std::fprintf(stderr, " %u", b);
                    std::fprintf(stderr, "\n");
                }
                ns += std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count();
                pairs += g_runPairs - p0;
            }
    }
    std::printf("images %zu (unique code images), entries %llu, runs %llu, pairs %llu\n", seenImages,
                static_cast<unsigned long long>(entriesTotal), static_cast<unsigned long long>(runs),
                static_cast<unsigned long long>(pairs));
    std::printf("translated-code pairs %llu\n", static_cast<unsigned long long>(g_aotPairs));
    std::printf("s2any pairs %llu, VU1 time %.1f ms, %.1f ns/pair\n", static_cast<unsigned long long>(g_s2AnyPairs),
                ns / 1e6, pairs ? ns / pairs : 0.0);
    if (!timeMode)
        std::printf("checked runs %llu, mismatching %llu\n", static_cast<unsigned long long>(g_diffRuns),
                    static_cast<unsigned long long>(g_diffMismatches));
    std::fflush(stdout);
    std::_Exit(0);
}

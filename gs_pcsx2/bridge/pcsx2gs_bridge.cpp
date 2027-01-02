// Budokai 3 recomp: implementation of pcsx2gs_bridge.h on top of PCSX2's GS entry points (GS/GS.h).
#include <cstdlib>
#include "pcsx2gs_bridge.h"
#include "gs_options_pcsx2.h"
namespace quickmenu // ps2xRuntime src/lib/host/quickmenu_ui.h (not on this library's include path)
{
    using GraphicsHook = void (*)(const char *key, const char *value);
    // Weak: the renderer's own test programs link without the runtime, where this doesn't exist.
    __attribute__((weak)) void setGraphicsHook(GraphicsHook hook);
}
#include "Config.h"
#include "GS/GS.h"
#include "GS/Renderers/HW/GSTextureReplacements.h"
#include "GS/GSPerfMon.h"
#include "GS/Renderers/Common/GSRenderer.h"
#include "common/Console.h"
#include "common/StringUtil.h"
#include "GS/Renderers/Common/GSDevice.h"
#include <memory>
#include "glad/gl.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <csignal>
#include <cstdarg>
#include <execinfo.h>
#include <unistd.h>
#include <vector>

namespace pcsx2gs
{
    namespace
    {
        alignas(64) uint8_t g_regs[0x2000];
        bool g_open = false;
    }

    // Shader statistics (Budokai 3 recomp, 2026-12-17; logging only): PCSX2 compiles GLSL on first use of each
    // shader variant, on the GS worker. The GL entry points are wrapped (glad function pointers, set after GSopen)
    // to count and time compiles, links and program-binary loads (from PCSX2's shader cache); vsync() prints a
    // "[pcsx2gs] shaders" line every 30 s when anything happened, plus the longest single call.
    namespace shaderstats
    {
        using Clock = std::chrono::steady_clock;
        struct Stat { uint64_t n = 0, ns = 0, maxNs = 0; };
        Stat g_compile, g_link, g_binary;
        uint64_t g_totalCompile = 0, g_totalLink = 0, g_totalBinary = 0;
        PFNGLCOMPILESHADERPROC g_realCompile = nullptr;
        PFNGLLINKPROGRAMPROC g_realLink = nullptr;
        PFNGLPROGRAMBINARYPROC g_realBinary = nullptr;
        Clock::time_point g_last;
        inline void add(Stat &s, Clock::time_point t0)
        {
            const uint64_t ns = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - t0).count());
            ++s.n; s.ns += ns; if (ns > s.maxNs) s.maxNs = ns;
        }
        void GLAD_API_PTR compileShader(GLuint shader) { const auto t0 = Clock::now(); g_realCompile(shader); add(g_compile, t0); }
        void GLAD_API_PTR linkProgram(GLuint program) { const auto t0 = Clock::now(); g_realLink(program); add(g_link, t0); }
        void GLAD_API_PTR programBinary(GLuint program, GLenum format, const void *binary, GLsizei length)
        {
            const auto t0 = Clock::now(); g_realBinary(program, format, binary, length); add(g_binary, t0);
        }
        void install()
        {
            g_last = Clock::now();
            if (glad_glCompileShader && !g_realCompile) { g_realCompile = glad_glCompileShader; glad_glCompileShader = compileShader; }
            if (glad_glLinkProgram && !g_realLink) { g_realLink = glad_glLinkProgram; glad_glLinkProgram = linkProgram; }
            if (glad_glProgramBinary && !g_realBinary) { g_realBinary = glad_glProgramBinary; glad_glProgramBinary = programBinary; }
        }
        void maybeReport()
        {
            const auto now = Clock::now();
            if (now - g_last < std::chrono::seconds(30))
                return;
            const double secs = std::chrono::duration<double>(now - g_last).count();
            g_last = now;
            if (g_compile.n + g_link.n + g_binary.n == 0)
                return;
            g_totalCompile += g_compile.n; g_totalLink += g_link.n; g_totalBinary += g_binary.n;
            std::fprintf(stderr,
                         "[pcsx2gs] shaders last %.0f s: compiled %llu (%.1f ms, longest %.1f), linked %llu (%.1f ms, longest %.1f), "
                         "loaded from cache %llu (%.1f ms, longest %.1f); totals compiled %llu linked %llu cached %llu\n",
                         secs, (unsigned long long)g_compile.n, g_compile.ns / 1e6, g_compile.maxNs / 1e6,
                         (unsigned long long)g_link.n, g_link.ns / 1e6, g_link.maxNs / 1e6,
                         (unsigned long long)g_binary.n, g_binary.ns / 1e6, g_binary.maxNs / 1e6,
                         (unsigned long long)g_totalCompile, (unsigned long long)g_totalLink, (unsigned long long)g_totalBinary);
            g_compile = Stat{}; g_link = Stat{}; g_binary = Stat{};
        }
    }

    namespace texstats
    {
        using Clock = std::chrono::steady_clock;
        std::atomic<uint32_t> g_loaded{0}, g_matched{0}, g_lookedUp{0}, g_packFiles{0};
        Clock::time_point g_read, g_logged;
        void line(const char *when)
        {
            const TextureCounts c = textureCounts();
            char missing[80] = "";
            if (c.matched > c.loaded)
                std::snprintf(missing, sizeof missing, "; %u more matched but not loaded (still loading, or unreadable)", c.matched - c.loaded);
            std::fprintf(stderr, "[textures] replacements%s: %u loaded, %u textures looked up (the pack has %u files%s)\n", when, c.loaded,
                         c.lookedUp, c.packFiles, missing);
        }
        // GS thread. Reads PCSX2's counts once a second, and only when a pack is installed.
        void update(bool now)
        {
            const auto t = Clock::now();
            if (!now && t - g_read < std::chrono::seconds(1))
                return;
            g_read = t;
            if (!GSConfig.LoadTextureReplacements || !GSTextureReplacements::HasAnyReplacementTextures())
                return;
            u32 files = 0, looked = 0, matched = 0;
            GSTextureReplacements::GetLookupCounts(&files, &looked, &matched);
            g_loaded = GSTextureReplacements::GetLoadedTextureCount();
            g_matched = matched;
            g_lookedUp = looked;
            if (g_packFiles.exchange(files) == 0)
                g_logged = t;
            if (t - g_logged >= std::chrono::seconds(60))
            {
                g_logged = t;
                line("");
            }
        }
    }
    TextureCounts textureCounts() { return {texstats::g_loaded, texstats::g_matched, texstats::g_lookedUp, texstats::g_packFiles}; }
    void textureSummary()
    {
        if (texstats::g_packFiles != 0)
            texstats::line(" at exit");
    }

    bool open(const Options &options)
    {
        if (g_open)
            return true;
        std::memset(g_regs, 0, sizeof(g_regs));
        EmuFolders::Resources = options.resourcesDir;
        EmuFolders::Cache = options.cacheDir;
        Pcsx2Config::GSOptions config; // PCSX2 defaults
        const GSRendererType type = options.software ? GSRendererType::SW : GSRendererType::OGL;
        config.Renderer = type;
        config.UpscaleMultiplier = static_cast<float>(options.upscale < 1 ? 1 : options.upscale);
        if (config.UpscaleMultiplier > 1.0f)
        {
            // PCSX2's own game database fixes for Budokai 3 (SLUS-20998, gsHWFixes): halfPixelOffset 4 "aligns post effects",
            // nativeScaling 2 "fixes post-processing and lighting smoothness and position". PCSX2 applies them only above 1x;
            // so do we. PS2X_GS_GAMEFIX=0: leave them off (round 37).
            const char *gf = std::getenv("PS2X_GS_GAMEFIX");
            const bool fix = !(gf && gf[0] == '0');
            if (fix)
            {
                config.UserHacks_HalfPixelOffset = GSHalfPixelOffset::Native;
                config.UserHacks_NativeScaling = GSNativeScaling::Aggressive;
            }
            std::fprintf(stderr, "[pcsx2gs] upscale %gx; game fixes (half-pixel offset native, native scaling aggressive): %s\n",
                         config.UpscaleMultiplier, fix ? "on" : "off (PS2X_GS_GAMEFIX=0)");
        }
        gs_options::applyFromEnv(config); // Beta 2: the player's FXAA, sharpening and colours
        if (&quickmenu::setGraphicsHook != nullptr)
            quickmenu::setGraphicsHook(&gs_options::liveSet); // Beta 2: and changes from the quick menu
        config.DisableShaderCache = options.cacheDir.empty();
        EmuConfig.GS = config;
        const auto openT0 = std::chrono::steady_clock::now();
        if (!GSopen(config, type, g_regs, GSVSyncMode::Disabled, false))
        {
            std::fprintf(stderr, "[pcsx2gs] GSopen failed\n");
            return false;
        }
        g_open = true;
        shaderstats::install();
        std::fprintf(stderr, "[pcsx2gs] shader cache: %s; GSopen took %.1f ms (its own shader compiles included)\n",
                     options.cacheDir.empty() ? "off" : options.cacheDir.c_str(),
                     std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - openT0).count());
        std::fprintf(stderr, "[pcsx2gs] OpenGL: %s | %s\n", reinterpret_cast<const char *>(glGetString(GL_RENDERER)),
            reinterpret_cast<const char *>(glGetString(GL_VERSION)));
        return true;
    }

    namespace
    {
        // Two download buffers (OpenGL pixel-pack buffers with a fence each, see GSDownloadTextureOGL).
        struct AsyncFrame
        {
            std::unique_ptr<GSDownloadTexture> dl;
            u32 w = 0, h = 0;
            bool pending = false;
        };
        AsyncFrame g_async[2];
        GSTexture *g_asyncRt = nullptr;
        u32 g_asyncRtW = 0, g_asyncRtH = 0;
        int g_asyncNext = 0;
    }

    void close()
    {
        if (!g_open)
            return;
        for (auto &f : g_async)
            f = {};
        if (g_asyncRt && g_gs_device)
            g_gs_device->Recycle(g_asyncRt);
        g_asyncRt = nullptr;
        texstats::update(true);
        GSclose();
        g_open = false;
    }

    bool isOpen() { return g_open; }
    uint8_t *privRegs() { return g_regs; }
    // ---- PS2X_GS_PIECE_LOG=1 (round 37 crash check, logging only; nothing is changed or skipped) ----
    // Before each piece, its walk through PCSX2's Transfer is repeated on a COPY of PCSX2's own path state (m_path),
    // without calling any handler, to see where the piece will end. Logged: pieces that end inside a GIF tag or inside
    // a packet, the case where Transfer would read past the piece (a PACKED piece that starts inside a loop and runs out
    // before the loops end: gs_splittest cases D/E), pieces of one path arriving while another path is inside a
    // packet, path state changed between two pieces of a path (by anything else), the simulation disagreeing with
    // PCSX2's real state afterwards, PATH1 data left after EOP (dropped by Transfer), and CSR resets inside a packet.
    namespace piecelog
    {
        const bool on = [] { const char *v = std::getenv("PS2X_GS_PIECE_LOG"); return v && v[0] == '1'; }();
        struct Sim { bool overread = false; uint32_t overreadAt = 0; uint32_t dropped = 0; GIFPath end; };
        struct Snap { uint32_t nloop = 0, nreg = 0, reg = 0, t0 = 0, t1 = 0; bool valid = false; };
        Snap snap(const GIFPath &p) { Snap s; s.nloop = p.nloop; s.nreg = p.nreg; s.reg = p.reg; s.t0 = p.tag.U32[0]; s.t1 = p.tag.U32[1]; s.valid = true; return s; }
        bool same(const Snap &a, const Snap &b) { return a.nloop == b.nloop && a.reg == b.reg && (a.nloop == 0 || (a.nreg == b.nreg && a.t0 == b.t0 && a.t1 == b.t1)); }
        Snap g_after[3];          // PCSX2's real state after our last piece on each path
        bool g_open[3] = {};      // path is inside a packet (inside a tag, or last tag without EOP)
        uint64_t g_pieces[3] = {}, g_midTag[3] = {}, g_midPacket[3] = {}, g_overread[3] = {}, g_interleave[3] = {},
                 g_changed[3] = {}, g_simDiff[3] = {}, g_dropped[3] = {}, g_csrReset = 0;
        int g_lines = 0;
        struct Recent { int path; uint32_t qwc; uint32_t t0, t1; uint32_t nloopIn, regIn; };
        Recent g_ring[16]; uint32_t g_ringPos = 0;
        std::chrono::steady_clock::time_point g_lastSummary = std::chrono::steady_clock::now();
        bool detail() { return g_lines++ < 400; }

        Sim simulate(GIFPath p, const u8 *mem, u32 size, int index)
        {
            Sim s;
            while (size > 0)
            {
                if (p.nloop == 0)
                {
                    p.SetTag(mem);
                    mem += 16;
                    size--;
                }
                else
                {
                    switch (p.tag.FLG)
                    {
                    case GIF_FLG_PACKED:
                    {
                        if (p.reg != 0)
                        {
                            do { mem += 16; size--; } while (p.StepReg() && size > 0 && p.reg != 0);
                            if (p.nloop == 0)
                            {   // round 37 (gs_splittest K): unpatched Transfer then runs its loop once with 0 loops left and
                                // counts down from 0: a read past the piece, or the next tag's data taken as ~4e9 loops.
                                s.overread = true; // the patched Transfer stops here and goes on with the next tag; so does this walk
                                break;
                            }
                        }
                        u32 total = p.nloop * p.nreg;
                        if (size >= total)
                        {
                            size -= total;
                            mem += total * 16;
                            p.nloop = 0;
                        }
                        else
                        {
                            if (size == 0)
                            {
                                s.overread = true;
                                s.end = p;
                                return s;
                            }
                            do { mem += 16; size--; } while (p.StepReg() && size > 0);
                        }
                        break;
                    }
                    case GIF_FLG_REGLIST:
                        size *= 2;
                        do { mem += 8; size--; } while (p.StepReg() && size > 0);
                        if (size & 1)
                            mem += 8;
                        size /= 2;
                        break;
                    default:
                    {
                        const u32 len = std::min(size, p.nloop);
                        mem += len * 16;
                        p.nloop -= len;
                        size -= len;
                        break;
                    }
                    }
                }
                if (index == 0 && p.tag.EOP && p.nloop == 0)
                {
                    s.dropped = size;
                    break;
                }
            }
            s.end = p;
            return s;
        }

        void printRecent()
        {
            std::fprintf(stderr, "[gs-piece]   last pieces (oldest first): ");
            for (uint32_t i = 0; i < 16; ++i)
            {
                const Recent &r = g_ring[(g_ringPos + i) & 15];
                if (r.qwc)
                    std::fprintf(stderr, "P%d:%uqw(in nloop %u reg %u, tag %08x %08x) ", r.path, r.qwc, r.nloopIn, r.regIn, r.t0, r.t1);
            }
            std::fprintf(stderr, "\n");
        }

        void before(int index, const u8 *mem, u32 qwc)
        {
            const GIFPath &real = g_gs_renderer->m_path[index];
            ++g_pieces[index];
            const Snap now = snap(real);
            if (g_after[index].valid && !same(now, g_after[index]))
            {
                ++g_changed[index];
                if (detail())
                    std::fprintf(stderr, "[gs-piece] P%d state CHANGED between pieces: after last piece nloop %u reg %u, now nloop %u reg %u\n",
                                 index + 1, g_after[index].nloop, g_after[index].reg, now.nloop, now.reg);
            }
            for (int o = 0; o < 3; ++o)
                if (o != index && g_open[o])
                {
                    ++g_interleave[index];
                    if (detail())
                        std::fprintf(stderr, "[gs-piece] P%d piece (%u qw) while P%d is inside a packet (nloop %u, reg %u, FLG %u)\n",
                                     index + 1, qwc, o + 1, g_gs_renderer->m_path[o].nloop, g_gs_renderer->m_path[o].reg,
                                     (unsigned)g_gs_renderer->m_path[o].tag.FLG);
                }
            Recent &r = g_ring[g_ringPos++ & 15];
            r = {index + 1, qwc, 0, 0, real.nloop, real.reg};
            std::memcpy(&r.t0, mem, 4);
            std::memcpy(&r.t1, mem + 4, 4);
            const Sim s = simulate(real, mem, qwc, index);
            if (s.overread)
            {
                ++g_overread[index];
                std::fprintf(stderr, "[gs-piece] P%d OVERREAD: Transfer will read past this %u-qw piece (started inside a loop: nloop %u nreg %u reg %u FLG %u; "
                                     "runs out with %u loop(s) left)\n", index + 1, qwc, real.nloop, real.nreg, real.reg, (unsigned)real.tag.FLG, s.end.nloop);
                printRecent();
                std::fflush(stderr);
            }
            if (s.dropped)
            {
                ++g_dropped[index];
                if (detail())
                    std::fprintf(stderr, "[gs-piece] P%d %u qw after EOP left in a %u-qw piece (Transfer drops them)\n", index + 1, s.dropped, qwc);
            }
            g_after[index] = snap(s.end); // prediction, checked after the call
        }

        void after(int index, u32 qwc)
        {
            const GIFPath &real = g_gs_renderer->m_path[index];
            const Snap got = snap(real);
            if (!same(got, g_after[index]))
            {
                ++g_simDiff[index];
                if (detail())
                    std::fprintf(stderr, "[gs-piece] P%d simulation differs from PCSX2 after a %u-qw piece: predicted nloop %u reg %u, real nloop %u reg %u\n",
                                 index + 1, qwc, g_after[index].nloop, g_after[index].reg, got.nloop, got.reg);
            }
            g_after[index] = got;
            const bool midTag = real.nloop != 0;
            const bool midPacket = !midTag && !real.tag.EOP;
            g_midTag[index] += midTag;
            g_midPacket[index] += midPacket;
            g_open[index] = midTag || midPacket;
        }

        void summary()
        {
            const auto now = std::chrono::steady_clock::now();
            if (now - g_lastSummary < std::chrono::seconds(30))
                return;
            g_lastSummary = now;
            for (int i = 0; i < 3; ++i)
                std::fprintf(stderr, "[gs-piece] P%d totals: pieces %llu, ending inside a tag %llu, inside a packet %llu, OVERREAD %llu, interleaved %llu, "
                                     "changed between pieces %llu, simulation differs %llu, dropped after EOP %llu\n", i + 1,
                             (unsigned long long)g_pieces[i], (unsigned long long)g_midTag[i], (unsigned long long)g_midPacket[i],
                             (unsigned long long)g_overread[i], (unsigned long long)g_interleave[i], (unsigned long long)g_changed[i],
                             (unsigned long long)g_simDiff[i], (unsigned long long)g_dropped[i]);
            std::fprintf(stderr, "[gs-piece] CSR resets inside a packet: %llu\n", (unsigned long long)g_csrReset);
        }
    }

    // ---- Crash recorder (round 37; PS2X_GS_CRASH_RECORD=0 = off): on SIGSEGV/SIGBUS in the GS worker, write the stack,
    // the last 16 pieces received from the runtime and the last 16 handed to PCSX2's Transfer (path, size, tag position),
    // the piece being transferred and PCSX2's three path states to stderr (the log), then let the signal take its normal
    // course (the previous handler, or the default: the process ends as before). Other threads: previous handler only.
    namespace crashrec
    {
        const bool on = [] { const char *v = std::getenv("PS2X_GS_CRASH_RECORD"); return !(v && v[0] == '0'); }();
        struct Rec { int path; uint32_t qwc; uint32_t nloop, nreg, reg, flg; uint32_t t0, t1; int what; }; // what: 0 none, 1 received, 2 to Transfer
        Rec g_in[16], g_out[16];
        uint32_t g_inPos = 0, g_outPos = 0;
        volatile int g_curPath = 0; const u8 *volatile g_curMem = nullptr; volatile uint32_t g_curQwc = 0;
        thread_local bool t_worker = false;
        volatile sig_atomic_t g_inHandler = 0;
        struct sigaction g_old[2];
        alignas(16) char g_altStack[64 * 1024];
        bool g_installed = false;

        void put(int fd, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
        void put(int fd, const char *fmt, ...)
        {
            char b[600];
            va_list ap; va_start(ap, fmt); int n = std::vsnprintf(b, sizeof(b), fmt, ap); va_end(ap);
            if (n > 0) { if (n > (int)sizeof(b) - 1) n = sizeof(b) - 1; ssize_t w = ::write(fd, b, (size_t)n); (void)w; }
        }
        void note(Rec *ring, uint32_t &pos, int what, int path, const u8 *mem, uint32_t qwc, const GIFPath *p)
        {
            Rec &r = ring[pos++ & 15];
            r.what = what; r.path = path; r.qwc = qwc;
            r.nloop = p ? p->nloop : 0; r.nreg = p ? p->nreg : 0; r.reg = p ? p->reg : 0; r.flg = p ? (uint32_t)p->tag.FLG : 0;
            std::memcpy(&r.t0, mem, 4); std::memcpy(&r.t1, mem + 4, 4);
        }
        void dumpRing(const char *title, const Rec *ring, uint32_t pos)
        {
            put(2, "[gs-crash] %s (oldest first):\n", title);
            for (uint32_t i = 0; i < 16; ++i)
            {
                const Rec &r = ring[(pos + i) & 15];
                if (r.what)
                    put(2, "[gs-crash]   P%d %u qw; PCSX2 path before it: nloop %u nreg %u reg %u FLG %u; first qw %08x %08x\n",
                        r.path, r.qwc, r.nloop, r.nreg, r.reg, r.flg, r.t0, r.t1);
            }
        }
        void chain(int sig, siginfo_t *si, void *uc)
        {
            const struct sigaction &o = g_old[sig == SIGBUS ? 1 : 0];
            if ((o.sa_flags & SA_SIGINFO) && o.sa_sigaction) { o.sa_sigaction(sig, si, uc); return; }
            if (o.sa_handler != SIG_DFL && o.sa_handler != SIG_IGN && o.sa_handler) { o.sa_handler(sig); return; }
            sigaction(sig, &o, nullptr); // default: returning re-runs the faulting instruction, which now ends the process as before
        }
        void handler(int sig, siginfo_t *si, void *uc);
        void install()
        {
            static bool s_said = false; // start-up line (round 38): say whether the recorder is on
            if (!s_said)
            {
                s_said = true;
                std::fprintf(stderr, on ? "[gs-crash] crash recorder on (PS2X_GS_CRASH_RECORD=0 = off)\n"
                                        : "[gs-crash] crash recorder off (PS2X_GS_CRASH_RECORD=0)\n");
            }
            if (!on || g_installed)
                return;
            t_worker = true;
            void *warm[4]; backtrace(warm, 4); // loads the unwinder now, not inside the handler
            stack_t ss{}; ss.ss_sp = g_altStack; ss.ss_size = sizeof(g_altStack); sigaltstack(&ss, nullptr);
            struct sigaction sa{}; sa.sa_sigaction = handler; sa.sa_flags = SA_SIGINFO | SA_ONSTACK; sigemptyset(&sa.sa_mask);
            sigaction(SIGSEGV, &sa, &g_old[0]);
            sigaction(SIGBUS, &sa, &g_old[1]);
            g_installed = true;
        }
    }

    // ---- Whole GIF packets for PATH2 and PATH3 (round 37, maintainer's go-ahead 2026-12-22; PS2X_GS_HOLD_PACKETS=0 = off,
    // = the old behaviour). PCSX2's own GIF unit (Gif_Unit.h, Execute/ExecuteGSPacket) hands its GS only whole packets (up
    // to EOP; sliced PATH3 images as whole tags). The runtime hands over pieces as they arrive (a VIF1 DIRECT, a GIF DMA
    // chunk), and a PACKED piece that ends inside a loop makes PCSX2's Transfer read past it (gs_splittest D/E; the round
    // 37 crash site). So pieces of PATH2/3 are parsed here and only whole packets go to Transfer; the rest waits for the
    // next piece. Before anything else reaches PCSX2 (another path's piece, vsync, a flush or a read of GS memory) the
    // complete tags held so far are sent, so the order of data is the same as before; only an unfinished tag can wait.
    namespace hold
    {
        const bool on = [] { const char *v = std::getenv("PS2X_GS_HOLD_PACKETS"); return !(v && v[0] == '0'); }();
        struct Path
        {
            std::vector<u8> buf;          // held bytes, starting at a tag boundary
            size_t scan = 0;              // bytes of buf parsed
            uint32_t left = 0;            // data qw left in the tag at scan
            bool eop = false;             // that tag has EOP
            size_t tagEnd = 0, eopEnd = 0; // end of the last complete tag / packet in buf (0 = none)
            uint64_t pieces = 0, direct = 0, heldPieces = 0, packets = 0, tagReleases = 0, keptOver = 0, maxHeld = 0, dropped = 0;
        };
        Path g[2]; // PATH2, PATH3
        std::chrono::steady_clock::time_point g_last = std::chrono::steady_clock::now();
        const char *g_reasonName[4] = {"other path", "vsync", "flush/read", "CSR"};
        uint64_t g_reason[4] = {};

        void parse(Path &h, const u8 *p, size_t n)
        {
            size_t pos = h.scan;
            while (pos + 16 <= n)
            {
                if (h.left == 0)
                {
                    uint64_t t; std::memcpy(&t, p + pos, 8);
                    const uint32_t nloop = (uint32_t)(t & 0x7fff), flg = (uint32_t)((t >> 58) & 3);
                    uint32_t nreg = (uint32_t)((t >> 60) & 15); if (nreg == 0) nreg = 16;
                    h.eop = (t >> 15) & 1;
                    h.left = flg == 0 ? nloop * nreg : flg == 1 ? (nloop * nreg + 1) / 2 : nloop;
                    pos += 16;
                }
                else
                {
                    const size_t take = std::min<size_t>(h.left, (n - pos) / 16);
                    pos += take * 16; h.left -= (uint32_t)take;
                }
                if (h.left == 0) { h.tagEnd = pos; if (h.eop) h.eopEnd = pos; }
            }
            h.scan = pos;
        }
        void consume(Path &h, size_t n)
        {
            h.buf.erase(h.buf.begin(), h.buf.begin() + (ptrdiff_t)n);
            h.scan -= n;
            h.tagEnd = h.tagEnd > n ? h.tagEnd - n : 0;
            h.eopEnd = h.eopEnd > n ? h.eopEnd - n : 0;
        }
    }

    namespace
    {
        void doTransfer(int path, const u8 *mem, uint32_t qwc)
        {
            const int pidx = path == 1 ? 0 : path == 2 ? 1 : 2;
            u8 *m = const_cast<u8 *>(mem);
            if (piecelog::on)
                piecelog::before(pidx, m, qwc);
            if (crashrec::on)
            {
                crashrec::note(crashrec::g_out, crashrec::g_outPos, 2, path, mem, qwc, &g_gs_renderer->m_path[pidx]);
                crashrec::g_curPath = path; crashrec::g_curMem = mem; crashrec::g_curQwc = qwc;
            }
            switch (path)
            {
            case 1: g_gs_renderer->Transfer<0>(m, qwc); break;
            case 2: g_gs_renderer->Transfer<1>(m, qwc); break;
            default: g_gs_renderer->Transfer<2>(m, qwc); break;
            }
            if (crashrec::on)
                crashrec::g_curPath = 0;
            if (piecelog::on)
                piecelog::after(pidx, qwc);
        }
        // Sends the complete tags held for one path (reason: index into g_reasonName).
        void releaseTags(int k, int reason)
        {
            hold::Path &h = hold::g[k];
            if (h.buf.empty())
                return;
            if (h.tagEnd)
            {
                doTransfer(k + 2, h.buf.data(), (uint32_t)(h.tagEnd / 16));
                hold::consume(h, h.tagEnd);
                ++h.tagReleases; ++hold::g_reason[reason];
            }
            if (!h.buf.empty())
                ++h.keptOver;
        }
        void releaseAll(int reason)
        {
            if (!hold::on || !g_open)
                return;
            releaseTags(0, reason);
            releaseTags(1, reason);
        }
        void holdTransfer(int path, const u8 *mem, uint32_t qwc)
        {
            const int k = path - 2;
            hold::Path &h = hold::g[k];
            releaseTags(1 - k, 0); // the other path's complete tags go first, as before
            const size_t bytes = (size_t)qwc * 16;
            ++h.pieces;
            if (h.buf.empty())
            {
                h.scan = 0; h.tagEnd = h.eopEnd = 0;
                hold::parse(h, mem, bytes);
                const size_t e = h.eopEnd;
                if (e)
                    doTransfer(path, mem, (uint32_t)(e / 16));
                if (e == bytes)
                {
                    ++h.direct; h.scan = 0; h.tagEnd = h.eopEnd = 0;
                }
                else
                {
                    h.buf.assign(mem + e, mem + bytes);
                    h.scan -= e; h.tagEnd = h.tagEnd > e ? h.tagEnd - e : 0; h.eopEnd = 0;
                    ++h.heldPieces;
                }
                if (e) ++h.packets;
            }
            else
            {
                h.buf.insert(h.buf.end(), mem, mem + bytes);
                ++h.heldPieces;
                hold::parse(h, h.buf.data(), h.buf.size());
                if (h.eopEnd)
                {
                    doTransfer(path, h.buf.data(), (uint32_t)(h.eopEnd / 16));
                    hold::consume(h, h.eopEnd);
                    ++h.packets;
                }
            }
            if (h.buf.size() > h.maxHeld)
                h.maxHeld = h.buf.size();
            if (h.buf.size() > (64u << 20)) // never seen; a broken stream must not grow without end
            {
                std::fprintf(stderr, "[gs-hold] P%d over 64 MB held without a finished packet: sending it as it is\n", path);
                doTransfer(path, h.buf.data(), (uint32_t)(h.buf.size() / 16));
                h.buf.clear(); h.scan = 0; h.left = 0; h.tagEnd = h.eopEnd = 0;
            }
        }
        void holdSummary()
        {
            const auto now = std::chrono::steady_clock::now();
            if (now - hold::g_last < std::chrono::seconds(30))
                return;
            hold::g_last = now;
            for (int k = 0; k < 2; ++k)
            {
                const hold::Path &h = hold::g[k];
                std::fprintf(stderr, "[gs-hold] P%d totals: pieces %llu (whole %llu, held %llu), packets sent %llu, complete tags sent early %llu, "
                                     "unfinished tag kept over a send %llu, largest held %llu bytes, dropped on reset %llu\n", k + 2,
                             (unsigned long long)h.pieces, (unsigned long long)h.direct, (unsigned long long)h.heldPieces,
                             (unsigned long long)h.packets, (unsigned long long)h.tagReleases, (unsigned long long)h.keptOver,
                             (unsigned long long)h.maxHeld, (unsigned long long)h.dropped);
            }
            std::fprintf(stderr, "[gs-hold] early sends by reason: other path %llu, vsync %llu, flush/read %llu, CSR %llu\n",
                         (unsigned long long)hold::g_reason[0], (unsigned long long)hold::g_reason[1],
                         (unsigned long long)hold::g_reason[2], (unsigned long long)hold::g_reason[3]);
        }
    }

    namespace crashrec
    {
        void handler(int sig, siginfo_t *si, void *uc)
        {
            if (!t_worker || g_inHandler)
            {
                chain(sig, si, uc);
                return;
            }
            g_inHandler = 1;
            const ucontext_t *u = static_cast<const ucontext_t *>(uc);
            put(2, "\n[gs-crash] signal %d in the GS worker: fault address %p, instruction %p; whole-packet hold %s\n", sig, si->si_addr,
                (void *)u->uc_mcontext.gregs[REG_RIP], hold::on ? "on" : "off");
            if (g_curPath)
                put(2, "[gs-crash] inside Transfer: P%d, %u qw at %p (ends %p)\n", g_curPath, g_curQwc, (const void *)g_curMem,
                    (const void *)(g_curMem + (size_t)g_curQwc * 16));
            else
                put(2, "[gs-crash] not inside Transfer\n");
            put(2, "[gs-crash] stack:\n");
            void *fr[48];
            const int k = backtrace(fr, 48);
            backtrace_symbols_fd(fr, k, 2);
            dumpRing("last pieces received from the runtime", g_in, g_inPos);
            dumpRing("last pieces handed to PCSX2 Transfer", g_out, g_outPos);
            if (g_gs_renderer)
                for (int i = 0; i < 3; ++i)
                {
                    const GIFPath &p = g_gs_renderer->m_path[i];
                    put(2, "[gs-crash] PCSX2 path P%d: nloop %u nreg %u reg %u FLG %u EOP %u type %u; tag %08x %08x %08x %08x\n", i + 1,
                        p.nloop, p.nreg, p.reg, (unsigned)p.tag.FLG, (unsigned)p.tag.EOP, (unsigned)p.type,
                        p.tag.U32[0], p.tag.U32[1], p.tag.U32[2], p.tag.U32[3]);
                }
            for (int i = 0; i < 2; ++i)
                put(2, "[gs-crash] held for P%d: %zu bytes, tag data left %u\n", i + 2, hold::g[i].buf.size(), hold::g[i].left);
            put(2, "[gs-crash] end of record\n");
            chain(sig, si, uc);
        }
    }

    void writeCSR(uint32_t csr)
    {
        if (hold::on && g_open && (csr & (1u << 9)))
        {   // GS reset: the GIF paths start over, so anything held is dropped (logged; never seen in the round 37 runs)
            for (int k = 0; k < 2; ++k)
                if (!hold::g[k].buf.empty())
                {
                    std::fprintf(stderr, "[gs-hold] CSR reset: %zu held bytes of P%d dropped\n", hold::g[k].buf.size(), k + 2);
                    ++hold::g[k].dropped;
                    hold::g[k].buf.clear(); hold::g[k].scan = 0; hold::g[k].left = 0; hold::g[k].tagEnd = hold::g[k].eopEnd = 0;
                }
        }
        if (piecelog::on && (csr & (1u << 9)) && (piecelog::g_open[0] || piecelog::g_open[1] || piecelog::g_open[2]))
        {
            ++piecelog::g_csrReset;
            if (piecelog::detail())
                std::fprintf(stderr, "[gs-piece] CSR RESET while a path is inside a packet (P1 %d P2 %d P3 %d)\n", piecelog::g_open[0], piecelog::g_open[1], piecelog::g_open[2]);
        }
        if (g_open)
            GSwriteCSR(csr);
    }


    void transfer(int path, const void *data, uint32_t qwc)
    {
        if (!g_open || qwc == 0)
            return;
        const u8 *mem = static_cast<const u8 *>(data);
        const int p = path == 1 ? 1 : path == 2 ? 2 : 3;
        if (crashrec::on)
        {
            crashrec::install(); // first call on the GS worker
            crashrec::note(crashrec::g_in, crashrec::g_inPos, 1, p, mem, qwc, &g_gs_renderer->m_path[p - 1]);
        }
        if (hold::on && p != 1)
        {
            holdTransfer(p, mem, qwc);
            return;
        }
        if (hold::on)
            releaseAll(0);
        doTransfer(p, mem, qwc);
    }

    void readLocalMemory(void *dst, uint32_t qwc)
    {
        releaseAll(2);
        if (g_open)
            GSInitAndReadFIFO(static_cast<u8 *>(dst), qwc);
    }

    void readLocalMemoryUnsync(void *dst, uint32_t qwc, uint64_t bitbltbuf, uint64_t trxpos, uint64_t trxreg)
    {
        releaseAll(2);
        if (g_open)
            GSReadLocalMemoryUnsync(static_cast<u8 *>(dst), qwc, bitbltbuf, trxpos, trxreg);
    }

    void flush()
    {
        releaseAll(2);
        if (g_open && g_gs_renderer)
            g_gs_renderer->Flush(GSState::UNKNOWN);
    }

    bool readFrameAsync(uint32_t &width, uint32_t &height, std::vector<uint32_t> &pixels)
    {
        if (!g_open || !g_gs_device)
            return false;
        gs_options::applyPendingLive(); // Beta 2 quick menu: graphics changes, on this (the renderer's) thread
        // 1. Start copying this frame (same steps as PCSX2's screenshot: stretch into a colour target, then download).
        if (GSTexture *const current = gs_options::sharpenForDownload(g_gs_device->GetCurrent()))
        {
            const u32 w = static_cast<u32>(current->GetWidth()), h = static_cast<u32>(current->GetHeight());
            if (!g_asyncRt || g_asyncRtW != w || g_asyncRtH != h)
            {
                if (g_asyncRt)
                    g_gs_device->Recycle(g_asyncRt);
                g_asyncRt = g_gs_device->CreateRenderTarget(w, h, GSTexture::Format::Color, false);
                g_asyncRtW = w;
                g_asyncRtH = h;
            }
            AsyncFrame &f = g_async[g_asyncNext];
            if (g_asyncRt && (!f.dl || f.w != w || f.h != h))
            {
                f.dl = g_gs_device->CreateDownloadTexture(w, h, GSTexture::Format::Color);
                f.w = w;
                f.h = h;
            }
            if (g_asyncRt && f.dl)
            {
                const GSVector4i rc(0, 0, w, h);
                g_gs_device->StretchRect(current, GSVector4(0.0f, 0.0f, 1.0f, 1.0f), g_asyncRt, GSVector4(rc),
                    ShaderConvert::TRANSPARENCY_FILTER, Nearest);
                f.dl->CopyFromTexture(rc, g_asyncRt, rc, 0);
                f.pending = true;
            }
        }
        // 2. Hand back the previous one (its copy has had a whole vblank to finish).
        AsyncFrame &prev = g_async[g_asyncNext ^ 1];
        g_asyncNext ^= 1;
        if (!prev.pending || !prev.dl)
            return false;
        prev.pending = false;
        const GSVector4i rc(0, 0, prev.w, prev.h);
        prev.dl->Flush();
        if (!prev.dl->Map(rc))
            return false;
        pixels.resize(static_cast<size_t>(prev.w) * prev.h);
        StringUtil::StrideMemCpy(pixels.data(), prev.w * sizeof(u32), prev.dl->GetMapPointer(), prev.dl->GetMapPitch(),
            prev.w * sizeof(u32), prev.h);
        prev.dl->Unmap();
        width = prev.w;
        height = prev.h;
        return true;
    }

    void vsync(uint32_t field, bool registersWritten)
    {
        if (piecelog::on)
            piecelog::summary();
        releaseAll(1);
        if (hold::on && g_open)
            holdSummary();
        if (g_open)
        {
            GSvsync(field, registersWritten);
            shaderstats::maybeReport();
            texstats::update(false);
        }
    }

    bool readFrame(uint32_t &width, uint32_t &height, std::vector<uint32_t> &pixels)
    {
        if (!g_open)
            return false;
        u32 w = 0, h = 0;
        if (!GSSaveSnapshotToMemory(0, 0, false, true, &w, &h, &pixels))
            return false;
        width = w;
        height = h;
        return true;
    }
}

// Test hook for gs_splittest (round 37; not in the header, the test declares it): PATH2 path state, PRIM and the
// primitive/draw counters after a flush, FOGCOL/TEXA/DIMX (written by the A+D cases), so a packet sent in pieces can be compared with the same packet sent whole.
namespace pcsx2gs
{
    void debugState(uint64_t out[9])
    {
        flush();
        const GIFPath &p = g_gs_renderer->m_path[1];
        out[0] = p.nloop; out[1] = p.reg; out[2] = g_gs_renderer->m_env.PRIM.U64;
        out[3] = (uint64_t)g_perfmon.GetCounter(GSPerfMon::Prim); out[4] = (uint64_t)g_perfmon.GetCounter(GSPerfMon::Draw);
        out[5] = hold::g[0].buf.size();
        out[6] = g_gs_renderer->m_env.FOGCOL.U64; out[7] = g_gs_renderer->m_env.TEXA.U64; out[8] = g_gs_renderer->m_env.DIMX.U64;
    }
}

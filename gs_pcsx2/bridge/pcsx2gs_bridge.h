// Budokai 3 recomp: small C++ interface to PCSX2's GS (OpenGL hardware renderer, off-screen EGL context).
// Kept free of PCSX2 headers so the PS2Recomp runtime can include it.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace pcsx2gs
{
    struct Options
    {
        std::string resourcesDir; // folder holding shaders/opengl/*.glsl (PCSX2's bin/resources)
        std::string cacheDir;     // shader cache; empty disables it
        int upscale = 1;          // internal resolution multiplier (1 = native)
        bool software = false;    // PCSX2's software renderer (reference; still presents through OpenGL)
    };

    bool open(const Options &options);
    void close();
    bool isOpen();

    // The 8 KB GS privileged register block (PS2 address 0x12000000 + offset): PMODE 0x0000, SMODE2 0x0020,
    // DISPFB1 0x0070, DISPLAY1 0x0080, DISPFB2 0x0090, DISPLAY2 0x00A0, BGCOLOR 0x00E0, CSR 0x1000, IMR 0x1010.
    uint8_t *privRegs();
    void writeCSR(uint32_t csr);

    // GIF data in quadwords. path: 1 = PATH1 (VU1 XGKICK), 2 = PATH2 (VIF1 DIRECT), 3 = PATH3 (GIF DMA).
    void transfer(int path, const void *data, uint32_t qwc);
    // Local memory -> host (BITBLTBUF/TRXPOS/TRXREG already written through transfer()). PCSX2's FIFO read: it first
    // flushes pending draws and copies GPU-rendered data back into GS memory, so the result is current.
    void readLocalMemory(void *dst, uint32_t qwc);
    // Reads GS memory without touching the transfer state. Does NOT pull GPU-rendered data back first, so areas the
    // GPU drew into may be stale; use readLocalMemory for real downloads.
    void readLocalMemoryUnsync(void *dst, uint32_t qwc, uint64_t bitbltbuf, uint64_t trxpos, uint64_t trxreg);
    // Sends pending draws to the GPU.
    void flush();

    void vsync(uint32_t field, bool registersWritten);

    // Texture packs (Beta 3): how many of a pack's textures the game has used. GS thread: kept up to date by vsync(), which
    // also logs a "[textures]" line every 60 s while a pack is installed. Any thread: reading them, and the line at exit.
    struct TextureCounts
    {
        uint32_t loaded = 0;      // replacements read from the pack and in use
        uint32_t matched = 0;     // different game textures the pack has a file for (more than loaded: still loading, or unreadable)
        uint32_t lookedUp = 0;    // different game textures looked up in the pack
        uint32_t packFiles = 0;   // files in the pack; 0 = no pack installed
    };
    TextureCounts textureCounts();
    void textureSummary(); // at exit; prints nothing without a pack

    // The displayed frame (after PCRTC merge) as RGBA8, at internal resolution.
    bool readFrame(uint32_t &width, uint32_t &height, std::vector<uint32_t> &pixels);
    // Same image, without waiting for the GPU: starts copying the current frame into one of two pixel buffers and
    // returns the frame started on the previous call (one vblank late). False until there is one.
    bool readFrameAsync(uint32_t &width, uint32_t &height, std::vector<uint32_t> &pixels);
}

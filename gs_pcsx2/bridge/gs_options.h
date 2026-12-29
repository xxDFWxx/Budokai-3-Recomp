// Beta 2 prep: the player's graphics and colour options, handed to PCSX2's renderer.
//
// Reads the environment variables that player_settings::apply() sets from settings.txt (or a launch option) and fills
// the matching fields of PCSX2's Pcsx2Config::GSOptions. Field names checked against PCSX2 at our pinned commit
// d6579d876b7f88ef1065ea0bdf91668cf36b827b (pcsx2/Config.h).
//
// Integration (gs_pcsx2/bridge/pcsx2gs_bridge.cpp):
//   1. open(): after "Pcsx2Config::GSOptions config; // PCSX2 defaults" and the upscale block, call
//      gs_options::applyFromEnv(config);  (before EmuConfig.GS = config and GSopen).
//   2. readFrameAsync(): sharpening. PCSX2 applies CAS in GSRenderer::VSync's present step, which our bridge never runs
//      (it downloads GetCurrent() instead), so without this hook "sharpen = on" would silently do nothing. See
//      gs_options::sharpenForDownload().
//   FXAA and the colour controls (shade boost) need no hook: PCSX2 applies them inside GSRenderer::Merge, i.e. to
//   GetCurrent(), which is what the bridge downloads. Anisotropic filtering applies to texture sampling.
#pragma once

#include <string>

// The two PCSX2-facing calls (applyFromEnv, sharpenForDownload) are declared in gs_options_pcsx2.h.

namespace gs_options
{
    // Plain values, testable without PCSX2.
    struct Values
    {
        bool fxaa = false;
        bool sharpen = false;
        int sharpenStrength = 50; // 0..100 -> CAS_Sharpness (PCSX2 uses it as strength * 0.01)
        int anisotropy = 0;       // 0 (off), 2, 4, 8, 16 -> MaxAnisotropy
        int brightness = 50, contrast = 50, saturation = 50, gamma = 50; // ShadeBoost_* (50 = unchanged)
        bool shadeBoost() const { return brightness != 50 || contrast != 50 || saturation != 50 || gamma != 50; }
    };

    // Reads PS2X_FXAA, PS2X_SHARPEN, PS2X_SHARPEN_STRENGTH, PS2X_ANISOTROPIC, PS2X_BRIGHTNESS, PS2X_CONTRAST,
    // PS2X_SATURATION, PS2X_GAMMA. Anything missing or invalid keeps the default (the original look).
    template <typename GetEnv>
    Values read(GetEnv getenvFn);

    // One line for the log, e.g. "fxaa off, sharpen on (60), anisotropic 8x, colour 50/55/60/50".
    std::string describe(const Values &v);
}

#include "gs_options_read.inl"

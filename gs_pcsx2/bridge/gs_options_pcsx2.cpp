// Beta 2 prep: the PCSX2-facing part of gs_options. Builds inside gs_pcsx2 (needs PCSX2's headers at the pinned commit).
// Not compiled on its own; meant to be added to gs_pcsx2's library sources, or pasted into pcsx2gs_bridge.cpp.
#include "gs_options_pcsx2.h"

#include "GS/GS.h"                             // GSConfig
#include "GS/Renderers/Common/GSDevice.h"      // g_gs_device, GSDevice::CAS, Features().cas_sharpening

#include <cstdio>
#include <cstdlib>
#include <string>
#include <filesystem>
#include <cstring>
#include <mutex>

namespace gs_options
{
    namespace
    {
        std::mutex g_liveMutex;
        Values g_live;       // what the player has now (starts as settings.txt)
        bool g_livePending = false;
    }

    // Beta 3 prep: texture packs (PCSX2's texture replacement). A pack is a folder of PNG/DDS files named by texture
    // hash, as PCSX2 makes them: <textures>/SLUS-20998/replacements/... (PCSX2's layout). Zip packs aren't supported in
    // this build (no libzip; see shim/include/zip.h).
    //   PS2X_TEXTURE_PACKS = on (default) | off      load packs if the folder has any
    //   PS2X_TEXTURE_DUMP  = off (default) | on      save the game's textures for pack makers (slow, lots of files)
    //   PS2X_TEXTURES_DIR  = folder                   default ~/.local/share/budokai3-recomp/textures
    static void applyTexturePacks(Pcsx2Config::GSOptions &config)
    {
        auto isOn = [](const char *name, bool def) {
            const char *v = std::getenv(name);
            if (!v || !*v)
                return def;
            return std::strcmp(v, "on") == 0 || std::strcmp(v, "1") == 0;
        };
        std::string dir;
        if (const char *d = std::getenv("PS2X_TEXTURES_DIR"); d && *d)
            dir = d;
        else if (const char *x = std::getenv("XDG_DATA_HOME"); x && *x)
            dir = std::string(x) + "/budokai3-recomp/textures";
        else if (const char *h = std::getenv("HOME"); h && *h)
            dir = std::string(h) + "/.local/share/budokai3-recomp/textures";
        EmuFolders::Textures = dir;
        config.LoadTextureReplacements = isOn("PS2X_TEXTURE_PACKS", true) && !dir.empty();
        config.LoadTextureReplacementsAsync = true;  // load in the background: no stutter, a texture may pop in late
        config.PrecacheTextureReplacements = false;  // don't load a whole pack into memory up front (the Deck has 16 GB shared)
        config.DumpReplaceableTextures = isOn("PS2X_TEXTURE_DUMP", false) && !dir.empty();
        config.DumpReplaceableMipmaps = false;
        config.DumpTexturesWithFMVActive = false;
        if (config.LoadTextureReplacements)
        {
            std::error_code ec;
            if (std::filesystem::exists(dir + "/SLUS-20998.zip", ec) && !std::filesystem::is_directory(dir + "/SLUS-20998", ec))
                std::fprintf(stderr, "[pcsx2gs] texture packs: found SLUS-20998.zip, but zip packs aren't supported in this "
                                     "build. Unzip it so the files are in %s/SLUS-20998/replacements/\n", dir.c_str());
        }
        std::fprintf(stderr, "[pcsx2gs] texture packs: %s, dumping: %s, folder %s\n",
                     config.LoadTextureReplacements ? "on" : "off", config.DumpReplaceableTextures ? "on" : "off",
                     dir.empty() ? "(none: no HOME)" : (dir + "/SLUS-20998").c_str());
    }


    // Call in open(), after the upscale block and before EmuConfig.GS = config / GSopen().
    void applyFromEnv(Pcsx2Config::GSOptions &config)
    {
        const Values v = read([](const char *n) { return std::getenv(n); });
        {
            std::lock_guard<std::mutex> lock(g_liveMutex);
            g_live = v;
        }
        config.FXAA = v.fxaa;
        config.CASMode = v.sharpen ? GSCASMode::SharpenOnly : GSCASMode::Disabled; // never SharpenAndResize: costs speed
        config.CAS_Sharpness = static_cast<u8>(v.sharpenStrength);
        config.ShadeBoost = v.shadeBoost();
        config.ShadeBoost_Brightness = static_cast<u8>(v.brightness);
        config.ShadeBoost_Contrast = static_cast<u8>(v.contrast);
        config.ShadeBoost_Saturation = static_cast<u8>(v.saturation);
        config.ShadeBoost_Gamma = static_cast<u8>(v.gamma);
        std::fprintf(stderr, "[pcsx2gs] player graphics: %s\n", describe(v).c_str());
        applyTexturePacks(config);
    }

    // Call in readFrameAsync() on the texture about to be downloaded, i.e. replace
    //     if (GSTexture *const current = g_gs_device->GetCurrent())
    // with
    //     if (GSTexture *current = gs_options::sharpenForDownload(g_gs_device->GetCurrent()))
    // and leave the rest as it is (it reads the size from current, which may now be PCSX2's CAS target).
    // SharpenOnly keeps the same size, so the window and the read-back sizes don't change.
    GSTexture *sharpenForDownload(GSTexture *current)
    {
        if (!current || GSConfig.CASMode == GSCASMode::Disabled)
            return current;
        static bool s_warned = false;
        if (!g_gs_device->Features().cas_sharpening)
        {
            if (!s_warned)
                std::fprintf(stderr, "[pcsx2gs] sharpen is on, but this graphics driver can't do it (CAS needs compute shaders): off\n");
            s_warned = true;
            return current;
        }
        GSVector4i srcRect(0, 0, current->GetWidth(), current->GetHeight());
        GSVector4 srcUv(0.0f, 0.0f, 1.0f, 1.0f);
        const GSVector4 drawRect(srcRect);
        GSTexture *tex = current;
        g_gs_device->CAS(tex, srcRect, srcUv, drawRect, true); // leaves tex unchanged if it fails
        return tex;
    }

    void liveSet(const char *key, const char *value)
    {
        if (!key || !value)
            return;
        const int n = std::atoi(value);
        const bool on = std::strcmp(value, "on") == 0;
        std::lock_guard<std::mutex> lock(g_liveMutex);
        if (std::strcmp(key, "fxaa") == 0) g_live.fxaa = on;
        else if (std::strcmp(key, "sharpen") == 0) g_live.sharpen = on;
        else if (std::strcmp(key, "sharpen_strength") == 0) g_live.sharpenStrength = n;
        else if (std::strcmp(key, "brightness") == 0) g_live.brightness = n;
        else if (std::strcmp(key, "contrast") == 0) g_live.contrast = n;
        else if (std::strcmp(key, "saturation") == 0) g_live.saturation = n;
        else if (std::strcmp(key, "gamma") == 0) g_live.gamma = n;
        else return;
        g_livePending = true;
    }

    void applyPendingLive()
    {
        Values v;
        {
            std::lock_guard<std::mutex> lock(g_liveMutex);
            if (!g_livePending)
                return;
            g_livePending = false;
            v = g_live;
        }
        GSConfig.FXAA = v.fxaa;
        GSConfig.CASMode = v.sharpen ? GSCASMode::SharpenOnly : GSCASMode::Disabled;
        GSConfig.CAS_Sharpness = static_cast<u8>(v.sharpenStrength);
        GSConfig.ShadeBoost = v.shadeBoost();
        GSConfig.ShadeBoost_Brightness = static_cast<u8>(v.brightness);
        GSConfig.ShadeBoost_Contrast = static_cast<u8>(v.contrast);
        GSConfig.ShadeBoost_Saturation = static_cast<u8>(v.saturation);
        GSConfig.ShadeBoost_Gamma = static_cast<u8>(v.gamma);
        std::fprintf(stderr, "[pcsx2gs] player graphics (quick menu): %s\n", describe(v).c_str());
    }
}

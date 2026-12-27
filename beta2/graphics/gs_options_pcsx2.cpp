// Beta 2 prep: the PCSX2-facing part of gs_options. Builds inside gs_pcsx2 (needs PCSX2's headers at the pinned commit).
// Not compiled on its own; meant to be added to gs_pcsx2's library sources, or pasted into pcsx2gs_bridge.cpp.
#include "gs_options_pcsx2.h"

#include "GS/GS.h"                             // GSConfig
#include "GS/Renderers/Common/GSDevice.h"      // g_gs_device, GSDevice::CAS, Features().cas_sharpening

#include <cstdio>
#include <cstdlib>

namespace gs_options
{
    // Call in open(), after the upscale block and before EmuConfig.GS = config / GSopen().
    void applyFromEnv(Pcsx2Config::GSOptions &config)
    {
        const Values v = read([](const char *n) { return std::getenv(n); });
        config.FXAA = v.fxaa;
        config.CASMode = v.sharpen ? GSCASMode::SharpenOnly : GSCASMode::Disabled; // never SharpenAndResize: costs speed
        config.CAS_Sharpness = static_cast<u8>(v.sharpenStrength);
        config.MaxAnisotropy = static_cast<u8>(v.anisotropy);
        config.ShadeBoost = v.shadeBoost();
        config.ShadeBoost_Brightness = static_cast<u8>(v.brightness);
        config.ShadeBoost_Contrast = static_cast<u8>(v.contrast);
        config.ShadeBoost_Saturation = static_cast<u8>(v.saturation);
        config.ShadeBoost_Gamma = static_cast<u8>(v.gamma);
        std::fprintf(stderr, "[pcsx2gs] player graphics: %s\n", describe(v).c_str());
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
}

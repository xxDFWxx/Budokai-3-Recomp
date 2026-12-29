// Beta 2 prep: the PCSX2-facing calls of gs_options (see gs_options.h for where each goes in pcsx2gs_bridge.cpp).
// Include only inside gs_pcsx2, where PCSX2's headers are on the include path.
#pragma once

#include "gs_options.h"

#include "Config.h" // pcsx2/Config.h

class GSTexture;

namespace gs_options
{
    void applyFromEnv(Pcsx2Config::GSOptions &config);
    GSTexture *sharpenForDownload(GSTexture *current);
}

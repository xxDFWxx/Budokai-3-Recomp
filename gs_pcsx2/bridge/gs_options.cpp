// Beta 2 prep: describe() for gs_options.h. The PCSX2-facing part is in gs_options_pcsx2.cpp, so this file and the tests
// build without PCSX2.
#include "gs_options.h"

namespace gs_options
{
    std::string describe(const Values &v)
    {
        std::string s = std::string("fxaa ") + (v.fxaa ? "on" : "off");
        s += std::string(", sharpen ") + (v.sharpen ? "on (" + std::to_string(v.sharpenStrength) + ")" : "off");
        s += ", anisotropic " + (v.anisotropy ? std::to_string(v.anisotropy) + "x" : std::string("off"));
        s += ", colour " + (v.shadeBoost() ? std::to_string(v.brightness) + "/" + std::to_string(v.contrast) + "/" +
                                                 std::to_string(v.saturation) + "/" + std::to_string(v.gamma) +
                                                 " (brightness/contrast/saturation/gamma)"
                                           : std::string("unchanged"));
        return s;
    }
}

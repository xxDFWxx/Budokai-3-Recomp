// Template part of gs_options.h.
#pragma once

#include <cstdlib>
#include <cstring>

namespace gs_options
{
    namespace detail
    {
        inline bool number(const char *s, int lo, int hi, int &out)
        {
            if (!s || !*s || std::strlen(s) > 3)
                return false;
            for (const char *p = s; *p; ++p)
                if (*p < '0' || *p > '9')
                    return false;
            const int n = std::atoi(s);
            if (n < lo || n > hi)
                return false;
            out = n;
            return true;
        }
    }

    template <typename GetEnv>
    Values read(GetEnv getenvFn)
    {
        Values v;
        auto onOff = [&](const char *name, bool &field) {
            const char *s = getenvFn(name);
            if (s && std::strcmp(s, "on") == 0)
                field = true;
            else if (s && std::strcmp(s, "off") == 0)
                field = false;
        };
        onOff("PS2X_FXAA", v.fxaa);
        onOff("PS2X_SHARPEN", v.sharpen);
        detail::number(getenvFn("PS2X_SHARPEN_STRENGTH"), 0, 100, v.sharpenStrength);
        detail::number(getenvFn("PS2X_BRIGHTNESS"), 0, 100, v.brightness);
        detail::number(getenvFn("PS2X_CONTRAST"), 0, 100, v.contrast);
        detail::number(getenvFn("PS2X_SATURATION"), 0, 100, v.saturation);
        detail::number(getenvFn("PS2X_GAMMA"), 0, 100, v.gamma);
        return v;
    }
}

// Beta 2 prep tests: settings.txt reading and the graphics values. No PCSX2 needed.
//   c++ -std=c++17 -Wall -Wextra -O1 -o /tmp/tgs test_graphics_settings.cpp player_settings.cpp gs_options.cpp && /tmp/tgs
#include "gs_options.h"
#include "player_settings.h"

#include <cstdio>
#include <cstring>
#include <map>
#include <string>

static int g_fail = 0, g_pass = 0;
#define CHECK(cond)                                                                    \
    do                                                                                 \
    {                                                                                  \
        if (cond)                                                                      \
            ++g_pass;                                                                  \
        else                                                                           \
        {                                                                              \
            ++g_fail;                                                                  \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);       \
        }                                                                              \
    } while (0)

using Env = std::map<std::string, std::string>;
static auto envOf(const Env &e)
{
    return [&e](const char *n) -> const char * {
        auto it = e.find(n);
        return it == e.end() ? nullptr : it->second.c_str();
    };
}

static std::size_t idx(const char *name)
{
    const auto &k = player_settings::keys();
    for (std::size_t i = 0; i < k.size(); ++i)
        if (std::strcmp(k[i].name, name) == 0)
            return i;
    std::fprintf(stderr, "no key %s\n", name);
    return 0;
}

static std::string resolved(const std::string &text, const Env &env, const char *name, std::string *from = nullptr)
{
    auto p = player_settings::parse(text, "settings.txt");
    auto r = player_settings::resolve(p, envOf(env), nullptr);
    if (from)
        *from = r[idx(name)].from;
    return r[idx(name)].value;
}

int main()
{
    using namespace player_settings;

    // Beta 1 keys unchanged.
    CHECK(resolved("", {}, "widescreen") == "4:3");
    CHECK(resolved("widescreen = 16:10\n", {}, "widescreen") == "16:10");
    CHECK(resolved("Widescreen=16:9", {}, "widescreen") == "16:9"); // key case-insensitive, no trailing newline
    CHECK(resolved("upscale = 2 # comment\n", {}, "upscale") == "2");
    CHECK(resolved("upscale = 4\n", {}, "upscale") == "1");
    CHECK(resolved("widescreen = 16:10\n", {{"PS2X_WIDESCREEN", "16:9"}}, "widescreen") == "16:9"); // launch option wins

    // New keys: defaults are the original look.
    CHECK(resolved("", {}, "fxaa") == "off");
    CHECK(resolved("", {}, "sharpen") == "off");
    CHECK(resolved("", {}, "sharpen_strength") == "50");
    CHECK(resolved("", {}, "brightness") == "50");
    CHECK(resolved("", {}, "gamma") == "50");
    CHECK(resolved("", {}, "volume") == "100");

    // Ranges.
    CHECK(resolved("volume = 0\n", {}, "volume") == "0");
    CHECK(resolved("volume = 100\n", {}, "volume") == "100");
    CHECK(resolved("volume = 101\n", {}, "volume") == "100");
    CHECK(resolved("volume = -5\n", {}, "volume") == "100");
    CHECK(resolved("volume = 50%\n", {}, "volume") == "100");
    CHECK(resolved("volume = \n", {}, "volume") == "100");
    CHECK(resolved("brightness = 0075\n", {}, "brightness") == "50"); // more than 3 digits: invalid
    CHECK(resolved("brightness = 075\n", {}, "brightness") == "075");  // accepted as 75 by readers
    CHECK(resolved("contrast=60\r\n", {}, "contrast") == "60");        // Windows line ending

    // Choices.
    CHECK(resolved("fxaa = on\n", {}, "fxaa") == "on");
    CHECK(resolved("fxaa = ON\n", {}, "fxaa") == "off"); // values are case-sensitive, as in Beta 1
    CHECK(resolved("anisotropic = 8\nfxaa = on\n", {}, "fxaa") == "on"); // a key that no longer exists is skipped

    // Sound timing.
    CHECK(resolved("", {}, "sound_timing") == "steady");
    CHECK(resolved("sound_timing = low_delay\n", {}, "sound_timing") == "low_delay");
    CHECK(resolved("sound_timing = fast\n", {}, "sound_timing") == "steady");
    CHECK(resolved("sound_timing = low_delay\n", {{"PS2X_AUDIO_SYNC", "classic"}}, "sound_timing") == "classic"); // launch option wins
    CHECK(resolved("", {}, "rumble") == "on" && resolved("", {}, "rumble_strength") == "100");
    CHECK(resolved("rumble = off\nrumble_strength = 40\n", {}, "rumble") == "off");
    CHECK(resolved("rumble = off\nrumble_strength = 40\n", {}, "rumble_strength") == "40");
    CHECK(resolved("rumble = yes\nrumble_strength = 140\n", {}, "rumble_strength") == "100");
    CHECK(resolved("rumble = yes\n", {}, "rumble") == "on");
    CHECK(resolved("", {{"PS2X_AUDIO_SYNC", "smooth150"}}, "sound_timing") == "smooth150");

    // Invalid line after a valid one keeps the valid one (Beta 1 behaviour); last valid line wins.
    CHECK(resolved("volume = 40\nvolume = loud\n", {}, "volume") == "40");
    CHECK(resolved("volume = 40\nvolume = 70\n", {}, "volume") == "70");

    // Messages.
    {
        auto p = parse("colour = red\nfxaa = maybe\n", "s.txt");
        CHECK(p.messages.size() == 2);
        CHECK(p.messages[0].find("unknown setting \"colour\"") != std::string::npos);
        CHECK(p.messages[1].find("line 2: fxaa = \"maybe\" is not off or on") != std::string::npos);
        auto q = parse("gamma = 200\n", "s.txt");
        CHECK(q.messages.size() == 1 && q.messages[0].find("a number from 0 to 100") != std::string::npos);
    }

    // Invalid launch option: ignored, falls back to the file, then the default; with a message.
    {
        std::string from;
        CHECK(resolved("volume = 30\n", {{"PS2X_VOLUME", "999"}}, "volume", &from) == "30" && from == "settings file");
        CHECK(resolved("", {{"PS2X_VOLUME", "999"}}, "volume", &from) == "100" && from == "default");
        std::vector<std::string> msgs;
        auto p = parse("", "s.txt");
        resolve(p, envOf({{"PS2X_FXAA", "yes"}}), &msgs);
        CHECK(msgs.size() == 1 && msgs[0].find("PS2X_FXAA=yes is not one of the choices") != std::string::npos);
        CHECK(resolved("", {{"PS2X_FXAA", ""}}, "fxaa", &from) == "off" && from == "default"); // empty = unset
    }

    // gs_options::read
    {
        auto v = gs_options::read(envOf({}));
        CHECK(!v.fxaa && !v.sharpen && v.sharpenStrength == 50 && !v.shadeBoost());
        auto w = gs_options::read(envOf({{"PS2X_FXAA", "on"}, {"PS2X_SHARPEN", "on"}, {"PS2X_SHARPEN_STRENGTH", "70"},
                                         {"PS2X_SATURATION", "60"}}));
        CHECK(w.fxaa && w.sharpen && w.sharpenStrength == 70);
        CHECK(w.shadeBoost() && w.saturation == 60 && w.brightness == 50);
        auto bad = gs_options::read(envOf({{"PS2X_GAMMA", "150"}, {"PS2X_FXAA", "1"}}));
        CHECK(bad.gamma == 50 && !bad.fxaa);
        auto zero = gs_options::read(envOf({{"PS2X_BRIGHTNESS", "50"}, {"PS2X_CONTRAST", "50"}}));
        CHECK(!zero.shadeBoost()); // all at 50: shade boost stays off (no extra pass)
        auto lead = gs_options::read(envOf({{"PS2X_BRIGHTNESS", "075"}}));
        CHECK(lead.brightness == 75);
        CHECK(gs_options::describe(w) == "fxaa on, sharpen on (70), colour 50/50/60/50 (brightness/contrast/saturation/gamma)");
        CHECK(gs_options::describe(v) == "fxaa off, sharpen off, colour unchanged");
    }

    // Every key's default is valid, and every env name is unique.
    {
        const auto &k = keys();
        for (std::size_t i = 0; i < k.size(); ++i)
        {
            CHECK(valid(k[i], k[i].def));
            for (std::size_t j = i + 1; j < k.size(); ++j)
                CHECK(std::strcmp(k[i].env, k[j].env) != 0 && std::strcmp(k[i].name, k[j].name) != 0);
        }
    }

    std::printf("%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}

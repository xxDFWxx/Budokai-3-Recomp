// Beta 2 prep: the player settings file. See player_settings.h.
#include "player_settings.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <unistd.h>

namespace player_settings
{
    const std::vector<Key> &keys()
    {
        // Beta 1 keys first, unchanged. Graphics names match PCSX2's Pcsx2Config::GSOptions at our pinned commit
        // (d6579d87): FXAA, CASMode/CAS_Sharpness, ShadeBoost_* (u8, default 50 each). See gs_options.cpp.
        static const std::vector<Key> k = {
            {"widescreen", "PS2X_WIDESCREEN", "4:3", Kind::Choice, {"4:3", "16:10", "16:9", "auto"}},
            {"upscale", "PS2X_GS_UPSCALE", "1", Kind::Choice, {"1", "2", "3"}},
            {"fxaa", "PS2X_FXAA", "off", Kind::Choice, {"off", "on"}},
            {"sharpen", "PS2X_SHARPEN", "off", Kind::Choice, {"off", "on"}},
            {"sharpen_strength", "PS2X_SHARPEN_STRENGTH", "50", Kind::Range, {}, 0, 100},
            {"brightness", "PS2X_BRIGHTNESS", "50", Kind::Range, {}, 0, 100},
            {"contrast", "PS2X_CONTRAST", "50", Kind::Range, {}, 0, 100},
            {"saturation", "PS2X_SATURATION", "50", Kind::Range, {}, 0, 100},
            {"gamma", "PS2X_GAMMA", "50", Kind::Range, {}, 0, 100},
            {"volume", "PS2X_VOLUME", "100", Kind::Range, {}, 0, 100},
            {"sound_timing", "PS2X_AUDIO_SYNC", "steady", Kind::Choice, {"steady", "low_delay", "smooth200", "smooth150", "classic"}},
            {"rumble", "PS2X_RUMBLE", "on", Kind::Choice, {"on", "off"}},
            {"rumble_strength", "PS2X_RUMBLE_STRENGTH", "100", Kind::Range, {}, 0, 100},
        };
        return k;
    }

    bool valid(const Key &key, const std::string &value)
    {
        if (key.kind == Kind::Choice)
        {
            for (const char *c : key.choices)
                if (value == c)
                    return true;
            return false;
        }
        if (value.empty() || value.size() > 3)
            return false;
        for (char c : value)
            if (c < '0' || c > '9')
                return false;
        const int n = std::atoi(value.c_str());
        return n >= key.min && n <= key.max;
    }

    namespace
    {
        std::string trim(const std::string &t)
        {
            const std::size_t a = t.find_first_not_of(" \t\r\n");
            const std::size_t b = t.find_last_not_of(" \t\r\n");
            return a == std::string::npos ? std::string() : t.substr(a, b - a + 1);
        }

        std::string describe(const Key &k)
        {
            if (k.kind == Kind::Range)
                return "a number from " + std::to_string(k.min) + " to " + std::to_string(k.max);
            std::string s;
            for (std::size_t i = 0; i < k.choices.size(); ++i)
                s += std::string(i ? (i + 1 == k.choices.size() ? " or " : ", ") : "") + k.choices[i];
            return s;
        }
    }

    Parsed parse(const std::string &text, const std::string &path)
    {
        const std::vector<Key> &k = keys();
        Parsed p;
        p.fileValue.assign(k.size(), std::string());
        std::size_t pos = 0;
        int lineNo = 0;
        while (pos <= text.size())
        {
            std::size_t nl = text.find('\n', pos);
            if (nl == std::string::npos)
                nl = text.size();
            std::string s = text.substr(pos, nl - pos);
            pos = nl + 1;
            ++lineNo;
            if (const std::size_t hash = s.find('#'); hash != std::string::npos)
                s.resize(hash);
            s = trim(s);
            if (s.empty())
            {
                if (nl == text.size())
                    break;
                continue;
            }
            const std::size_t eq = s.find('=');
            std::string key = eq == std::string::npos ? s : trim(s.substr(0, eq));
            const std::string value = eq == std::string::npos ? std::string() : trim(s.substr(eq + 1));
            for (char &c : key)
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            bool known = false;
            for (std::size_t i = 0; i < k.size(); ++i)
            {
                if (key != k[i].name)
                    continue;
                known = true;
                if (valid(k[i], value))
                    p.fileValue[i] = value;
                else
                {
                    // As in Beta 1: an invalid line leaves any earlier valid line for the same key in place.
                    p.messages.push_back("[settings] " + path + " line " + std::to_string(lineNo) + ": " + k[i].name + " = \"" +
                                         value + "\" is not " + describe(k[i]) + "; using the default");
                }
            }
            if (!known)
                p.messages.push_back("[settings] " + path + " line " + std::to_string(lineNo) + ": unknown setting \"" + key +
                                     "\" (ignored)");
            if (nl == text.size())
                break;
        }
        return p;
    }

    void apply()
    {
        static bool s_done = false;
        if (s_done)
            return;
        s_done = true;

        std::string path;
        if (const char *e = std::getenv("PS2X_SETTINGS"); e && *e)
            path = e;
        else
        {
            char exe[4096];
            const ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
            std::string dir = ".";
            if (n > 0)
            {
                exe[n] = 0;
                dir = exe;
                const std::size_t slash = dir.rfind('/');
                dir = slash == std::string::npos ? std::string(".") : dir.substr(0, slash);
            }
            path = dir + "/settings.txt";
        }

        std::string text;
        bool read = false;
        if (path != "none")
            if (FILE *f = std::fopen(path.c_str(), "r"))
            {
                char buf[4096];
                std::size_t n;
                while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0)
                    text.append(buf, n);
                std::fclose(f);
                read = true;
            }

        Parsed parsed = parse(text, path);
        std::vector<std::string> messages = parsed.messages;
        const std::vector<Resolved> r = resolve(parsed, [](const char *n) { return std::getenv(n); }, &messages);
        for (const std::string &m : messages)
            std::fprintf(stderr, "%s\n", m.c_str());

        const std::vector<Key> &k = keys();
        std::string summary;
        for (std::size_t i = 0; i < k.size(); ++i)
        {
            // Hand the value on: file values only where no launch option is set (overwrite 0), replacements of an invalid
            // launch option always (overwrite 1). Defaults are not exported, matching Beta 1.
            if (r[i].from == "settings file")
                setenv(k[i].env, r[i].value.c_str(), 0);
            const char *env = std::getenv(k[i].env);
            if (env && *env && !valid(k[i], env))
                setenv(k[i].env, r[i].value.c_str(), 1);
            summary += std::string(i ? ", " : "") + k[i].name + " " + r[i].value + " (" + r[i].from + ")";
        }
        std::fprintf(stderr, "[settings] %s: %s; %s\n", path.c_str(),
                     path == "none" ? "settings file off (PS2X_SETTINGS=none)" : read ? "read" : "not found", summary.c_str());
    }
}

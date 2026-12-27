// Template part of player_settings.h (kept separate so tests can pass a fake environment).
#pragma once

namespace player_settings
{
    template <typename GetEnv>
    std::vector<Resolved> resolve(const Parsed &parsed, GetEnv getenvFn, std::vector<std::string> *messages)
    {
        const std::vector<Key> &k = keys();
        std::vector<Resolved> out(k.size());
        for (std::size_t i = 0; i < k.size(); ++i)
        {
            const std::string file = i < parsed.fileValue.size() ? parsed.fileValue[i] : std::string();
            const char *env = getenvFn(k[i].env);
            if (env && *env)
            {
                if (valid(k[i], env))
                {
                    out[i] = {env, std::string("launch option ") + k[i].env};
                    continue;
                }
                out[i] = file.empty() ? Resolved{k[i].def, "default"} : Resolved{file, "settings file"};
                if (messages)
                    messages->push_back(std::string("[settings] launch option ") + k[i].env + "=" + env +
                                        " is not one of the choices: ignored, using the " + out[i].from + " (" + out[i].value + ")");
                continue;
            }
            out[i] = file.empty() ? Resolved{k[i].def, "default"} : Resolved{file, "settings file"};
        }
        return out;
    }
}

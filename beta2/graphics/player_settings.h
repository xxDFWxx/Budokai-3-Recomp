// Beta 2 prep: the player settings file (settings.txt), table-driven.
//
// Replaces the two-key table inside ps2ApplySettingsFile() (patches/all-runtime-changes.diff, Kernel/EeScheduler.cpp side)
// with one that also covers the Beta 2 graphics, colour and volume options. Behaviour for the existing keys (widescreen,
// upscale) is unchanged: same names, choices, defaults, environment variables and precedence.
//
// Precedence, as in alpha/Beta 1: a launch option (environment variable, e.g. "PS2X_FXAA=on %command%") wins over the
// file; an invalid launch option is ignored with a message; a missing or invalid file value means the default.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace player_settings
{
    enum class Kind
    {
        Choice, // one of a fixed list of words
        Range   // a whole number from min to max
    };

    struct Key
    {
        const char *name;    // in settings.txt
        const char *env;     // environment variable the value is handed on in
        const char *def;     // default (also what an invalid value falls back to)
        Kind kind;
        std::vector<const char *> choices; // Kind::Choice
        int min = 0, max = 0;              // Kind::Range
    };

    // Every key the game program understands. Order is the order of the summary line.
    const std::vector<Key> &keys();

    // True when value is acceptable for key (choices are exact, case-sensitive; ranges are plain decimal digits).
    bool valid(const Key &key, const std::string &value);

    struct Parsed
    {
        std::vector<std::string> fileValue;  // one per keys() entry; empty = not set (or invalid) in the file
        std::vector<std::string> messages;   // "[settings] ..." lines for unknown keys and invalid values
    };

    // Reads settings.txt text ("key = value" lines, '#' starts a comment, key names case-insensitive).
    Parsed parse(const std::string &text, const std::string &pathForMessages);

    struct Resolved
    {
        std::string value; // what the game uses
        std::string from;  // "launch option PS2X_...", "settings file" or "default"
    };

    // Works out each key's value from the environment (getenvFn) and the file. Does not change the environment.
    template <typename GetEnv>
    std::vector<Resolved> resolve(const Parsed &parsed, GetEnv getenvFn, std::vector<std::string> *messages);

    // Whole flow for the game program: read the file (PS2X_SETTINGS=path or "none", default settings.txt next to the
    // program), resolve, set the environment variables that came from the file or replaced an invalid launch option,
    // and print one summary line to stderr. Runs once.
    void apply();
}

#include "player_settings_resolve.inl"

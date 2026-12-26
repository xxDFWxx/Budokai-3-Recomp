// Steam's list of non-Steam games (userdata/<account>/config/shortcuts.vdf, a small binary file). Used so that setting up never
// leaves two "Budokai 3 (Recomp)" entries: an entry from the alpha (or an older folder) is changed to start this launcher instead.
// Only the bytes of that entry's name, program, start folder and menu-entry path change; its id, launch options, artwork and every
// other game's entry stay exactly as they are.
#pragma once
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace b3 {
namespace fs = std::filesystem;

struct Shortcut {
    struct Field { size_t pos = 0, len = 0; std::string value; bool found = false; };  // where the text sits in the file
    Field name, exe, start_dir, desktop;
};
// Every entry of a shortcuts.vdf; nullopt if the file isn't laid out as expected (then nothing is ever written to it).
std::optional<std::vector<Shortcut>> parse_shortcuts(const std::string& data);
// The same file with one entry pointing at 'exe'. The new text is parsed again and compared before it's returned.
std::optional<std::string> retarget_shortcut(const std::string& data, size_t index, const std::string& name,
                                             const std::string& exe, const std::string& start_dir, const std::string& desktop);

struct ShortcutPlan {
    enum Kind { Add, AlreadyThere, Reuse } kind = Add;
    struct Change { fs::path file; size_t index; };
    std::vector<Change> changes;       // Reuse: one per Steam account that has an old entry
    std::string old_name, old_exe;     // Reuse: the first one, to show the player
};
// Looks for our name (upper/lower case doesn't matter: the alpha's was "Budokai 3 (recomp)") in every account's list. Read-only.
ShortcutPlan plan_shortcut(const fs::path& steam_dir, const std::string& name, const std::string& exe);
// Makes the changes (Steam must be closed), each file backed up beside itself first.
bool apply_shortcut_plan(const ShortcutPlan& plan, const std::string& name, const std::string& exe, const std::string& start_dir,
                         const std::string& desktop, std::string* err);
fs::path steam_dir();                  // ~/.local/share/Steam (B3_STEAM_DIR overrides, for tests)
}  // namespace b3

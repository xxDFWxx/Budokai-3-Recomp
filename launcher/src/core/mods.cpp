#include "mods.h"

#include <algorithm>
#include <fstream>
#include <sstream>

#include "util.h"

namespace b3 {
fs::path mods_dir() { return data_dir() / "mods"; }
fs::path textures_dir() { return data_dir() / "textures"; }
fs::path texture_pack_dir() { return textures_dir() / "SLUS-20998" / "replacements"; }

uint64_t count_files(const fs::path& dir, uint64_t stop_at) {
    uint64_t n = 0;
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(dir, fs::directory_options::skip_permission_denied, ec);
         !ec && it != fs::recursive_directory_iterator() && n < stop_at; it.increment(ec))
        if (it->is_regular_file(ec)) ++n;
    return n;
}

static void read_mod_txt(const fs::path& f, ModInfo* m) {
    std::ifstream in(f);
    std::string line;
    while (std::getline(in, line)) {
        if (auto h = line.find('#'); h != std::string::npos) line.resize(h);
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = lower(trim(line.substr(0, eq))), v = trim(line.substr(eq + 1));
        if (k == "name" && !v.empty()) m->name = v;
        else if (k == "author") m->author = v;
        else if (k == "version") m->version = v;
    }
}

std::vector<ModInfo> list_mods(const fs::path& dir) {
    std::vector<ModInfo> all;
    std::error_code ec;
    for (auto& e : fs::directory_iterator(dir, ec)) {
        if (!e.is_directory(ec)) continue;
        ModInfo m;
        m.folder = e.path().filename().string();
        if (m.folder.empty() || m.folder[0] == '.') continue;
        m.name = m.folder;
        read_mod_txt(e.path() / "mod.txt", &m);
        // Replacement files are below an archive folder; top-level files (mod.txt, readme) don't count. A "modes" folder
        // is reserved for a later version's game modes (ladders, challenges), so it isn't counted either.
        for (auto& sub : fs::directory_iterator(e.path(), ec))
            if (sub.is_directory(ec) && lower(sub.path().filename().string()) != "modes") m.files += count_files(sub.path());
        all.push_back(std::move(m));
    }
    std::sort(all.begin(), all.end(), [](const ModInfo& a, const ModInfo& b) { return lower(a.name) < lower(b.name); });

    std::vector<ModInfo> out;
    std::ifstream list(dir / "enabled.txt");
    std::string line;
    while (std::getline(list, line)) {
        if (auto h = line.find('#'); h != std::string::npos) line.resize(h);
        const std::string name = trim(line);
        auto it = std::find_if(all.begin(), all.end(), [&](const ModInfo& m) { return m.folder == name; });
        if (it == all.end()) continue;
        it->enabled = true;
        out.push_back(*it);
        all.erase(it);
    }
    out.insert(out.end(), all.begin(), all.end());
    return out;
}

std::string enabled_text(const std::vector<ModInfo>& mods) {
    std::string s =
        "# Mods that are on, one folder name per line. Later lines win when two mods change the same file.\n"
        "# Written by the launcher (Settings > Mods and texture packs); you can edit it too.\n";
    for (const auto& m : mods)
        if (m.enabled) s += m.folder + "\n";
    return s;
}

bool save_enabled(const fs::path& dir, const std::vector<ModInfo>& mods, std::string* err) {
    std::error_code ec;
    fs::create_directories(dir, ec);
    const fs::path tmp = dir / "enabled.txt.new";
    {
        std::ofstream out(tmp, std::ios::trunc);
        out << enabled_text(mods);
        if (!out) { if (err) *err = "Couldn't write " + tmp.string(); return false; }
    }
    fs::rename(tmp, dir / "enabled.txt", ec);
    if (ec) { if (err) *err = "Couldn't save " + (dir / "enabled.txt").string() + ": " + ec.message(); return false; }
    return true;
}
}  // namespace b3

#include "saves.h"

#include <algorithm>
#include <map>

#include "sha256.h"
#include "util.h"

namespace b3 {
fs::path card_dir(int slot) { return game_dir() / "disc" / ("mc" + std::to_string(slot)); }

static bool dir_has_files(const fs::path& d) {
    std::error_code ec;
    if (!fs::is_directory(d, ec)) return false;
    for (auto it = fs::recursive_directory_iterator(d, ec); it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (ec) return false;
        if (it->is_regular_file(ec)) return true;
    }
    return false;
}

bool cards_have_data() { return dir_has_files(card_dir(0)) || dir_has_files(card_dir(1)); }

static std::map<std::string, std::string> tree_hashes(const fs::path& root, bool* ok) {
    std::map<std::string, std::string> out;
    std::error_code ec;
    *ok = true;
    if (!fs::exists(root, ec)) return out;
    for (auto it = fs::recursive_directory_iterator(root, ec); it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (ec) { *ok = false; return out; }
        if (!it->is_regular_file(ec)) continue;
        auto h = sha256_file(it->path());
        if (!h) { *ok = false; return out; }
        out[fs::relative(it->path(), root, ec).string()] = *h;
    }
    return out;
}

bool same_tree(const fs::path& a, const fs::path& b) {
    bool oka = false, okb = false;
    auto ha = tree_hashes(a, &oka), hb = tree_hashes(b, &okb);
    return oka && okb && ha == hb;
}

static uint64_t tree_bytes(const fs::path& root) {
    uint64_t n = 0;
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(root, ec); it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (ec) break;
        if (it->is_regular_file(ec)) n += it->file_size(ec);
    }
    return n;
}

bool backup_saves(const std::string& reason, fs::path* out, std::string* err) {
    std::error_code ec;
    std::string name = now_stamp();
    if (!reason.empty()) name += "-" + reason;
    fs::path dst = backups_dir() / name;
    for (int i = 2; fs::exists(dst, ec); i++) dst = backups_dir() / (name + "-" + std::to_string(i));
    fs::create_directories(dst, ec);
    if (ec) { if (err) *err = "Couldn't make the backup folder: " + ec.message(); return false; }
    for (int slot : {0, 1}) {
        const fs::path src = card_dir(slot);
        if (!fs::exists(src, ec)) continue;
        const fs::path d = dst / ("mc" + std::to_string(slot));
        fs::copy(src, d, fs::copy_options::recursive, ec);
        if (ec) { if (err) *err = "Copying the saves failed: " + ec.message(); return false; }
        if (!same_tree(src, d)) { if (err) *err = "The save backup doesn't match the originals. Check the drive."; return false; }
    }
    if (out) *out = dst;
    return true;
}

std::vector<SaveBackup> list_backups() {
    std::vector<SaveBackup> out;
    std::error_code ec;
    for (auto& e : fs::directory_iterator(backups_dir(), ec)) {
        if (!e.is_directory(ec)) continue;
        SaveBackup b;
        b.path = e.path();
        const std::string n = e.path().filename().string();  // 2026-12-24_163012-before-update
        std::string label = n;
        if (n.size() >= 17 && n[10] == '_') {
            label = n.substr(0, 10) + " " + n.substr(11, 2) + ":" + n.substr(13, 2);
            if (n.size() > 18 && n[17] == '-') {
                std::string why = n.substr(18);
                std::replace(why.begin(), why.end(), '-', ' ');
                label += " (" + why + ")";
            }
        }
        b.label = label;
        b.bytes = tree_bytes(e.path());
        out.push_back(b);
    }
    std::sort(out.begin(), out.end(), [](const SaveBackup& a, const SaveBackup& b) {
        return a.path.filename().string() > b.path.filename().string();
    });
    return out;
}

bool restore_saves(const SaveBackup& b, std::string* err) {
    std::error_code ec;
    if (!is_inside(b.path, backups_dir())) { if (err) *err = "That backup isn't in the backups folder."; return false; }
    fs::path before;
    if (cards_have_data() && !backup_saves("before-restore", &before, err)) return false;
    for (int slot : {0, 1}) {
        const fs::path from = b.path / ("mc" + std::to_string(slot));
        if (!fs::exists(from, ec)) continue;
        const fs::path to = card_dir(slot);
        const fs::path tmp = to.parent_path() / (to.filename().string() + ".restoring");
        if (is_inside(tmp, game_dir())) fs::remove_all(tmp, ec);
        fs::copy(from, tmp, fs::copy_options::recursive, ec);
        if (ec || !same_tree(from, tmp)) { if (err) *err = "Copying the backup failed; your current saves were not changed."; return false; }
        // The current card was backed up and checked above, so it can be replaced.
        if (fs::exists(to, ec) && is_inside(to, game_dir())) fs::remove_all(to, ec);
        fs::rename(tmp, to, ec);
        if (ec) { if (err) *err = "Couldn't put the restored card in place: " + ec.message() + ". Your previous saves are in " + before.string(); return false; }
    }
    return true;
}
}  // namespace b3

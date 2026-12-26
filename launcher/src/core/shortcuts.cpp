#include "shortcuts.h"

#include <cstdlib>

#include "util.h"

namespace b3 {
namespace {
// Binary VDF: <type byte><key\0><value>; type 0 = a map (ends with byte 8), 1 = text (ends with \0), 2 = 4 bytes, 7 = 8 bytes.
struct Reader {
    const std::string& d;
    size_t p = 0;
    bool ok = true;
    int byte() { if (p >= d.size()) { ok = false; return -1; } return static_cast<unsigned char>(d[p++]); }
    std::string text(size_t* at = nullptr) {
        const size_t e = d.find('\0', p);
        if (e == std::string::npos) { ok = false; return ""; }
        if (at) *at = p;
        std::string s = d.substr(p, e - p);
        p = e + 1;
        return s;
    }
    void skip(size_t n) { if (d.size() - p < n) ok = false; else p += n; }
};

void read_map(Reader& r, Shortcut* s, int depth) {
    if (depth > 8) { r.ok = false; return; }
    while (r.ok) {
        const int type = r.byte();
        if (type == 8) return;
        const std::string key = lower(r.text());
        if (!r.ok) return;
        if (type == 0) read_map(r, nullptr, depth + 1);
        else if (type == 1) {
            size_t at = 0;
            const std::string v = r.text(&at);
            if (!s || !r.ok) continue;
            Shortcut::Field* f = key == "appname" ? &s->name : key == "exe" ? &s->exe : key == "startdir" ? &s->start_dir
                               : key == "shortcutpath" ? &s->desktop : nullptr;
            if (f) *f = {at, v.size(), v, true};
        } else if (type == 2) r.skip(4);
        else if (type == 7) r.skip(8);
        else r.ok = false;
    }
}

std::string unquoted(std::string s) {
    s = trim(s);
    if (s.size() >= 2 && s.front() == '"' && s.back() == '"') s = s.substr(1, s.size() - 2);
    return s;
}
}  // namespace

std::optional<std::vector<Shortcut>> parse_shortcuts(const std::string& data) {
    Reader r{data};
    if (r.byte() != 0 || lower(r.text()) != "shortcuts" || !r.ok) return std::nullopt;
    std::vector<Shortcut> out;
    for (;;) {
        const int type = r.byte();
        if (!r.ok) return std::nullopt;
        if (type == 8) break;
        if (type != 0) return std::nullopt;
        r.text();
        Shortcut s;
        read_map(r, &s, 0);
        if (!r.ok) return std::nullopt;
        out.push_back(s);
    }
    if (r.byte() != 8 || !r.ok || r.p != data.size()) return std::nullopt;
    return out;
}

std::optional<std::string> retarget_shortcut(const std::string& data, size_t index, const std::string& name,
                                             const std::string& exe, const std::string& start_dir, const std::string& desktop) {
    const auto before = parse_shortcuts(data);
    if (!before || index >= before->size()) return std::nullopt;
    const Shortcut& s = (*before)[index];
    if (!s.name.found || !s.exe.found || !s.start_dir.found) return std::nullopt;
    struct Edit { Shortcut::Field f; std::string v; };
    std::vector<Edit> edits = {{s.name, name}, {s.exe, "\"" + exe + "\""}, {s.start_dir, start_dir}};
    if (s.desktop.found) edits.push_back({s.desktop, desktop});
    std::string out = data;
    while (!edits.empty()) {  // from the end of the file to the start, so earlier positions stay right
        size_t last = 0;
        for (size_t i = 1; i < edits.size(); i++) if (edits[i].f.pos > edits[last].f.pos) last = i;
        if (edits[last].v.find('\0') != std::string::npos) return std::nullopt;
        out.replace(edits[last].f.pos, edits[last].f.len, edits[last].v);
        edits.erase(edits.begin() + static_cast<long>(last));
    }
    const auto after = parse_shortcuts(out);
    if (!after || after->size() != before->size()) return std::nullopt;
    for (size_t i = 0; i < after->size(); i++) {
        const Shortcut &a = (*after)[i], &b = (*before)[i];
        if (i == index ? (a.name.value != name || unquoted(a.exe.value) != exe) : (a.name.value != b.name.value || a.exe.value != b.exe.value))
            return std::nullopt;
    }
    return out;
}

fs::path steam_dir() {
    const char* o = std::getenv("B3_STEAM_DIR");
    return o && *o ? fs::path(o) : home_dir() / ".local" / "share" / "Steam";
}

ShortcutPlan plan_shortcut(const fs::path& steam, const std::string& name, const std::string& exe) {
    ShortcutPlan plan;
    bool here = false;
    std::error_code ec;
    for (auto& e : fs::directory_iterator(steam / "userdata", fs::directory_options::skip_permission_denied, ec)) {
        const fs::path file = e.path() / "config" / "shortcuts.vdf";
        const auto data = read_file(file);
        if (!data) continue;
        const auto list = parse_shortcuts(*data);
        if (!list) continue;
        std::optional<size_t> old;
        bool ok = false;
        for (size_t i = 0; i < list->size(); i++) {
            const Shortcut& s = (*list)[i];
            if (unquoted(s.exe.value) == exe) ok = true;
            else if (!old && lower(trim(s.name.value)) == lower(name)) old = i;
        }
        if (ok) here = true;
        else if (old) {
            if (plan.changes.empty()) { plan.old_name = (*list)[*old].name.value; plan.old_exe = unquoted((*list)[*old].exe.value); }
            plan.changes.push_back({file, *old});
        }
    }
    plan.kind = !plan.changes.empty() ? ShortcutPlan::Reuse : here ? ShortcutPlan::AlreadyThere : ShortcutPlan::Add;
    return plan;
}

bool apply_shortcut_plan(const ShortcutPlan& plan, const std::string& name, const std::string& exe, const std::string& start_dir,
                         const std::string& desktop, std::string* err) {
    auto fail = [&](const std::string& m) { if (err) *err = m; return false; };
    for (const auto& c : plan.changes) {
        const auto data = read_file(c.file);
        if (!data) return fail("Couldn't read " + c.file.string());
        // Steam may have rewritten its list while closing: find the entry again instead of trusting the old position.
        const auto list = parse_shortcuts(*data);
        if (!list) return fail("Steam's shortcut list has an unexpected layout; it wasn't changed.");
        std::optional<size_t> at;
        for (size_t i = 0; i < list->size() && !at; i++)
            if (lower(trim((*list)[i].name.value)) == lower(name)) at = i;
        if (!at) return fail("The old shortcut is no longer in Steam's list; nothing was changed.");
        const auto changed = retarget_shortcut(*data, *at, name, exe, start_dir, desktop);
        if (!changed) return fail("Steam's shortcut list couldn't be changed safely; it was left as it was.");
        fs::path backup = c.file;
        backup += ".budokai3-backup-" + now_stamp();
        if (!write_file_atomic(backup, *data) || read_file(backup).value_or("") != *data)
            return fail("Couldn't back up Steam's shortcut list, so it wasn't changed.");
        if (!write_file_atomic(c.file, *changed)) return fail("Couldn't write " + c.file.string());
    }
    return true;
}
}  // namespace b3

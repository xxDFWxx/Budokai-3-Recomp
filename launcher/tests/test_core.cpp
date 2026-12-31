// Tests for the launcher's core (no window, no game files). Run: ./b3launcher_tests
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

#include "../src/core/steam.h"
#include "../src/core/mods.h"
#include "../src/core/storage.h"
#include "../src/core/config.h"
#include "../src/core/disc.h"
#include "../src/core/engine.h"
#include "../src/core/json.h"
#include "../src/core/proc.h"
#include "../src/core/saves.h"
#include "../src/core/sha256.h"
#include "../src/core/shortcuts.h"
#include "../src/core/system.h"
#include "../src/core/update.h"
#include "../src/core/util.h"

using namespace b3;
static int g_fail = 0, g_pass = 0;
#define CHECK(c) do { if (c) g_pass++; else { g_fail++; std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

namespace fs = std::filesystem;

// Builds a tiny ISO 9660 image: SYSTEM.CNF and SLUS_209.98 in the root, USR/ with one file. Padded to 'pad' bytes.
static void make_iso(const fs::path& p, const std::string& cnf, const std::string& elf_name, const std::string& elf,
                     uint64_t pad) {
    const uint32_t S = 2048;
    std::string img(S * 40, '\0');
    auto put32 = [&](size_t off, uint32_t v) { for (int i = 0; i < 4; i++) img[off + i] = char((v >> (8 * i)) & 0xFF); };
    auto rec = [&](size_t off, uint32_t lba, uint32_t size, bool dir, const std::string& name) {
        const uint8_t len = uint8_t(33 + name.size() + ((name.size() % 2 == 0) ? 1 : 0));
        img[off] = char(len);
        put32(off + 2, lba);
        put32(off + 10, size);
        img[off + 25] = dir ? 2 : 0;
        img[off + 32] = char(name.size());
        img.replace(off + 33, name.size(), name);
        return off + len;
    };
    // PVD at sector 16, root dir at sector 20, USR dir at 21, files from 22
    img[16 * S] = 1;
    img.replace(16 * S + 1, 5, "CD001");
    rec(16 * S + 156, 20, S, true, std::string(1, '\0'));
    size_t o = 20 * S;
    o = rec(o, 20, S, true, std::string(1, '\0'));
    o = rec(o, 20, S, true, std::string(1, '\1'));
    o = rec(o, 22, uint32_t(cnf.size()), false, "SYSTEM.CNF;1");
    o = rec(o, 23, uint32_t(elf.size()), false, elf_name + ";1");
    o = rec(o, 21, S, true, "USR");
    size_t u = 21 * S;
    u = rec(u, 21, S, true, std::string(1, '\0'));
    u = rec(u, 20, S, true, std::string(1, '\1'));
    rec(u, 30, 5, false, "DATA_CMN.AFS;1");
    img.replace(22 * S, cnf.size(), cnf);
    img.replace(23 * S, elf.size(), elf);
    img.replace(30 * S, 5, "hello");
    std::ofstream f(p, std::ios::binary);
    f.write(img.data(), std::streamsize(img.size()));
    if (pad > img.size()) { f.seekp(std::streamoff(pad - 1)); f.put('\0'); }
}

static void test_sha() {
    CHECK(sha256_hex("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(sha256_hex("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(sha256_hex(std::string(1000000, 'a')) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

static void test_disc(const fs::path& tmp) {
    CHECK(serial_from_system_cnf("BOOT2 = cdrom0:\\SLUS_209.98;1\r\nVER = 1.00\r\n") == "SLUS_209.98");
    CHECK(serial_from_system_cnf("BOOT2=cdrom0:\\SLES_517.71;1") == "SLES_517.71");
    CHECK(region_of_serial("SLES_517.71") == "Europe");
    const uint64_t big = 1600ull << 20;  // sparse file over the 1.5 GB floor
    make_iso(tmp / "fake.iso", "BOOT2 = cdrom0:\\SLUS_209.98;1\n", "SLUS_209.98", "not the real program", big);
    IsoReader r;
    std::string err;
    CHECK(r.open(tmp / "fake.iso", &err));
    auto usr = r.find("USR/DATA_CMN.AFS");
    CHECK(usr && usr->size == 5);
    if (usr) CHECK(r.read(*usr, 100).value_or("") == "hello");
    DiscInfo d = check_disc(tmp / "fake.iso");
    CHECK(d.verdict == DiscVerdict::OtherVersion);
    CHECK(d.boot_serial == "SLUS_209.98");
    CHECK(d.elf_sha256 == sha256_hex("not the real program"));
    make_iso(tmp / "pal.iso", "BOOT2 = cdrom0:\\SLES_517.71;1\n", "SLES_517.71", "x", big);
    CHECK(check_disc(tmp / "pal.iso").verdict == DiscVerdict::OtherRegion);
    { std::ofstream f(tmp / "small.iso"); f << "tiny"; }
    CHECK(check_disc(tmp / "small.iso").verdict == DiscVerdict::Unreadable);
    { std::ofstream f(tmp / "notiso.iso", std::ios::binary); f.seekp(std::streamoff(big)); f.put('\0'); }
    CHECK(check_disc(tmp / "notiso.iso").verdict == DiscVerdict::Unreadable);
    fs::create_directories(tmp / "scan" / "a" / "b");
    fs::copy_file(tmp / "fake.iso", tmp / "scan" / "a" / "b" / "Budokai 3.iso");
    { std::ofstream f(tmp / "scan" / "a" / "small.iso"); f << "x"; }
    auto found = scan_for_isos({tmp / "scan"}, 3);
    CHECK(found.size() == 1 && found[0].path.filename() == "Budokai 3.iso");
    CHECK(scan_for_isos({tmp / "scan"}, 1).empty());  // too deep for depth 1
}

static void test_storage() {
    // A Steam Deck: internal ext4, an exFAT-free SD card (ext4, as SteamOS formats it), an exFAT USB drive, a
    // label with a space, and unrelated mounts.
    const std::string mounts =
        "/dev/nvme0n1p8 / ext4 rw 0 0\n"
        "/dev/nvme0n1p8 /home ext4 rw 0 0\n"
        "tmpfs /tmp tmpfs rw 0 0\n"
        "/dev/mmcblk0p1 /run/media/deck/SD_1.5_TB ext4 rw 0 0\n"
        "/dev/sda1 /run/media/deck/Backup\\040Drive exfat rw 0 0\n"
        "/dev/sdb1 /run/media/deck/Linux ext4 rw 0 0\n"
        "/dev/sdc1 /run/media/deck/Locked ext4 ro 0 0\n"
        "/dev/sdd1 /mnt/elsewhere ext4 rw 0 0\n";
    auto m = parse_mounts(mounts);
    CHECK(m.size() == 8 && m[4].dir == "/run/media/deck/Backup Drive" && m[4].fstype == "exfat");
    auto free_of = [](const fs::path& p) -> uint64_t { return p.string().find("SD_") != std::string::npos ? 200'000'000'000ull : 44'000'000'000ull; };
    auto writable = [](const fs::path& p) { return p.filename() != "Locked"; };
    auto opts = storage_options(m, {"/run/media/deck", "/run/media"}, "/home/deck/.local/share/budokai3-recomp", free_of, writable);
    CHECK(opts.size() == 5);  // internal + 4 drives under /run/media/deck; /mnt/elsewhere isn't a removable drive
    CHECK(opts[0].kind == "internal" && opts[0].root.empty() && opts[0].fstype == "ext4" && opts[0].usable && opts[0].free_bytes == 44'000'000'000ull);
    CHECK(opts[1].kind == "sd" && opts[1].label == "SD card (SD_1.5_TB)" && opts[1].usable && opts[1].free_bytes == 200'000'000'000ull);
    CHECK(opts[1].note.find("stays on internal") != std::string::npos);
    CHECK(opts[2].kind == "usb" && opts[2].label == "External drive (Backup Drive)" && !opts[2].usable);
    CHECK(opts[2].note.find("exfat") != std::string::npos && opts[2].note.find("backups") != std::string::npos);
    CHECK(opts[3].label == "External drive (Linux)" && opts[3].usable);
    CHECK(opts[4].label == "External drive (Locked)" && !opts[4].usable && opts[4].note == "Can't write to this drive");
    // A drive too small for the build files is shown but can't be chosen.
    auto small_free = [](const fs::path&) -> uint64_t { return 165'000'000ull; };
    auto tiny = storage_options(parse_mounts("/dev/sdb1 /run/media/deck/Tiny ext4 rw 0 0\n"), {"/run/media/deck"}, "/home/deck/x", small_free, writable);
    CHECK(tiny.size() == 2 && !tiny[1].usable && tiny[1].note.find("Not enough free space") != std::string::npos);
    auto odd = storage_options(parse_mounts("tmpfs /run/media/deck/RAM tmpfs rw 0 0\n"), {"/run/media/deck"}, "/home/deck/x", free_of, writable);
    CHECK(odd.size() == 2 && !odd[1].usable && odd[1].note.find("tmpfs drives aren't supported") != std::string::npos);
    CHECK(build_filesystem_ok("ext4") && build_filesystem_ok("btrfs") && !build_filesystem_ok("exfat") && !build_filesystem_ok("vfat") &&
          !build_filesystem_ok("fuseblk") && !build_filesystem_ok("ntfs3"));
    // A drive listed twice (/run/media/<user> and /run/media) appears once.
    auto twice = storage_options(parse_mounts("/dev/mmcblk0p1 /run/media/mmcblk0p1 ext4 rw 0 0\n"), {"/run/media/deck", "/run/media"},
                                 "/home/deck/x", free_of, writable);
    CHECK(twice.size() == 2 && twice[1].label == "SD card (mmcblk0p1)");

    // Space: one drive as before (12 GB in all), split drives checked separately.
    CHECK(check_space_split(true, 13'000'000'000ull, 13'000'000'000ull, 0, 0).ok);
    CHECK(!check_space_split(true, 10'000'000'000ull, 10'000'000'000ull, 0, 0).ok);
    auto split_ok = check_space_split(false, 9'000'000'000ull, 3'000'000'000ull, 0, 0);
    CHECK(split_ok.ok);
    auto split_bad = check_space_split(false, 5'000'000'000ull, 1'000'000'000ull, 0, 0);
    CHECK(!split_bad.ok && split_bad.problems.size() == 2);
    CHECK(split_bad.problems[0].find("build files") != std::string::npos && split_bad.problems[1].find("internal storage") != std::string::npos);
    // An interrupted build has already used part of it (at least 2 GB is always asked for).
    CHECK(check_space_split(false, 2'500'000'000ull, 3'000'000'000ull, 7'000'000'000ull, 0).ok);

    // A chosen drive that's missing or unusable stops the build with a clear message.
    CHECK(build_location_problem("", opts).empty());
    CHECK(build_location_problem("/run/media/deck/SD_1.5_TB", opts).empty());
    CHECK(build_location_problem("/run/media/deck/SD_1.5_TB/", opts).empty());
    CHECK(build_location_problem("/run/media/deck/Gone", opts).find("isn't connected") != std::string::npos);
    CHECK(build_location_problem("/run/media/deck/Backup Drive", opts).find("exfat") != std::string::npos);

    // Config and the build folder.
    LauncherConfig c;
    CHECK(render_launcher_config(c).find("build_location") == std::string::npos);  // default: not written
    c.build_location = "/run/media/deck/SD_1.5_TB";
    CHECK(parse_launcher_config(render_launcher_config(c)).build_location == "/run/media/deck/SD_1.5_TB");
    const char* saved = std::getenv("B3_WORK");
    std::string keep = saved ? saved : "";
    unsetenv("B3_WORK");
    set_build_location("/run/media/deck/SD_1.5_TB");
    CHECK(work_dir() == fs::path("/run/media/deck/SD_1.5_TB/budokai3-recomp-build"));
    set_build_location("");
    CHECK(work_dir() == data_dir() / "work");
    if (!keep.empty()) setenv("B3_WORK", keep.c_str(), 1);
}

static void test_game_files() {
    // Beta 3 "game files": the setting, where the disc files should go and where they are now.
    LauncherConfig c;
    CHECK(render_launcher_config(c).find("disc_location") == std::string::npos);  // default: not written
    c.disc_location = "/run/media/deck/SD_1.5_TB";
    CHECK(parse_launcher_config(render_launcher_config(c)).disc_location == "/run/media/deck/SD_1.5_TB");
    CHECK(parse_launcher_config(render_launcher_config(c)).build_location.empty());

    const fs::path tmp = fs::temp_directory_path() / ("b3-gamefiles-" + std::to_string(getpid()));
    const fs::path data = tmp / "share" / "budokai3-recomp", card = tmp / "card";
    const char* old_data = std::getenv("B3_DATA_DIR");
    const std::string keep_data = old_data ? old_data : "";
    const char* old_game = std::getenv("B3_GAME_DIR");
    const std::string keep_game = old_game ? old_game : "";
    setenv("B3_DATA_DIR", data.c_str(), 1);
    unsetenv("B3_GAME_DIR");
    fs::create_directories(data / "game" / "disc" / "mc0");
    std::ofstream(data / "game" / "disc" / "mc0" / "save.bin") << "my save";
    set_disc_location("");
    CHECK(wanted_disc_dir() == data / "game" / "disc");
    CHECK(disc_files_dir() == data / "game" / "disc");  // no disc-location.txt: internal
    set_disc_location(card);
    CHECK(wanted_disc_dir() == card / "budokai3-recomp-disc");
    CHECK(disc_files_dir() == data / "game" / "disc");  // the setting alone doesn't move anything
    std::ofstream(data / "game" / "disc-location.txt") << (card / "budokai3-recomp-disc").string() << "\n";
    CHECK(disc_files_dir() == card / "budokai3-recomp-disc");
    std::ofstream(data / "game" / "disc-location.txt") << "  \n";
    CHECK(disc_files_dir() == data / "game" / "disc");  // an empty file means internal

    // A chosen drive that's missing stops the build with a message naming the setting.
    std::vector<StorageOption> opts(2);
    opts[0].label = "Internal storage";
    opts[1].label = "SD card (SD_1.5_TB)"; opts[1].root = "/run/media/deck/SD_1.5_TB"; opts[1].kind = "sd";
    CHECK(disc_location_problem("", opts).empty());
    CHECK(disc_location_problem("/run/media/deck/SD_1.5_TB", opts).empty());
    const std::string gone = disc_location_problem("/run/media/deck/Gone", opts);
    CHECK(gone.find("game files") != std::string::npos && gone.find("Settings > Game files") != std::string::npos);
    CHECK(build_location_problem("/run/media/deck/Gone", opts).find("Settings > Build files") != std::string::npos);
    // Game files are judged by their own needs: a card too small for the build (8.3 GB) can still hold them (2.4 GB).
    std::vector<StorageOption> g(4);
    g[0].label = "Internal storage"; g[0].usable = true;
    g[1].label = "SD card (small)"; g[1].root = "/nonexistent/small"; g[1].kind = "sd"; g[1].free_bytes = 4'000'000'000ull;
    g[1].usable = false; g[1].note = "Not enough free space: the build files need about 8.3 GB";
    g[2].label = "External drive (USB)"; g[2].root = "/nonexistent/usb"; g[2].kind = "usb"; g[2].fstype = "exfat"; g[2].fs_ok = false;
    g[2].can_write = false; g[2].free_bytes = 900'000'000'000ull; g[2].usable = false;
    g[3].label = "SD card (full)"; g[3].root = "/nonexistent/full"; g[3].kind = "sd"; g[3].free_bytes = 1'000'000'000ull;
    const auto gf = game_files_options(g);
    CHECK(gf[0].usable && gf[0].note == "The default");
    CHECK(gf[1].usable && gf[1].note.find("card must be in") != std::string::npos);
    CHECK(!gf[2].usable && gf[2].note.find("exfat") != std::string::npos);
    CHECK(!gf[3].usable && gf[3].note.find("2.4 GB") != std::string::npos);
    CHECK(disc_location_problem("/nonexistent/small", gf).empty());
    CHECK(disc_location_problem("/nonexistent/full", gf).find("Not enough free space") != std::string::npos);

    // Uninstall removes the card's disc folder (our own name only) and nothing else on the card.
    fs::create_directories(card / "budokai3-recomp-disc" / "USR");
    std::ofstream(card / "budokai3-recomp-disc" / "USR" / "a.bin") << "x";
    std::ofstream(card / "my-photos.txt") << "keep me";
    std::ofstream(data / "game" / "disc-location.txt") << (card / "budokai3-recomp-disc").string() << "\n";
    std::string sum, err;
    CHECK(uninstall(true, &sum, &err));
    CHECK(!fs::exists(card / "budokai3-recomp-disc"));
    CHECK(fs::exists(card / "my-photos.txt"));
    CHECK(sum.find("budokai3-recomp-disc") != std::string::npos);
    // A recorded folder that isn't ours is never removed.
    fs::create_directories(data / "game" / "disc");
    fs::create_directories(card / "Games");
    std::ofstream(data / "game" / "disc-location.txt") << (card / "Games").string() << "\n";
    CHECK(uninstall(true, &sum, &err));
    CHECK(fs::exists(card / "Games"));

    set_disc_location("");
    if (keep_data.empty()) unsetenv("B3_DATA_DIR"); else setenv("B3_DATA_DIR", keep_data.c_str(), 1);
    if (!keep_game.empty()) setenv("B3_GAME_DIR", keep_game.c_str(), 1);
    std::error_code ec;
    fs::remove_all(tmp, ec);
}

static void test_keep_pitch() {
    PictureSettings s;
    CHECK(render_picture_settings("", s).find("keep_pitch") == std::string::npos);
    step_option(s, "keep_pitch", 1);
    CHECK(s.keep_pitch && option_value_label(s, "keep_pitch") == "Keep pitch");
    const std::string t = render_picture_settings("", s);
    CHECK(t.find("keep_pitch = on") != std::string::npos);
    CHECK(parse_picture_settings(t).keep_pitch);
    CHECK(!parse_picture_settings("keep_pitch = maybe\n").keep_pitch);
    bool row = false;
    for (const auto& r : game_option_rows()) row = row || r.key == "keep_pitch";
    CHECK(row);
}

static void test_controls() {
    // Beta 3 (A5): controls in settings.txt.
    PictureSettings s;
    CHECK(!controls_changed(s));
    CHECK(render_picture_settings("", s).find("button_") == std::string::npos);  // defaults aren't written
    CHECK(render_picture_settings("", s).find("keys_") == std::string::npos);
    CHECK(control_buttons().size() == 16 && std::string(control_buttons()[4].name) == "cross");
    CHECK(button_target(s, 4) == "cross" && keys_of(s, 4) == "x space");
    step_button(s, 4, 1);   // Cross -> the next button in the list (Circle)
    CHECK(button_target(s, 4) == "circle");
    step_button(s, 4, -1);  // back to itself = the default again
    CHECK(s.button_to[4].empty());
    for (int i = 0; i < 3; ++i) step_button(s, 4, -1);  // backwards: Right, Left, Down
    CHECK(button_target(s, 4) == "down");
    step_button(s, 15, 1);  // R3 wraps to Up
    CHECK(button_target(s, 15) == "up");
    set_keys(s, 4, "J  j K");
    CHECK(keys_of(s, 4) == "j k");
    set_keys(s, 5, "C, Escape");  // same as the default once tidied: stays default
    CHECK(s.keys[5].empty());
    set_keys(s, 6, "banana");     // invalid: back to the default
    CHECK(s.keys[6].empty() && keys_of(s, 6) == "z kp_0");
    set_keys(s, 14, "none");      // L3 already has none: default
    CHECK(s.keys[14].empty());
    set_keys(s, 8, "none");
    CHECK(keys_of(s, 8) == "none");
    CHECK(controls_changed(s));
    const std::string text = render_picture_settings("widescreen = 16:10\nupscale = 2\n# mine\nfoo = bar\n", s);
    CHECK(text.find("button_cross = down") != std::string::npos);
    CHECK(text.find("button_r3 = up") != std::string::npos);
    CHECK(text.find("keys_cross = j k") != std::string::npos);
    CHECK(text.find("keys_l1 = none") != std::string::npos);
    CHECK(text.find("button_circle") == std::string::npos && text.find("keys_circle") == std::string::npos);
    CHECK(text.find("foo = bar") != std::string::npos && text.find("# mine") != std::string::npos);
    const PictureSettings back = parse_picture_settings(text);
    CHECK(back.button_to == s.button_to && back.keys == s.keys);
    // Invalid values in the file mean the default, as in the game.
    const PictureSettings bad = parse_picture_settings("button_cross = banana\nkeys_cross = a b c d e\nBUTTON_SQUARE = Cross\n");
    CHECK(bad.button_to[4].empty() && bad.keys[4].empty() && bad.button_to[6] == "cross");
    // Changing a value back to the default keeps its line (as the Beta 2 keys do), with the default value.
    reset_controls(s);
    CHECK(!controls_changed(s));
    const std::string again = render_picture_settings(text, s);
    CHECK(again.find("button_cross = cross") != std::string::npos && again.find("keys_cross = x space") != std::string::npos);
    // Key names and labels.
    CHECK(key_code_of("a") == 65 && key_code_of("kp_enter") == 335 && key_code_of("nope") == 0);
    CHECK(key_name_of(32) == "space" && key_name_of(9999).empty());
    CHECK(key_label("x") == "X" && key_label("left_shift") == "Left shift" && key_label("kp_0") == "Keypad 0" && key_label("f12") == "F12");
    CHECK(key_names().size() == 96);
}

static void test_notes_plain() {
    const std::string md =
        "## Beta 1.1\n\nA small update to Beta 1: a smoother opening movie.\n\n### What's new\n\n"
        "- **The opening movie no longer stutters while it loads.** It is read ahead.\n"
        "- **Steadier sound.** Set `PS2X_AUDIO_SYNC=classic %command%` for the old one.\r\n\n\n\n"
        "New here? Follow the [install guide](https://example.invalid/guide); see [KNOWN-ISSUES.md](https://example.invalid/k).\n";
    const std::string p = b3::notes_as_plain_text(md, "Beta 1.1");
    CHECK(p.find("Beta 1.1") == std::string::npos);  // the repeated title is dropped
    CHECK(p.rfind("A small update", 0) == 0);
    CHECK(p.find("#") == std::string::npos && p.find("**") == std::string::npos && p.find("`") == std::string::npos);
    CHECK(p.find("What's new\n\n- The opening movie no longer stutters while it loads. It is read ahead.\n- Steadier sound.") != std::string::npos);
    CHECK(p.find("Set PS2X_AUDIO_SYNC=classic %command% for the old one.") != std::string::npos);
    CHECK(p.find("Follow the install guide; see KNOWN-ISSUES.md.") != std::string::npos);
    CHECK(p.find("\n\n\n") == std::string::npos && p.find('\r') == std::string::npos);
    CHECK(b3::notes_as_plain_text("## Something else\ntext", "Beta 2") == "Something else\ntext");  // other headings stay
    CHECK(b3::notes_as_plain_text("", "Beta 2").empty());
    CHECK(b3::notes_as_plain_text("a [broken link( b", "x") == "a [broken link( b");
}

static void test_mods() {
    const fs::path dir = fs::temp_directory_path() / ("b3-mods-" + std::to_string(getpid()));
    fs::remove_all(dir);
    auto file = [](const fs::path& p, const std::string& text) {
        fs::create_directories(p.parent_path());
        std::ofstream(p) << text;
    };
    file(dir / "alpha" / "mod.txt", "name = Zed's swap\nauthor = someone\nversion = 1.2\n");
    file(dir / "alpha" / "USR" / "DATA.AFS" / "one.bin", "x");
    file(dir / "alpha" / "USR" / "DATA.AFS" / "two.bin", "y");
    file(dir / "alpha" / "modes" / "ladder.txt", "reserved for later game modes");
    file(dir / "alpha" / "Modes" / "more" / "x.txt", "any case");
    file(dir / "beta" / "readme.txt", "not a replacement");
    file(dir / "gamma" / "USR" / "OTHER.AFS" / "#3", "z");
    file(dir / "enabled.txt", "# comment\ngamma\nmissing\nalpha\n");
    fs::create_directories(dir / ".hidden");
    auto mods = b3::list_mods(dir);
    CHECK(mods.size() == 3);
    CHECK(mods[0].folder == "gamma" && mods[0].enabled && mods[0].files == 1);
    CHECK(mods[1].folder == "alpha" && mods[1].enabled && mods[1].name == "Zed's swap" && mods[1].author == "someone" &&
          mods[1].version == "1.2" && mods[1].files == 2);
    CHECK(mods[2].folder == "beta" && !mods[2].enabled && mods[2].files == 0 && mods[2].name == "beta");
    const std::string t = b3::enabled_text(mods);
    CHECK(t.find("gamma\nalpha\n") != std::string::npos && t.find("missing") == std::string::npos && t.find("beta") == std::string::npos);
    mods[2].enabled = true;
    std::swap(mods[1], mods[2]);  // beta before alpha
    std::string err;
    CHECK(b3::save_enabled(dir, mods, &err));
    auto again = b3::list_mods(dir);
    CHECK(again.size() == 3 && again[0].folder == "gamma" && again[1].folder == "beta" && again[2].folder == "alpha");
    CHECK(!fs::exists(dir / "enabled.txt.new"));
    CHECK(b3::list_mods(dir / "nope").empty());
    // A fresh mods folder is created when saving.
    CHECK(b3::save_enabled(dir / "fresh", {}, &err) && fs::exists(dir / "fresh" / "enabled.txt"));
    fs::remove_all(dir);

    // Texture pack settings in settings.txt: default on / off, written only when changed.
    b3::PictureSettings p;
    CHECK(p.texture_packs && !p.texture_dump);
    CHECK(b3::render_picture_settings("", p).find("texture_") == std::string::npos);
    p.texture_packs = false;
    p.texture_dump = true;
    const std::string txt = b3::render_picture_settings("", p);
    CHECK(txt.find("texture_packs = off") != std::string::npos && txt.find("texture_dump = on") != std::string::npos);
    const auto back = b3::parse_picture_settings(txt);
    CHECK(!back.texture_packs && back.texture_dump);
    CHECK(b3::texture_pack_dir().string().find("SLUS-20998/replacements") != std::string::npos);
}

static void test_uninstall_moved_build() {
    // Uninstall removes a moved build folder (our own name only) and nothing else on that drive.
    const fs::path tmp = fs::temp_directory_path() / ("b3-uninst-" + std::to_string(getpid()));
    const fs::path data = tmp / "share" / "budokai3-recomp", drive = tmp / "drive";
    fs::create_directories(data / "game");
    fs::create_directories(drive / "budokai3-recomp-build" / "obj");
    std::ofstream(drive / "budokai3-recomp-build" / "obj" / "a.o") << "x";
    std::ofstream(drive / "my-photos.txt") << "keep me";
    const char* old_data = std::getenv("B3_DATA_DIR");
    const std::string keep_data = old_data ? old_data : "";
    const char* old_work = std::getenv("B3_WORK");
    const std::string keep_work = old_work ? old_work : "";
    setenv("B3_DATA_DIR", data.c_str(), 1);
    unsetenv("B3_WORK");
    set_build_location(drive);
    std::string sum, err;
    const bool ok = uninstall(true, &sum, &err);
    CHECK(ok);
    CHECK(!fs::exists(drive / "budokai3-recomp-build"));
    CHECK(fs::exists(drive / "my-photos.txt"));
    CHECK(fs::exists(drive));
    CHECK(sum.find("budokai3-recomp-build") != std::string::npos);
    // A build location whose folder isn't ours is never removed.
    fs::create_directories(data / "game");
    fs::create_directories(drive / "budokai3-recomp-build");
    setenv("B3_WORK", (drive / "something-else").c_str(), 1);
    fs::create_directories(drive / "something-else");
    CHECK(uninstall(true, &sum, &err));
    CHECK(fs::exists(drive / "something-else"));
    set_build_location("");
    if (keep_data.empty()) unsetenv("B3_DATA_DIR"); else setenv("B3_DATA_DIR", keep_data.c_str(), 1);
    if (keep_work.empty()) unsetenv("B3_WORK"); else setenv("B3_WORK", keep_work.c_str(), 1);
    std::error_code ec;
    fs::remove_all(tmp, ec);
}

static void test_config_beta2() {
    // Defaults: nothing new is written, so a Beta 1 style file stays as it was.
    PictureSettings d;
    CHECK(!d.fxaa && !d.sharpen && d.sharpen_strength == 50 && !colour_changed(d) && d.volume == 100);
    const std::string beta1 = "# mine\nwidescreen = 16:10    # c\nupscale = 2    # c\n";
    PictureSettings s = parse_picture_settings(beta1);
    CHECK(render_picture_settings(beta1, s).find("fxaa") == std::string::npos);
    CHECK(render_picture_settings(beta1, s).find("volume") == std::string::npos);
    // Changed values are written and read back.
    s.fxaa = true; s.sharpen = true; s.sharpen_strength = 70; s.saturation = 60; s.volume = 40;
    std::string out = render_picture_settings(beta1, s);
    PictureSettings b = parse_picture_settings(out);
    CHECK(b.fxaa && b.sharpen && b.sharpen_strength == 70 && b.saturation == 60 && b.volume == 40);
    CHECK(b.widescreen == "16:10" && b.upscale == 2 && out.find("# mine") != std::string::npos);
    CHECK(out.find("brightness") == std::string::npos);  // still at default: not written
    // Back to default: an existing line is kept (with the default value), not removed.
    s.volume = 100;
    std::string out2 = render_picture_settings(out, s);
    CHECK(out2.find("volume = 100") != std::string::npos && parse_picture_settings(out2).volume == 100);
    // One line per key, even if the file had duplicates or another case.
    std::string dup = render_picture_settings("Volume = 30\nvolume = 20\nwidescreen = 4:3\nwidescreen = 16:9\n", s);
    CHECK(dup.find("olume") == dup.rfind("olume") && dup.find("widescreen") == dup.rfind("widescreen"));
    // Same validation as the game: bad values keep the default.
    PictureSettings bad = parse_picture_settings("fxaa = ON\nsharpen = yes\nanisotropic = 8\nvolume = 101\ngamma = -5\nbrightness = 0075\ncontrast = 60%\n");
    CHECK(!bad.fxaa && !bad.sharpen && bad.volume == 100 && bad.gamma == 50 && bad.brightness == 50 && bad.contrast == 50);
    for (const auto& r : game_option_rows()) CHECK(r.key != "anisotropic");  // dropped: no visible benefit
    CHECK(parse_picture_settings("volume = 0\n").volume == 0 && parse_picture_settings("brightness = 075\n").brightness == 75);
    CHECK(parse_picture_settings("WIDESCREEN = 16:9\n").widescreen == "16:9");  // key case, like the game
    // Stepping: clamped, sensible steps.
    PictureSettings p;
    step_option(p, "volume", +1); CHECK(p.volume == 100);
    step_option(p, "volume", -1); CHECK(p.volume == 90);
    for (int i = 0; i < 20; ++i) step_option(p, "volume", -1);
    CHECK(p.volume == 0);
    step_option(p, "brightness", +1); CHECK(p.brightness == 55 && colour_changed(p));
    reset_colour(p); CHECK(!colour_changed(p));
    step_option(p, "sharpen", +1); CHECK(p.sharpen); step_option(p, "sharpen", -1); CHECK(!p.sharpen);
    CHECK(option_value_label(p, "fxaa") == "Off" && option_value_label(p, "volume") == "0");
    for (const auto& r : game_option_rows()) CHECK(!option_value_label(p, r.key).empty());
    // Sound timing: steady unless chosen otherwise; both spellings the game takes are understood.
    PictureSettings t;
    CHECK(!t.low_delay && option_value_label(t, "sound_timing") == "Steady (default)");
    CHECK(render_picture_settings(beta1, t).find("sound_timing") == std::string::npos);
    step_option(t, "sound_timing", +1);
    CHECK(t.low_delay && option_value_label(t, "sound_timing") == "Low delay");
    std::string low = render_picture_settings(beta1, t);
    CHECK(low.find("sound_timing = low_delay") != std::string::npos && parse_picture_settings(low).low_delay);
    step_option(t, "sound_timing", -1);
    std::string steady = render_picture_settings(low, t);
    CHECK(steady.find("sound_timing = steady") != std::string::npos && !parse_picture_settings(steady).low_delay);
    CHECK(parse_picture_settings("sound_timing = classic\n").low_delay && !parse_picture_settings("sound_timing = smooth200\n").low_delay);
    CHECK(!parse_picture_settings("sound_timing = fast\n").low_delay);  // bad value: default
    // Beta 2: vibration (default on, full strength; written only when changed).
    PictureSettings r;
    CHECK(r.rumble && r.rumble_strength == 100 && option_value_label(r, "rumble") == "On");
    CHECK(render_picture_settings(beta1, r).find("rumble") == std::string::npos);
    step_option(r, "rumble", +1);
    step_option(r, "rumble_strength", -1);
    const std::string vib = render_picture_settings(beta1, r);
    CHECK(vib.find("rumble = off") != std::string::npos && vib.find("rumble_strength = 90") != std::string::npos);
    const PictureSettings back = parse_picture_settings(vib);
    CHECK(!back.rumble && back.rumble_strength == 90);
    CHECK(parse_picture_settings("rumble = maybe\nrumble_strength = 400\n").rumble &&
          parse_picture_settings("rumble = maybe\nrumble_strength = 400\n").rumble_strength == 100);
    // A fresh file with changed values includes them.
    PictureSettings f; f.gamma = 45;
    CHECK(parse_picture_settings(render_picture_settings("", f)).gamma == 45);
}

static void test_config() {
    PictureSettings s = parse_picture_settings("# x\nwidescreen = 16:10    # comment\nupscale = 2  # y\n");
    CHECK(s.widescreen == "16:10" && s.upscale == 2);
    CHECK(parse_picture_settings("widescreen = 21:9\nupscale = 7\n").widescreen == "4:3");  // bad values: defaults
    s.widescreen = "16:9"; s.upscale = 3;
    std::string out = render_picture_settings("# keep me\nwidescreen = 4:3    # c\nother = 1\nupscale = 1\n", s);
    CHECK(out.find("# keep me") != std::string::npos && out.find("other = 1") != std::string::npos);
    PictureSettings back = parse_picture_settings(out);
    CHECK(back.widescreen == "16:9" && back.upscale == 3);
    CHECK(parse_picture_settings(render_picture_settings("", s)).widescreen == "16:9");
    LauncherConfig c;
    c.always_show_screen = true; c.disc_path = "/home/deck/Downloads/b3.iso"; c.snooze_until = 1234567890; c.extra["future"] = "x";
    LauncherConfig d = parse_launcher_config(render_launcher_config(c));
    CHECK(d.always_show_screen && d.check_updates && d.disc_path == c.disc_path && d.snooze_until == 1234567890 && d.extra["future"] == "x");
    CHECK(!LauncherConfig{}.always_show_screen && LauncherConfig{}.check_updates);  // the decided defaults
}

static void test_engine() {
    InstallProgress p;
    feed_install_line(p, "[1/7] Checking this machine   (12:00, 0 min so far)");
    CHECK(p.step == 1 && p.steps == 7 && p.step_text == "Checking this machine");
    feed_install_line(p, "[5/7] Building the game from your disc (60-90 min on a Steam Deck; sudo may ask)   (12:03, 3 min so far)");
    CHECK(p.step == 5);
    feed_install_line(p, "=== 4/6 generate C++ from SLUS_209.98 ===");
    CHECK(p.stage_id == "4/6" && p.stage_text == "Translating the game's code");
    const double f4 = install_fraction(p);
    feed_install_line(p, "=== 6/6 build the game (ps2EntryRunner) ===");
    feed_install_line(p, "[812/2042] Building CXX object ps2xRuntime/CMakeFiles/x.dir/unity_12.cpp.o");
    CHECK(p.ninja_done == 812 && p.ninja_total == 2042);
    CHECK(install_status_line(p) == "Compiling the game: 812 of 2,042 files");
    const double f6 = install_fraction(p);
    CHECK(f6 > f4 && f6 < 1.0);
    // The big VU1 files come early and take most of the time: the estimate must not run away (real Deck build: 52 minutes).
    InstallProgress b;
    feed_install_line(b, "@@B3 STEP 5 7 Building");
    feed_install_line(b, "=== 6/6 build the game (ps2EntryRunner) ===");
    feed_install_line(b, "big files to compile: 24");
    CHECK(b.big_total == 24 && b.compile_started);
    feed_install_line(b, "[154/2042] Building CXX object ps2xRuntime/CMakeFiles/x.dir/a.cpp.o");
    double left = compile_eta_s(b, 5 * 60) / 60;
    CHECK(left > 40 && left < 75);
    for (int i = 0; i < 8; i++) feed_install_line(b, "[" + std::to_string(155 + i) + "/2042] Building CXX object x.dir/vu/generated/vu1_aot_shard_0" + std::to_string(i) + ".cpp.o");
    CHECK(b.big_done == 8 && install_status_line(b).find("big ones") != std::string::npos);
    left = compile_eta_s(b, 12.3 * 60) / 60;
    CHECK(left > 32 && left < 52);
    for (int i = 0; i < 16; i++) feed_install_line(b, "[" + std::to_string(200 + i) + "/2042] Building CXX object x.dir/vu/generated/vu1_aot_shard_10.cpp.o");
    left = compile_eta_s(b, 32.5 * 60) / 60;
    CHECK(left > 14 && left < 28);
    CHECK(install_fraction(b) > 0.5 && install_status_line(b).find("big ones") == std::string::npos);
    feed_install_line(b, "[2042/2042] Linking CXX executable ps2xRuntime/ps2EntryRunner");
    CHECK(compile_units_done(b) == compile_units_total(b) && compile_eta_s(b, 52 * 60) < 130);
    feed_install_line(p, "ERROR: the build failed (see the last lines above).");
    feed_install_line(p, "  -> Run ./install.sh again: finished parts are kept and skipped.");
    CHECK(p.error == "the build failed (see the last lines above)." && p.hints.size() == 1);
    // protocol lines win over the human ones
    InstallProgress q;
    feed_install_line(q, "@@B3 STEP 3 7 Preparing game/disc");
    feed_install_line(q, "[4/7] Checking for an earlier install   (12:00, 0 min so far)");
    CHECK(q.step == 3 && q.saw_protocol);
    feed_install_line(q, "@@B3 ERROR not enough space");
    feed_install_line(q, "@@B3 HINT Free 3 GB");
    feed_install_line(q, "@@B3 DONE");
    CHECK(q.error == "not enough space" && q.hints.size() == 1 && q.done && install_fraction(q) == 1.0);
    CHECK(format_count(2042) == "2,042" && format_count(7) == "7" && format_count(1000000) == "1,000,000");
}

static void test_update() {
    CHECK(is_newer("alpha-2", "alpha-1"));
    CHECK(is_newer("beta-1", "alpha-9"));
    CHECK(!is_newer("alpha-1", "beta-1"));
    CHECK(is_newer("v1.0", "rc-2"));
    CHECK(is_newer("beta-1.1", "beta-1"));
    CHECK(!is_newer("beta-1", "beta-1"));
    CHECK(!is_newer("nightly", "alpha-1"));
    CHECK(!is_newer("beta-1", "dev"));  // developer builds never nag
    const std::string json = R"([
      {"tag_name":"beta-2","name":"Beta 2","draft":true,"assets":[]},
      {"tag_name":"beta-1","name":"Beta 1","draft":false,"prerelease":true,"body":"Launcher!\nAnd \u00e9","html_url":"https://x/b1",
       "assets":[{"name":"budokai3-recomp-beta-1.tar.xz","size":104857600,"browser_download_url":"https://x/a.tar.xz"},
                 {"name":"budokai3-recomp-beta-1.tar.xz.sha256","size":90,"browser_download_url":"https://x/a.sha256"}]},
      {"tag_name":"alpha-1","draft":false,"assets":[]}
    ])";
    auto r = newest_release(json, "alpha-2");
    CHECK(r && r->tag == "beta-1" && r->archive_size == 104857600 && r->checksum_url == "https://x/a.sha256");
    if (r) CHECK(r->notes == "Launcher!\nAnd \xC3\xA9");
    CHECK(!newest_release(json, "beta-1"));
    CHECK(!newest_release("{not json", "alpha-1"));
    LauncherConfig c;
    CHECK(should_offer(c, *r, 1000));
    snooze(c, *r, 1000);
    CHECK(!should_offer(c, *r, 1000 + 3600));
    CHECK(should_offer(c, *r, 1000 + 25 * 3600));
    ReleaseInfo other = *r; other.tag = "beta-2";
    CHECK(should_offer(c, other, 1000 + 3600));  // a newer version asks again straight away
    CHECK(checksum_from_text("6056c2ebc55b6452acc2cc95164a11a4bf7238f095e212f1c47ba4459f7d4379  x.tar.xz\n") ==
          "6056c2ebc55b6452acc2cc95164a11a4bf7238f095e212f1c47ba4459f7d4379");
    std::string top;
    CHECK(archive_paths_safe({"budokai3-recomp/", "budokai3-recomp/install.sh"}, &top) && top == "budokai3-recomp");
    CHECK(!archive_paths_safe({"budokai3-recomp/x", "/etc/passwd"}, nullptr));
    CHECK(!archive_paths_safe({"budokai3-recomp/../../x"}, nullptr));
    CHECK(!archive_paths_safe({"a/x", "b/y"}, nullptr));
    Json j;
    CHECK(parse_json(R"({"a":[1,2,{"b":null}],"c":"\ud83d\ude00"})", &j) && j.get("a")->arr.size() == 3 && j.str("c") == "\xF0\x9F\x98\x80");
}

static void test_system() {
    CHECK(missing_flags("flags\t\t: fpu sse avx avx2 bmi1 bmi2 fma movbe\n").empty());
    auto m = missing_flags("flags : fpu sse avx\n");
    CHECK(m.size() == 4);
    CHECK(mem_available_from("MemTotal: 16000000 kB\nMemAvailable:    8000000 kB\n") == 8000000ull * 1024);
}

static void test_saves_and_paths(const fs::path& tmp) {
    setenv("B3_DATA_DIR", (tmp / "data").c_str(), 1);
    unsetenv("B3_GAME_DIR");
    CHECK(game_dir() == tmp / "data" / "game");
    CHECK(work_dir() == tmp / "data" / "work");
    CHECK(is_inside(tmp / "data" / "game", tmp / "data"));
    CHECK(!is_inside(tmp / "data", tmp / "data"));
    CHECK(!is_inside(tmp / "data" / ".." / "x", tmp / "data"));
    CHECK(!is_inside("/etc", tmp / "data"));
    fs::create_directories(card_dir(0) / "BASLUS-20998");
    { std::ofstream f(card_dir(0) / "BASLUS-20998" / "save.bin"); f << "gohan"; }
    CHECK(cards_have_data());
    fs::path b;
    std::string err;
    CHECK(backup_saves("before-update", &b, &err));
    CHECK(same_tree(card_dir(0), b / "mc0"));
    auto list = list_backups();
    CHECK(list.size() == 1 && list[0].label.find("(before update)") != std::string::npos);
    { std::ofstream f(card_dir(0) / "BASLUS-20998" / "save.bin"); f << "goku"; }
    CHECK(restore_saves(list[0], &err));
    CHECK(read_file(card_dir(0) / "BASLUS-20998" / "save.bin").value_or("") == "gohan");
    auto after = list_backups();
    CHECK(after.size() == 2);  // the "before restore" copy of the goku save
    bool found_goku = false;
    for (const auto& x : after)
        if (read_file(x.path / "mc0" / "BASLUS-20998" / "save.bin").value_or("") == "goku") found_goku = true;
    CHECK(found_goku);
    SaveBackup outside{"/etc", "x", 0};
    CHECK(!restore_saves(outside, &err));
    // An alpha install somewhere under the home folder: found, imported, left unchanged.
    const fs::path alpha = tmp / "home" / "budokai3-recomp" / "game";
    fs::create_directories(alpha / "disc" / "mc0" / "BASLUS-20998");
    { std::ofstream f(alpha / ".installed"); f << "version=alpha-1\n"; }
    { std::ofstream f(alpha / "disc" / "mc0" / "BASLUS-20998" / "save.bin"); f << "vegeta"; }
    fs::create_directories(tmp / "home" / "empty-install" / "game" / "disc" / "mc0");
    { std::ofstream f(tmp / "home" / "empty-install" / "game" / ".installed"); f << "version=alpha-1\n"; }
    auto found = find_alpha_installs({tmp / "home", tmp / "data"});
    CHECK(found.size() == 1 && found[0] == fs::weakly_canonical(alpha));  // not the empty one, not our own game folder
    CHECK(import_alpha_saves(alpha, &err));
    CHECK(read_file(card_dir(0) / "BASLUS-20998" / "save.bin").value_or("") == "vegeta");
    CHECK(read_file(alpha / "disc" / "mc0" / "BASLUS-20998" / "save.bin").value_or("") == "vegeta");  // old one untouched
    bool have_from_alpha = false, have_before_import = false;
    for (const auto& x : list_backups()) {
        if (x.label.find("from alpha") != std::string::npos) have_from_alpha = true;
        if (x.label.find("before import") != std::string::npos) have_before_import = true;
    }
    CHECK(have_from_alpha && have_before_import);
}

// One entry of Steam's binary list, with the field names and order Steam writes.
static std::string vdf_entry(int n, const std::string& name, const std::string& exe, const std::string& options) {
    auto s = [](const std::string& k, const std::string& v) { return std::string(1, '\1') + k + '\0' + v + '\0'; };
    auto i = [](const std::string& k, uint32_t v) {
        std::string o = std::string(1, '\2') + k + '\0';
        for (int b = 0; b < 4; b++) o += char((v >> (8 * b)) & 0xFF);
        return o;
    };
    return std::string(1, '\0') + std::to_string(n) + '\0' + i("appid", 0x08080100u + uint32_t(n)) + s("AppName", name) + s("Exe", "\"" + exe + "\"") +
           s("StartDir", "/old/") + s("icon", "/art/i.png") + s("ShortcutPath", "/old.desktop") + s("LaunchOptions", options) + i("IsHidden", 0) +
           std::string("\0tags\0", 6) + s("0", "Fighting") + "\x08\x08";
}
static void test_shortcuts(const fs::path& tmp) {
    auto file = [](const std::string& body) { return std::string("\0shortcuts\0", 11) + body + "\x08\x08"; };
    const std::string us = "/home/x/budokai3-recomp/budokai3-launcher", nm = "Budokai 3 (Recomp)";
    const std::string other = vdf_entry(0, "Dragon Ball Z Budokai 3 Deluxe", "/usr/bin/pcsx2", ""), last = vdf_entry(2, "Other", "/x", "");
    const std::string old = file(other + vdf_entry(1, "Budokai 3 (recomp)", "/a/game/run.sh", "PS2X_GS_UPSCALE=2 %command%") + last);
    auto l = parse_shortcuts(old);
    CHECK(l && l->size() == 3 && (*l)[1].name.value == "Budokai 3 (recomp)" && (*l)[1].exe.value == "\"/a/game/run.sh\"");
    CHECK(parse_shortcuts(file("")) && parse_shortcuts(file(""))->empty());
    CHECK(!parse_shortcuts("") && !parse_shortcuts("junk") && !parse_shortcuts(old.substr(0, old.size() - 1)) && !parse_shortcuts(old + "x"));
    auto n = retarget_shortcut(old, 1, nm, us, "/home/x/budokai3-recomp/", "/new.desktop");
    CHECK(n.has_value());
    if (n) {
        auto m = parse_shortcuts(*n);
        CHECK(m && m->size() == 3 && (*m)[1].name.value == nm && (*m)[1].exe.value == "\"" + us + "\"");
        CHECK(n->find("PS2X_GS_UPSCALE=2 %command%") != std::string::npos && n->find("/art/i.png") != std::string::npos);
        CHECK(n->compare(0, 11 + other.size(), old, 0, 11 + other.size()) == 0);                     // the entry before: same bytes
        CHECK(n->substr(n->size() - last.size() - 2) == old.substr(old.size() - last.size() - 2));  // and the one after
    }
    CHECK(!retarget_shortcut(old, 3, nm, us, "/", "/d"));
    const fs::path steam = tmp / "steam";
    CHECK(plan_shortcut(steam, nm, us).kind == ShortcutPlan::Add);  // no Steam folder at all
    const fs::path f = steam / "userdata" / "123" / "config" / "shortcuts.vdf";
    write_file_atomic(steam / "userdata" / "0" / "config" / "shortcuts.vdf", file(other));
    write_file_atomic(f, old);
    auto p = plan_shortcut(steam, nm, us);
    CHECK(p.kind == ShortcutPlan::Reuse && p.changes.size() == 1 && p.old_exe == "/a/game/run.sh" && p.old_name == "Budokai 3 (recomp)");
    std::string err;
    CHECK(apply_shortcut_plan(p, nm, us, "/home/x/budokai3-recomp/", "/new.desktop", &err));
    CHECK(plan_shortcut(steam, nm, us).kind == ShortcutPlan::AlreadyThere);
    CHECK(read_file(f).value_or("") == n.value_or("-"));
    int backups = 0;
    for (auto& e : fs::directory_iterator(f.parent_path()))
        if (e.path().filename().string().find("budokai3-backup") != std::string::npos && read_file(e.path()).value_or("") == old) backups++;
    CHECK(backups == 1);
    CHECK(!apply_shortcut_plan(p, "Not There", us, "/", "/d", &err));                                 // the entry vanished meanwhile
    write_file_atomic(f, "damaged");
    CHECK(plan_shortcut(steam, nm, us).kind == ShortcutPlan::Add);
    CHECK(!apply_shortcut_plan(p, nm, us, "/", "/d", &err) && read_file(f).value_or("") == "damaged");  // never written
    // A real list, if one is given (read-only): it must parse, and changing an entry must not disturb the others.
    if (const char* real = std::getenv("B3_TEST_VDF")) {
        const auto data = read_file(real);
        const auto rl = data ? parse_shortcuts(*data) : std::nullopt;
        CHECK(rl && !rl->empty());
        int changed = 0;
        for (size_t i = 0; rl && i < rl->size(); i++) changed += retarget_shortcut(*data, i, nm, us, "/s/", "/d.desktop").has_value();
        CHECK(rl && changed == int(rl->size()));
        std::printf("real list: %zu entries, all re-targeted in memory\n", rl ? rl->size() : 0);
    }
}
static void test_child_env() {
    setenv("LD_PRELOAD", "", 1);
    setenv("LD_LIBRARY_PATH", "/nowhere", 1);
    std::string out;
    CHECK(run_and_wait({"sh", "-c", "echo [${LD_LIBRARY_PATH-unset}]"}, &out) == 0 && out == "[unset]\n");
    unsetenv("LD_PRELOAD");
    unsetenv("LD_LIBRARY_PATH");
}

// An update keeps the dates of files whose contents didn't change, so the build after it compiles only what changed.
static void test_update_dates(const fs::path& tmp) {
    std::string err, out;
    auto put = [](const fs::path& p, const std::string& s) { fs::create_directories(p.parent_path()); std::ofstream(p) << s; };
    const auto old_date = fs::file_time_type::clock::now() - std::chrono::hours(48);
    // 1. The program folder (apply_update).
    const fs::path prog = tmp / "prog", pack = tmp / "pack" / "budokai3-recomp";
    for (const char* f : {"install-engine.sh", "setup.sh", "budokai3-launcher", "gs/same.cpp"}) { put(prog / f, "same"); put(pack / f, "same"); }
    put(prog / "VERSION", "beta-1\n");  put(pack / "VERSION", "beta-1.1\n");
    put(prog / "gs/changed.cpp", "one"); put(pack / "gs/changed.cpp", "two");   // same size, other contents
    put(pack / "gs/new.cpp", "new");     put(prog / "mine.txt", "not in the archive");
    for (const auto& e : fs::recursive_directory_iterator(prog)) if (e.is_regular_file()) fs::last_write_time(e.path(), old_date);
    fs::permissions(pack / "setup.sh", fs::perms::owner_all);
    CHECK(run_and_wait({"tar", "-C", (tmp / "pack").string(), "-cf", (tmp / "u.tar").string(), "budokai3-recomp"}) == 0);
    CHECK(apply_update(tmp / "u.tar", prog, &err));
    const auto kept = fs::last_write_time(prog / "mine.txt");
    CHECK(fs::last_write_time(prog / "gs/same.cpp") == kept);
    CHECK(fs::last_write_time(prog / "gs/changed.cpp") > kept && read_file(prog / "gs/changed.cpp").value_or("") == "two");
    CHECK(read_file(prog / "VERSION").value_or("") == "beta-1.1\n" && fs::exists(prog / "gs/new.cpp"));
    CHECK((fs::status(prog / "setup.sh").permissions() & fs::perms::owner_exec) != fs::perms::none);  // the new permissions still count
    // 2. The patched source tree: install-engine.sh's own swap_patch, taken out of the script.
    const std::string engine = std::string(B3L_REPO_DIR) + "/install-engine.sh";
    const std::string script = R"sh(set -euo pipefail
W="$1"; WORK="$W/work"; T="$WORK/tree"; mkdir -p "$T/d"; info() { echo "$*"; }
eval "$(sed -n '/^swap_patch() {/,/^}/p' "$2")"
g() { git -C "$T" -c user.name=t -c user.email=t -c core.autocrlf=false "$@"; }
g init -q; for f in same changed back later 'd/with space'; do echo base > "$T/$f"; done; g add -A; g commit -qm base
make() { git -C "$T" add -AN .; git -C "$T" diff > "$1"; git -C "$T" reset -q; git -C "$T" checkout -q -- .; rm -f "$T/added"; }
echo v2 > "$T/same"; echo v2 > "$T/d/with space"; echo v2 > "$T/changed"; echo v2 > "$T/later"; echo v1 > "$T/added"; make "$W/new.diff"
echo v2 > "$T/same"; echo v2 > "$T/d/with space"; echo v1 > "$T/changed"; echo v1 > "$T/back"; echo v1 > "$T/added"; make "$W/old.diff"
git -C "$T" apply "$W/old.diff"; find "$T" -name .git -prune -o -type f -exec touch -d '2 days ago' {} +
touch -d '1 day ago' "$W/mark"
mkdir -p "$WORK/before-update"; echo junk > "$WORK/before-update/later"      # left by an interrupted update: must not be used
swap_patch "$T" "$W/new.diff" "$W/old.diff"
for f in same 'd/with space' added changed back later; do [ "$T/$f" -nt "$W/mark" ] && n=new || n=old; echo "$f $(cat "$T/$f") $n"; done
[ ! -e "$WORK/before-update" ] && git -C "$T" apply --reverse --check "$W/new.diff" && echo clean
swap_patch "$T" "$W/new.diff" "$W/new.diff"; [ "$T/same" -nt "$W/mark" ] && echo touched || echo untouched
rm "$T/later"; echo other > "$T/later"; swap_patch "$T" "$W/old.diff" "$W/new.diff"; [ -e "$T" ] && echo there || echo gone
)sh";
    fs::create_directories(tmp / "swap");
    CHECK(run_and_wait({"bash", "-c", script, "swap", (tmp / "swap").string(), engine}, &out) == 0);
    const std::string want = "patches updated in tree: 3 of 5 patched files are unchanged\n"
        "same v2 old\nd/with space v2 old\nadded v1 old\nchanged v2 new\nback base new\nlater v2 new\nclean\nuntouched\n"
        "tree cannot be updated in place: it is downloaded again (your game and saves are not touched)\ngone\n";
    CHECK(out == want);
    if (out != want) std::printf("--- got\n%s--- wanted\n%s", out.c_str(), want.c_str());
}

int main() {
    char tmpl[] = "/tmp/b3launcher-test-XXXXXX";
    const fs::path tmp = mkdtemp(tmpl);
    test_sha();
    test_disc(tmp);
    test_config();
    test_config_beta2();
    test_storage();
    test_uninstall_moved_build();
    test_game_files();
    test_controls();
    test_keep_pitch();
    test_notes_plain();
    test_mods();
    test_engine();
    test_update();
    test_system();
    test_saves_and_paths(tmp);
    test_shortcuts(tmp);
    test_child_env();
    test_update_dates(tmp);
    std::error_code ec;
    fs::remove_all(tmp, ec);
    std::printf("%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}

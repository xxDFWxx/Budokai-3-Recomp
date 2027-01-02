#include "app.h"

#include <sys/stat.h>

#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cmath>

#include "core/saves.h"
#include "core/mods.h"
#include "core/steam.h"
#include "core/util.h"

namespace b3ui {
namespace fs = std::filesystem;
using b3::human_size;

namespace {
constexpr uint64_t kNeedBytes = 12ull * 1000 * 1000 * 1000;  // same as install-engine.sh's NEED_MB
constexpr float kMenuX = 64, kMenuW = 1152;

template <class T>
bool ready(const std::future<T>& f) {
    return f.valid() && f.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
}
int index_of(const std::vector<b3::Choice>& c, const std::string& v) {
    for (size_t i = 0; i < c.size(); i++) if (c[i].value == v) return static_cast<int>(i);
    return 0;
}
// What's still needed: an interrupted install has already used part of it (install-engine.sh counts the same way).
uint64_t need_bytes() {
    const uint64_t used = b3::folder_bytes(b3::work_dir()) + b3::folder_bytes(b3::game_dir() / "disc");
    return used + 2000000000ull >= kNeedBytes ? 2000000000ull : kNeedBytes - used;
}
std::string on_off(bool b) { return b ? "On" : "Off"; }

// Device id of the drive holding p (or its nearest existing parent).
dev_t device_of(fs::path p) {
    std::error_code ec;
    while (!p.empty() && !fs::exists(p, ec)) p = p.parent_path();
    struct stat st{};
    return !p.empty() && ::stat(p.c_str(), &st) == 0 ? st.st_dev : 0;
}
uint64_t free_on(fs::path p) {
    std::error_code ec;
    while (!p.empty() && !fs::exists(p, ec)) p = p.parent_path();
    const auto s = fs::space(p, ec);
    return ec ? 0 : s.available;
}
// CPU and memory from check_system; space per drive (Beta 2: the build files may be on another drive).
b3::SystemCheck full_system_check(const std::string& build_location, const std::string& disc_location) {
    b3::SystemCheck c = b3::check_system(b3::data_dir(), 0);
    if (const std::string p = b3::build_location_problem(build_location, b3::storage_options_here()); !p.empty()) {
        c.space_ok = false;
        c.problems.push_back(p);
    } else {
        const bool same = device_of(b3::work_dir()) == device_of(b3::game_dir());
        const auto s = b3::check_space_split(same, free_on(b3::work_dir()), free_on(b3::game_dir()), b3::folder_bytes(b3::work_dir()),
                                             b3::folder_bytes(b3::game_dir() / "disc"));
        c.free_bytes = free_on(b3::work_dir());
        c.need_bytes = need_bytes();
        if (!s.ok) {
            c.space_ok = false;
            for (const auto& p2 : s.problems) c.problems.push_back(p2);
        }
    }
    // Beta 3: disc files on a drive of their own need their 2.4 GB there (what's already there counts).
    if (const std::string p = b3::disc_location_problem(disc_location, b3::game_files_options(b3::storage_options_here())); !p.empty()) {
        c.space_ok = false;
        c.problems.push_back(p);
    } else if (!disc_location.empty()) {
        const fs::path d = b3::wanted_disc_dir();
        const dev_t dd = device_of(d);
        if (dd != device_of(b3::work_dir()) && dd != device_of(b3::game_dir())) {
            const uint64_t used = b3::folder_bytes(d), need = used >= b3::kDiscFilesBytes ? 0 : b3::kDiscFilesBytes - used;
            if (free_on(d) < need) {
                c.space_ok = false;
                c.problems.push_back("Not enough free space for the game files: " + b3::human_size(free_on(d)) + " free on " +
                                     d.parent_path().string() + ", they need about " + b3::human_size(need) +
                                     ". Free some space there, or choose another place in Settings > Game files.");
            }
        }
    }
    c.ok = c.cpu_ok && c.space_ok && c.memory_ok;
    return c;
}
}  // namespace

// ---------------------------------------------------------------- setup and helpers
void App::begin() {
    cfg_ = b3::load_launcher_config();
    b3::set_build_location(cfg_.build_location);
    // Beta 3: if the disc files were moved but the setting was lost (launcher.ini deleted), follow where they really are,
    // so the next update doesn't carry them back without being asked.
    if (cfg_.disc_location.empty()) {
        const fs::path now = b3::disc_files_dir();
        if (now != b3::game_dir() / "disc" && now.filename() == "budokai3-recomp-disc") { cfg_.disc_location = now.parent_path().string(); save_cfg(); }
    }
    b3::set_disc_location(cfg_.disc_location);
    pic_ = b3::load_picture_settings(b3::game_dir() / "settings.txt");
    if (cfg_.rebuild_pending) {  // program files were just replaced by an update
        start_install(true);
        return;
    }
    if (!b3::game_installed()) {
        go(cfg_.install_in_progress ? Screen::ResumeAsk : Screen::Welcome);
        return;
    }
    if (cfg_.check_updates) upd_.start(b3::program_version());
    if (installed_version() != b3::program_version() && b3::program_version() != "dev") {
        banner_ = "These program files are " + b3::program_version() + ", but the game was built with " +
                  installed_version() + ". Choose \"Finish updating\" to rebuild.";
        go(Screen::Start);
        return;
    }
    go(cfg_.always_show_screen ? Screen::Start : Screen::Splash);
}

std::string App::installed_version() const {
    auto t = b3::read_file(b3::game_dir() / ".installed", 4096).value_or("");
    for (const auto& l : b3::split_lines(t))
        if (b3::starts_with(l, "version=")) return b3::trim(l.substr(8));
    return "";
}

void App::go(Screen s, int sel) {
    screen_ = s;
    sel_ = sel;
    screen_t0_ = GetTime();
    ui_.consume();
}

void App::dialog(Dialog d) {
    dialog_ = std::move(d);
    ui_.consume();
}

void App::message(const std::string& title, const std::string& body, std::function<void()> then) {
    Dialog d;
    d.title = title;
    d.body = body;
    d.buttons = {"OK"};
    d.on_choice = [then](int) { if (then) then(); };
    dialog(std::move(d));
}

void App::save_cfg() {
    if (!b3::save_launcher_config(cfg_))
        message("Couldn't save settings", "Writing " + b3::launcher_config_path().string() + " failed. Is the drive full?");
}

bool App::on_close_request() {
    if (run_.running()) {
        Dialog d;
        d.title = "Stop the install?";
        d.body = "Finished parts are kept. Next time you start, the install carries on from where it stopped.";
        d.buttons = {"Keep going", "Stop and quit"};
        d.on_choice = [this](int i) { if (i == 1) { run_.cancel(); quit_ = true; } };
        dialog(std::move(d));
        return false;
    }
    if (dl_.running()) dl_.cancel();
    return true;
}

void App::play() {
    if (!pic_.widescreen.empty()) b3::save_picture_settings(b3::game_dir() / "settings.txt", pic_);
    launch_ = true;
}

void App::restart_self() {
    // Start the (new) launcher in place of this one, with the same arguments.
    std::vector<char*> args;
    for (auto& a : argv_) args.push_back(a.data());
    args.push_back(nullptr);
    CloseWindow();
    execv("/proc/self/exe", args.data());
    _exit(1);
}

void App::debug_screen(const std::string& name) {
    b3::FoundIso a{"/home/deck/Downloads/Dragon Ball Z - Budokai 3 (USA) (Greatest Hits).iso", 2493000000ull, 2};
    b3::FoundIso b{"/run/media/deck/SDCARD/budokai3.iso", 2493000000ull, 1};
    disc_.path = a.path;
    disc_.verdict = b3::DiscVerdict::OtherRegion;
    disc_.message = "This disc is SLES_517.71 (Europe). This release supports the USA Greatest Hits disc (SLUS-20998) only.";
    sys_.free_bytes = 412000000000ull;
    sys_.need_bytes = kNeedBytes;
    sys_.problems = {"Not enough free space: 6.2 GB free, the build needs about 12.0 GB. Free 5.8 GB and try again."};
    pic_.widescreen = "16:10";
    pic_.upscale = 2;
    b3::ReleaseInfo r;
    r.tag = "beta-1";
    r.name = "Beta 1";
    r.archive_size = 104857600;
    r.notes = "The launcher: set up and play without a terminal.\n- Picture settings and save backups in one place\n- Updates are offered, never forced";
    rel_ = r;
    if (name == "welcome") go(Screen::Welcome);
    else if (name == "find") { isos_ = {a, b}; go(Screen::FindDisc); }
    else if (name == "find-empty") go(Screen::FindDisc);
    else if (name == "disc-result") go(Screen::DiscResult);
    else if (name == "system") go(Screen::SystemProblems);
    else if (name == "shape") go(Screen::PickShape, 1);
    else if (name == "res") go(Screen::PickRes, 1);
    else if (name == "confirm") go(Screen::Confirm);
    else if (name == "start") go(Screen::Start);
    else if (name == "settings") go(Screen::Settings);
    else if (name == "options") go(Screen::GameOptions);
    else if (name == "options-end") go(Screen::GameOptions, 10);
    else if (name == "controls") go(Screen::Controls);
    else if (name == "controls-changed" || name == "controls-keys" || name == "controls-capture") {
        b3::step_button(pic_, 4, 2);   // Cross gives Square
        b3::step_button(pic_, 6, -2);  // Square gives Cross
        b3::set_keys(pic_, 4, "j");
        if (name == "controls-changed") go(Screen::Controls, 4);
        else if (name == "controls-keys") go(Screen::Controls, 20);
        else { go(Screen::Controls, 20); controls_capture_ = 4; }
    }
    else if (name == "settings-controls") go(Screen::Settings, settings_row("controls"));
    else if (name == "buildloc") go(Screen::BuildLocation);
    else if (name == "gamefiles") go(Screen::GameFiles);
    else if (name == "gamefiles-sd" || name == "settings-gamefiles" || name == "confirm-gamefiles") {
        cfg_.disc_location = "/run/media/deck/SDCARD/budokai3.iso";  // the made-up card of the demo disc list
        cfg_.disc_location.resize(cfg_.disc_location.rfind('/'));
        b3::set_disc_location(cfg_.disc_location);
        if (name == "gamefiles-sd") go(Screen::GameFiles, 1);
        else if (name == "settings-gamefiles") go(Screen::Settings, settings_row("gamefiles"));
        else go(Screen::Confirm, 2);
    }
    else if (name == "mods") go(Screen::Mods);
    else if (name == "update") go(Screen::UpdateOffer);
    else if (name == "saves") go(Screen::Saves);
    else if (name == "help") go(Screen::Help);
    else if (name == "done") go(Screen::Done);
    else if (name == "splash") go(Screen::Splash);
    else if (name == "steam") go(Screen::AddToSteam);
    else if (name == "steam-reuse") {
        steam_plan_.kind = b3::ShortcutPlan::Reuse;
        steam_plan_.old_name = "Budokai 3 (recomp)";
        steam_plan_.old_exe = "/home/deck/budokai3-recomp/game/run.sh";
        go(Screen::AddToSteam);
    }
    else if (name == "import") { go(Screen::Saves, 2); offer_alpha_import(true, nullptr); }
    else if (name == "installing") { cfg_.disc_path.clear(); start_install(false); }
    else if (name == "failed") { cfg_.disc_path = "fail"; start_install(false); }
    else if (name == "uninstall") {
        go(Screen::Settings, settings_row("uninstall"));
        Dialog d;
        d.title = "Uninstall?";
        d.body = "This removes the built game, its logs and the build files. Your disc image is never touched.";
        d.buttons = {"Uninstall, keep my saves", "Uninstall and delete my saves too", "Cancel"};
        dialog(std::move(d));
    }
}

// ---------------------------------------------------------------- frame
void App::frame() {
    if (scanning_ && ready(scan_)) { isos_ = scan_.get(); scanning_ = false; }
    upd_.update();
    if (run_.running()) {
        run_.update();
        if (!run_.running()) finish_install();
    }
    if (dl_.running()) {
        dl_.update();
        if (!dl_.running()) {
            if (dl_.succeeded()) apply_downloaded_update();
            else message("Update not downloaded", dl_.error(), [this] { go(Screen::Start); });
        }
    }
    const bool modal = dialog_.has_value();
    const Input input = ui_.in();
    if (modal) ui_.consume();  // the screen underneath gets no input
    switch (screen_) {
        case Screen::Splash: draw_splash(); break;
        case Screen::Welcome: draw_welcome(); break;
        case Screen::ResumeAsk: draw_resume(); break;
        case Screen::FindDisc: draw_find(); break;
        case Screen::Browse: draw_browse(); break;
        case Screen::Checking: draw_checking(); break;
        case Screen::DiscResult: draw_disc_result(); break;
        case Screen::SystemProblems: draw_system(); break;
        case Screen::PickShape: draw_pick(true); break;
        case Screen::PickRes: draw_pick(false); break;
        case Screen::Confirm: draw_confirm(); break;
        case Screen::Installing: draw_installing(); break;
        case Screen::InstallFailed: draw_failed(); break;
        case Screen::AddToSteam: draw_add_to_steam(); break;
        case Screen::Done: draw_done(); break;
        case Screen::Start: draw_start(); break;
        case Screen::Settings: draw_settings(); break;
        case Screen::GameOptions: draw_game_options(); break;
        case Screen::Controls: draw_controls(); break;
        case Screen::BuildLocation: draw_build_location(); break;
        case Screen::GameFiles: draw_game_files(); break;
        case Screen::Mods: draw_mods(); break;
        case Screen::UpdateOffer: draw_update_offer(); break;
        case Screen::Downloading: draw_downloading(); break;
        case Screen::Saves: draw_saves(); break;
        case Screen::RestoreList: draw_restore(); break;
        case Screen::Help: draw_help(); break;
        case Screen::Removed: draw_removed(); break;
    }
    if (modal && dialog_) {
        ui_.set_input(input);
        draw_dialog();
    }
}

void App::draw_dialog() {
    DrawRectangle(0, 0, kW, kH, Color{0, 0, 0, 170});
    Dialog& d = *dialog_;
    const float w = 860, x = (kW - w) / 2;
    const auto lines = ui_.wrap(d.body, w - 96, 26);
    const float body_h = lines.size() * 26 * 1.3f;
    const float h = 150 + body_h + d.buttons.size() * 70;
    const float y = (kH - h) / 2;
    DrawRectangleRounded({x, y, w, h}, 0.06f, 8, col::panel);
    DrawRectangleRounded({x, y, w, 6}, 0.5f, 4, col::accent);
    ui_.text(d.title, x + 48, y + 36, 36, col::text);
    ui_.text_wrapped(d.body, x + 48, y + 92, w - 96, 26, col::text);
    std::vector<Ui::Item> items;
    for (const auto& b : d.buttons) items.push_back({b});
    int sel = d.sel;
    auto act = ui_.menu(items, &sel, x + 48, y + 120 + body_h, w - 96, d.buttons.size() * 70.0f, 70);
    d.sel = sel;
    int chosen = -1;
    if (act == Ui::Act::Activate) chosen = sel;
    if (ui_.in().back) chosen = d.cancel >= 0 ? d.cancel : static_cast<int>(d.buttons.size()) - 1;
    ui_.prompts({{"A", "Choose"}, {"B", "Cancel"}});
    if (chosen >= 0) {
        auto cb = d.on_choice;
        dialog_.reset();
        ui_.consume();
        if (cb) cb(chosen);
    }
}

// ---------------------------------------------------------------- first run
// 2.5 s (1.2 was easy to miss in the Beta 1 check): long enough to read the line and hold Select.
constexpr double kSplashSeconds = 2.5;
void App::draw_splash() {
    const double t = GetTime() - screen_t0_;
    ui_.text_center("Budokai 3 (Recomp)", kW / 2.0f, 300, 56, col::text);
    ui_.text_center("Starting...", kW / 2.0f, 380, 30, col::muted);
    ui_.text_center("Hold Select (or B) for options", kW / 2.0f, 470, 26, col::accent);
    ui_.progress_bar(kW / 2.0f - 200, 430, 400, 8, std::min(1.0, t / kSplashSeconds));
    if (ui_.in().options_held) { go(Screen::Start); return; }
    const bool check_done = !cfg_.check_updates || upd_.finished();
    if (t >= kSplashSeconds && (check_done || t >= 3.0)) {
        if (upd_.result() && b3::should_offer(cfg_, *upd_.result(), b3::unix_now())) {
            rel_ = upd_.result();
            offer_from_splash_ = true;
            go(Screen::UpdateOffer);
            return;
        }
        play();
    }
}

void App::draw_welcome() {
    ui_.header("Budokai 3 (Recomp)", "A native port of Dragon Ball Z: Budokai 3, built on this machine from your own disc");
    ui_.text_wrapped(
        "Setup turns your disc image into a game that runs natively on this machine. You'll need:\n"
        "  - a disc image (.iso) of the USA Greatest Hits release, made from your own disc\n"
        "  - about 12 GB of free space\n"
        "  - 60 to 90 minutes on a Steam Deck. Keep it plugged in; you can leave it running.\n\n"
        "Nothing from the game comes with this program, and it never downloads the game. Your disc image is only read, never changed.",
        kMenuX, 170, kMenuW, 28, col::text);
    std::vector<Ui::Item> items = {{"Continue"}, {"Quit"}};
    auto a = ui_.menu(items, &sel_, kMenuX, 560, 520, 150);
    if (a == Ui::Act::Activate) {
        if (sel_ == 0) { start_scan(); go(Screen::FindDisc); }
        else quit_ = true;
    } else if (ui_.in().back) quit_ = true;
    ui_.prompts({{"A", "Select"}, {"B", "Quit"}});
}

void App::draw_resume() {
    ui_.header("Finish setting up?", "The last install didn't finish");
    ui_.text_wrapped("Finished parts were kept, so it carries on from where it stopped." +
                         (cfg_.disc_path.empty() ? std::string() : "\n\nDisc image: " + cfg_.disc_path),
                     kMenuX, 170, kMenuW, 28, col::text);
    std::vector<Ui::Item> items = {{"Resume the install"}, {"Choose a different disc image"}, {"Quit"}};
    auto a = ui_.menu(items, &sel_, kMenuX, 420, 620, 220);
    if (a == Ui::Act::Activate) {
        if (sel_ == 0) start_install(false);
        else if (sel_ == 1) { start_scan(); go(Screen::FindDisc); }
        else quit_ = true;
    } else if (ui_.in().back) quit_ = true;
    ui_.prompts({{"A", "Select"}, {"B", "Quit"}});
}

void App::start_scan() {
    scanning_ = true;
    isos_.clear();
    scan_ = std::async(std::launch::async, [] { return b3::scan_for_isos(b3::default_scan_roots()); });
}

void App::start_check(const fs::path& p) {
    check_ = std::async(std::launch::async, [p] { return fs::is_directory(p) ? b3::check_disc_folder(p) : b3::check_disc(p); });
    go(Screen::Checking);
}

void App::draw_find() {
    ui_.header("Find your disc image", "Budokai 3, USA Greatest Hits (.iso)");
    if (scanning_) {
        ui_.spinner(kW / 2.0f, 360, 34);
        ui_.text_center("Looking in Downloads, Games, your home folder and SD cards...", kW / 2.0f, 420, 26, col::muted);
        if (ui_.in().back) go(Screen::Welcome);
        ui_.prompts({{"B", "Back"}});
        return;
    }
    std::vector<Ui::Item> items;
    for (const auto& f : isos_)
        items.push_back({f.path.filename().string(), human_size(f.size_bytes), false, true, f.path.parent_path().string()});
    const int n_iso = static_cast<int>(items.size());
    items.push_back({"Browse for the disc image...", "", false, true, "Pick a folder yourself"});
    items.push_back({"Search again"});
    items.push_back({"Back"});
    float y = 160;
    if (n_iso == 0) {
        ui_.text_wrapped("No disc images found. Copy your .iso to Downloads (or an SD card) and choose Search again, or Browse to it.",
                         kMenuX, y, kMenuW, 26, col::muted);
        y += 80;
    }
    auto a = ui_.menu(items, &sel_, kMenuX, y, kMenuW, kH - 100 - y, 84);
    if (a == Ui::Act::Activate) {
        if (sel_ < n_iso) start_check(isos_[sel_].path);
        else if (sel_ == n_iso) enter_browse(b3::home_dir());
        else if (sel_ == n_iso + 1) start_scan();
        else go(Screen::Welcome);
    } else if (ui_.in().back) go(Screen::Welcome);
    ui_.prompts({{"A", "Select"}, {"B", "Back"}});
}

void App::enter_browse(const fs::path& dir) {
    browse_dir_ = dir;
    browse_.clear();
    std::error_code ec;
    std::vector<BrowseEntry> dirs, files;
    for (auto& e : fs::directory_iterator(dir, fs::directory_options::skip_permission_denied, ec)) {
        const std::string n = e.path().filename().string();
        if (n.empty() || n[0] == '.') continue;
        if (e.is_directory(ec)) dirs.push_back({n, e.path(), true, 0});
        else if (e.is_regular_file(ec) && b3::ends_with(b3::lower(n), ".iso")) files.push_back({n, e.path(), false, e.file_size(ec)});
        if (dirs.size() + files.size() > 800) break;
    }
    auto by_name = [](const BrowseEntry& a, const BrowseEntry& b) { return b3::lower(a.name) < b3::lower(b.name); };
    std::sort(dirs.begin(), dirs.end(), by_name);
    std::sort(files.begin(), files.end(), by_name);
    if (dir.has_parent_path() && dir != dir.root_path()) browse_.push_back({".. (up one folder)", dir.parent_path(), true, 0});
    browse_.insert(browse_.end(), files.begin(), files.end());  // disc images first: that's what the player wants
    browse_.insert(browse_.end(), dirs.begin(), dirs.end());
    go(Screen::Browse);
}

void App::draw_browse() {
    ui_.header("Browse", browse_dir_.string());
    std::vector<Ui::Item> items;
    for (const auto& e : browse_)
        items.push_back({e.dir ? e.name + "/" : e.name, e.dir ? "" : human_size(e.size)});
    if (items.empty()) items.push_back({"(no folders or .iso files here)", "", false, false});
    std::vector<std::pair<std::string, std::string>> p = {{"A", "Open"}, {"B", "Back"}};
    ui_.text("Quick jumps: X = SD cards and drives", kMenuX, 140, 22, col::muted);
    auto a = ui_.menu(items, &sel_, kMenuX, 180, kMenuW, kH - 270, 60);
    if (a == Ui::Act::Activate && sel_ < static_cast<int>(browse_.size())) {
        const auto e = browse_[sel_];
        if (e.dir) enter_browse(e.path);
        else start_check(e.path);
    } else if (ui_.in().alt) {
        enter_browse(fs::exists("/run/media") ? fs::path("/run/media") : b3::home_dir());
    } else if (ui_.in().back) {
        go(Screen::FindDisc);
    }
    ui_.prompts({{"A", "Open"}, {"X", "Drives"}, {"B", "Back"}});
}

void App::draw_checking() {
    ui_.header("Checking the disc image", "");
    ui_.spinner(kW / 2.0f, 360, 34);
    ui_.text_center("Reading the game program and checking its version (the image is only read)", kW / 2.0f, 420, 26, col::muted);
    if (!ready(check_)) return;
    disc_ = check_.get();
    if (disc_.verdict != b3::DiscVerdict::Supported) { go(Screen::DiscResult); return; }
    sys_ = full_system_check(cfg_.build_location, cfg_.disc_location);
    if (!sys_.ok) { go(Screen::SystemProblems); return; }
    go(Screen::PickShape, index_of(b3::widescreen_choices(), pic_.widescreen));
}

void App::draw_disc_result() {
    ui_.header("This disc image can't be used", disc_.path.filename().string());
    ui_.text_wrapped(disc_.message, kMenuX, 170, kMenuW, 30, col::bad);
    std::vector<Ui::Item> items = {{"Choose another disc image"}, {"Quit"}};
    auto a = ui_.menu(items, &sel_, kMenuX, 420, 620, 150);
    if (a == Ui::Act::Activate) {
        if (sel_ == 0) go(Screen::FindDisc);
        else quit_ = true;
    } else if (ui_.in().back) go(Screen::FindDisc);
    ui_.prompts({{"A", "Select"}, {"B", "Back"}});
}

void App::draw_system() {
    ui_.header("This machine isn't ready yet", "");
    float y = 170;
    for (const auto& p : sys_.problems) y += ui_.text_wrapped("- " + p, kMenuX, y, kMenuW, 28, col::bad) + 12;
    std::vector<Ui::Item> items = {{"Check again"}, {"Choose where the build files go", build_location_label()}, {"Back"}};
    auto a = ui_.menu(items, &sel_, kMenuX, std::max(y + 30, 420.0f), 820, 210);
    if (a == Ui::Act::Activate) {
        if (sel_ == 0) {
            sys_ = full_system_check(cfg_.build_location, cfg_.disc_location);
            if (sys_.ok) go(Screen::PickShape, index_of(b3::widescreen_choices(), pic_.widescreen));
        } else if (sel_ == 1) {
            build_location_back_ = Screen::SystemProblems;
            go(Screen::BuildLocation);
        } else go(Screen::FindDisc);
    } else if (ui_.in().back) go(Screen::FindDisc);
    ui_.prompts({{"A", "Select"}, {"B", "Back"}});
}

void App::draw_pick(bool shape) {
    const auto& choices = shape ? b3::widescreen_choices() : b3::upscale_choices();
    ui_.header(shape ? "Picture shape" : "Resolution",
               shape ? "You can change this later in Settings" : "Higher is sharper; you can change this later in Settings");
    std::vector<Ui::Item> items;
    for (const auto& c : choices) items.push_back({c.label, "", false, true, c.detail});
    auto a = ui_.menu(items, &sel_, kMenuX, 170, 860, kH - 280, 84);
    if (a == Ui::Act::Activate) {
        if (shape) { pic_.widescreen = choices[sel_].value; go(Screen::PickRes, pic_.upscale - 1); }
        else { pic_.upscale = sel_ + 1; go(Screen::Confirm); }
    } else if (ui_.in().back) {
        if (shape) go(Screen::FindDisc);
        else go(Screen::PickShape, index_of(b3::widescreen_choices(), pic_.widescreen));
    }
    ui_.prompts({{"A", "Select"}, {"B", "Back"}});
}

void App::draw_confirm() {
    // Beta 2: where the build files go can be chosen here too, so a first install doesn't need Settings (which only
    // exists after installing). Re-check now and then: the choice or the free space may have changed.
    static int frames = 0;
    if (frames++ % 120 == 0) {
        std::error_code ec;
        fs::create_directories(b3::game_dir(), ec);  // so the free-space checks measure the right drive
        sys_ = full_system_check(cfg_.build_location, cfg_.disc_location);
    }
    ui_.header("Ready to build", "");
    const bool same_drive = device_of(b3::work_dir()) == device_of(b3::game_dir());
    // Beta 3: game files on a drive of their own take their 2.4 GB off internal storage's share.
    const dev_t disc_dev = device_of(b3::wanted_disc_dir());
    const bool disc_apart = !cfg_.disc_location.empty() && disc_dev != device_of(b3::game_dir()) && disc_dev != device_of(b3::work_dir());
    std::string space_line;
    if (same_drive && !disc_apart) {
        space_line = "Free space: " + human_size(sys_.free_bytes) + " (needs about " + human_size(sys_.need_bytes) + ")";
    } else {
        const uint64_t internal_need = disc_apart ? b3::kGameFilesBytes - b3::kDiscFilesBytes : b3::kGameFilesBytes;
        space_line = "Free space: ";
        if (!same_drive)
            space_line += human_size(free_on(b3::work_dir())) + " on the build drive (needs " + human_size(b3::kBuildFilesBytes) + "), ";
        space_line += human_size(free_on(b3::game_dir())) + " internal (needs " +
                      human_size(same_drive ? b3::kBuildFilesBytes + internal_need : internal_need) + ")";
        if (disc_apart)
            space_line += ", " + human_size(free_on(b3::wanted_disc_dir())) + " for the game files (needs " +
                          human_size(b3::kDiscFilesBytes) + ")";
    }
    std::string body = "Disc image: " + disc_.path.string() + "\n" +
                       "Picture: " + pic_.widescreen + ", " + std::to_string(pic_.upscale) + "x\n" +
                       "Build files: " + build_location_label() + "     Game files: " + disc_location_label() + "\n" +
                       space_line + "\n\n" +
                       "This takes 60 to 90 minutes on a Steam Deck. Keep it plugged in. If it's interrupted, it carries on "
                       "from where it stopped next time.";
    ui_.text_wrapped(body, kMenuX, 150, kMenuW, 28, col::text);
    std::vector<Ui::Item> items = {{"Start building"},
                                   {"Choose where the build files go", "", false, true,
                                    "About 8 GB. The game and your saves stay on internal storage"},
                                   {"Choose where the game files go", "", false, true,
                                    "The disc files, about 2.4 GB. Your saves stay on internal storage"},
                                   {"Back"}};
    auto a = ui_.menu(items, &sel_, kMenuX, 440, 820, 280);
    if (a == Ui::Act::Activate) {
        if (sel_ == 0) {
            sys_ = full_system_check(cfg_.build_location, cfg_.disc_location);
            if (!sys_.ok) { frames = 0; go(Screen::SystemProblems); return; }
            cfg_.disc_path = disc_.path.string();
            start_install(false);
        } else if (sel_ == 1) {
            frames = 0;
            build_location_back_ = Screen::Confirm;
            go(Screen::BuildLocation);
        } else if (sel_ == 2) {
            frames = 0;
            game_files_back_ = Screen::Confirm;
            go(Screen::GameFiles);
        } else { frames = 0; go(Screen::PickRes, pic_.upscale - 1); }
    } else if (ui_.in().back) { frames = 0; go(Screen::PickRes, pic_.upscale - 1); }
    ui_.prompts({{"A", "Select"}, {"B", "Back"}});
}

// ---------------------------------------------------------------- install
void App::start_install(bool is_update) {
    install_is_update_ = is_update;
    // Beta 2: never build into a drive that isn't plugged in (it would become an empty folder under /run/media).
    if (const std::string p = b3::build_location_problem(cfg_.build_location, b3::storage_options_here()); !p.empty()) {
        message("Build files drive not available", p, [this] { go(Screen::Start); });
        return;
    }
    if (const std::string p = b3::disc_location_problem(cfg_.disc_location, b3::game_files_options(b3::storage_options_here())); !p.empty()) {
        message("Game files drive not available", p, [this] { go(Screen::Start); });
        return;
    }
    std::error_code ec;
    fs::create_directories(b3::game_dir(), ec);
    // The launcher asked the picture questions; the setup script keeps an existing settings.txt.
    b3::save_picture_settings(b3::game_dir() / "settings.txt", pic_);
    // Saves first, every time the game is rebuilt over an existing install.
    if (b3::cards_have_data()) {
        std::string err;
        if (!b3::backup_saves(is_update ? "before-update" : "before-install", nullptr, &err)) {
            message("Saves not backed up", err + "\nNothing was changed.", [this] { go(Screen::Start); });
            return;
        }
    }
    fs::path disc = is_update ? fs::path() : fs::path(cfg_.disc_path);
    if (!disc.empty() && !fs::exists(disc, ec)) disc.clear();  // the setup script then uses the extracted game/disc
    std::string err;
    if (!run_.start(b3::program_dir(), disc, b3::game_dir(), cfg_.debug_mode, &err)) {
        message("Couldn't start the install", err, [this] { go(Screen::Welcome); });
        return;
    }
    cfg_.install_in_progress = true;
    save_cfg();
    go(Screen::Installing);
}

void App::finish_install() {
    if (run_.succeeded()) {
        cfg_.install_in_progress = false;
        if (install_is_update_) cfg_.rebuild_pending = false;
        save_cfg();
        done_title_ = install_is_update_ ? "Updated to " + b3::program_version() : "Ready to play";
        auto next = [this] {
            steam_plan_ = b3::steam_plan();
            if (!install_is_update_ && !b3::started_from_steam() && steam_plan_.kind != b3::ShortcutPlan::AlreadyThere) go(Screen::AddToSteam);
            else go(Screen::Done);
        };
        if (!install_is_update_ && !b3::cards_have_data()) offer_alpha_import(false, next);
        else next();
    } else {
        go(Screen::InstallFailed);
    }
}

void App::draw_installing() {
    // Drawing slowly here leaves the processor and the heat budget to the compiler. Asked for every frame; any other screen runs at 60.
    ui_.slow_frames();
    const auto& p = run_.progress();
    ui_.header(install_is_update_ ? "Updating" : "Building the game", "Keep the Deck plugged in. You can leave this running.");
    const double f = b3::install_fraction(p);
    ui_.progress_bar(kMenuX, 220, kMenuW, 28, f);
    ui_.text(std::to_string(static_cast<int>(f * 100)) + "%", kMenuX, 262, 36, col::accent);
    ui_.text(b3::install_status_line(p), kMenuX, 320, 30, col::text);
    if (p.step > 0)
        ui_.text("Step " + std::to_string(p.step) + " of " + std::to_string(p.steps) + ": " + p.step_text, kMenuX, 366, 24, col::muted);
    std::string times = "Time so far: " + b3::human_duration(run_.elapsed_s());
    const double eta = run_.eta_s();
    times += eta >= 0 ? "    About " + b3::human_duration(eta) + " left" : "    Working out how long it will take...";
    ui_.text(times, kMenuX, 410, 24, col::muted);
    // the last lines of output, small, so it's visibly alive
    float y = 480;
    const auto& r = p.recent;
    for (size_t i = r.size() > 6 ? r.size() - 6 : 0; i < r.size(); i++) {
        std::string l = r[i];
        if (l.size() > 110) l = l.substr(0, 107) + "...";
        ui_.text(l, kMenuX, y, 20, Color{110, 116, 130, 255});
        y += 28;
    }
    if (ui_.in().back) on_close_request();
    ui_.prompts({{"B", "Stop"}});
}

void App::draw_failed() {
    const auto& p = run_.progress();
    ui_.header(run_.cancelled() ? "Install stopped" : "The install stopped", "Nothing was deleted. Finished parts are kept.");
    float y = 160;
    std::string err = p.error.empty() ? "Something went wrong." : p.error;
    err[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(err[0])));
    y += ui_.text_wrapped(err, kMenuX, y, kMenuW, 28, col::bad, 3) + 8;
    for (const auto& h : p.hints) y += ui_.text_wrapped("- " + h, kMenuX, y, kMenuW, 24, col::text, 2);
    y += 12;
    const auto& r = p.recent;
    for (size_t i = r.size() > 5 ? r.size() - 5 : 0; i < r.size(); i++) {
        std::string l = r[i];
        if (l.size() > 110) l = l.substr(0, 107) + "...";
        ui_.text(l, kMenuX, y, 20, col::muted);
        y += 26;
    }
    std::vector<Ui::Item> items = {{"Try again", "", false, true, "Carries on from where it stopped"},
                                   {"Copy the log to the Desktop", "", false, true, "For a bug report"},
                                   {"Quit"}};
    auto a = ui_.menu(items, &sel_, kMenuX, std::max(y + 16, 470.0f), 700, kH - 80 - std::max(y + 16, 470.0f), 76);
    if (a == Ui::Act::Activate) {
        if (sel_ == 0) start_install(install_is_update_);
        else if (sel_ == 1) {
            fs::path out;
            std::string err;
            if (b3::copy_logs_to_desktop(&out, &err)) message("Log copied", "Saved to " + out.string() + "\n\nAttach it to a bug report at " + b3::kIssuesPage);
            else message("No log copied", err);
        } else quit_ = true;
    }
    ui_.prompts({{"A", "Select"}});
}

void App::draw_add_to_steam() {
    const bool reuse = steam_plan_.kind == b3::ShortcutPlan::Reuse;
    ui_.header(reuse ? "Update your Steam shortcut?" : "Add to Steam?", "So you can start it from Game Mode");
    if (steam_job_.valid()) {
        ui_.spinner(kW / 2.0f, 360, 34);
        ui_.text_center(reuse ? "Closing Steam, changing the shortcut and opening Steam again..." : "Adding it to Steam...", kW / 2.0f, 420, 26, col::muted);
        if (!ready(steam_job_)) return;
        const std::string err = steam_job_.get();
        if (err.empty()) message(reuse ? "Updated" : "Added", reuse ? "Your Steam shortcut now starts this version." : "It's in your Steam library (under Non-Steam).", [this] { go(Screen::Done); });
        else message(reuse ? "Shortcut" : "Add it by hand", err, [this] { go(Screen::Done); });
        return;
    }
    if (reuse)
        ui_.text_wrapped("Your Steam library already has \"" + steam_plan_.old_name + "\", which starts:\n" + steam_plan_.old_exe +
                             "\n\nIt can start this version instead, so you don't get two. Its artwork and settings stay, and the old "
                             "version's folder isn't changed. Steam closes and opens again to do this.",
                         kMenuX, 170, kMenuW, 28, col::text);
    else
        ui_.text_wrapped(std::string("This adds \"") + b3::kSteamName + "\" to your Steam library as a non-Steam game.",
                         kMenuX, 170, kMenuW, 28, col::text);
    std::vector<Ui::Item> items = {{reuse ? "Update the shortcut" : "Add to Steam"}, {"Skip"}};
    auto a = ui_.menu(items, &sel_, kMenuX, reuse ? 460 : 300, 620, 150);
    if (a == Ui::Act::Activate) {
        if (sel_ == 0)
            steam_job_ = std::async(std::launch::async, [plan = steam_plan_] {
                std::string err;
                return b3::add_to_steam(plan, &err) ? std::string() : (err.empty() ? std::string("Something went wrong.") : err);
            });
        else go(Screen::Done);
    }
    ui_.prompts({{"A", "Select"}});
}

void App::draw_done() {
    ui_.header(done_title_.empty() ? "Ready to play" : done_title_, "");
    ui_.text_wrapped("From now on, starting it goes straight into the game. Hold Select (or B) while it starts to come back here "
                     "for settings, updates and save backups.\n\n"
                     "Want artwork in your Steam library? Most players use SteamGridDB (the Decky Loader plugin of the same name).",
                     kMenuX, 170, kMenuW, 28, col::text);
    std::vector<Ui::Item> items = {{"Play"}, {"Go to the start screen"}};
    auto a = ui_.menu(items, &sel_, kMenuX, 460, 620, 150);
    if (a == Ui::Act::Activate) {
        if (sel_ == 0) play();
        else go(Screen::Start);
    }
    ui_.prompts({{"A", "Select"}});
}

void App::offer_alpha_import(bool ask_when_none, std::function<void()> then) {
    const auto found = b3::find_alpha_installs();
    if (found.empty()) {
        if (ask_when_none)
            message("No older install found", "Looked in your home folder, Downloads, Desktop, Games and SD cards for an "
                    "alpha install with saves (a folder with game/disc/mc0 in it).", then);
        else if (then) then();
        return;
    }
    Dialog d;
    d.title = "Bring your saves across?";
    d.body = "Found saves from an earlier version in:\n" + found[0].parent_path().string() +
             (found.size() > 1 ? "\n(" + std::to_string(found.size() - 1) + " more found; this is the first)" : "") +
             "\n\nCopy them here? The old folder isn't changed, and any saves already here are backed up first.";
    d.buttons = {"Copy my saves", "Not now"};
    d.on_choice = [this, found, then](int i) {
        if (i != 0) { if (then) then(); return; }
        std::string err;
        if (b3::import_alpha_saves(found[0], &err)) message("Saves copied", "Your saves from the earlier version are here now.", then);
        else message("Saves not copied", err, then);
    };
    dialog(std::move(d));
}

// ---------------------------------------------------------------- start screen and menus
void App::draw_start() {
    const std::string ver = b3::program_version();
    ui_.header("Budokai 3 (Recomp)", "Version " + ver + (installed_version().empty() ? "" : "  -  game built with " + installed_version()));
    float y = 160;
    if (!banner_.empty()) y += ui_.text_wrapped(banner_, kMenuX, y, kMenuW, 24, col::accent, 2) + 12;
    const bool needs_rebuild = !banner_.empty();
    std::string upd_label = "Check for updates";
    if (upd_.running()) upd_label = "Checking for updates...";
    else if (upd_.result()) upd_label = "Update available: " + upd_.result()->name;
    std::vector<Ui::Item> items;
    if (needs_rebuild) items.push_back({"Finish updating", "", false, true, "Rebuilds the game with these program files"});
    items.push_back({"Play", "", false, b3::game_installed() && !needs_rebuild});
    items.push_back({"Settings"});
    items.push_back({upd_label, "", false, !upd_.running()});
    items.push_back({"Saves"});
    items.push_back({"Help and logs"});
    items.push_back({"Quit"});
    const int off = needs_rebuild ? 1 : 0;
    auto a = ui_.menu(items, &sel_, kMenuX, y + 10, 700, kH - 90 - y, 76);
    if (a == Ui::Act::Activate) {
        const int i = sel_ - off;
        if (needs_rebuild && sel_ == 0) { banner_.clear(); start_install(true); }
        else if (i == 0) play();
        else if (i == 1) go(Screen::Settings);
        else if (i == 2) {
            if (upd_.result()) { rel_ = upd_.result(); offer_from_splash_ = false; go(Screen::UpdateOffer); }
            else {
                upd_.start(b3::program_version());
                // the answer arrives in a moment; the label changes
            }
        } else if (i == 3) go(Screen::Saves);
        else if (i == 4) go(Screen::Help);
        else quit_ = true;
    }
    if (upd_.finished() && !upd_.result()) {
        ui_.text(upd_.failed() ? "Couldn't reach GitHub to check for updates." : "You have the latest version.",
                 kMenuX + 730, y + 10 + 76 * (2 + off) + 20, 22, col::muted);
    }
    ui_.prompts({{"A", "Select"}});
}

// Beta 3 (A5): button swap (every controller and the keyboard) and keyboard keys. Saved to settings.txt straight away; the
// game reads it when it starts.
void App::draw_controls() {
    const auto& cb = b3::control_buttons();
    const int n = static_cast<int>(cb.size());
    auto save = [this] { if (fs::exists(b3::game_dir())) b3::save_picture_settings(b3::game_dir() / "settings.txt", pic_); };
    auto keys_label = [](const std::string& list) {
        if (list == "none") return std::string("None");
        std::string out, word;
        for (char c : list + " ") {
            if (c == ' ') { if (!word.empty()) out += (out.empty() ? "" : ", ") + b3::key_label(word); word.clear(); }
            else word += c;
        }
        return out;
    };
    if (controls_capture_ >= 0) {
        // Choosing a key: the next key pressed becomes this button's only key. Backspace = no key. B on a controller,
        // or a click, cancels.
        const auto& b = cb[controls_capture_];
        ui_.header("Controls", "");
        ui_.text_wrapped("Press the key for " + std::string(b.label) + ".\n\nBackspace: no key for " + b.label +
                             ".\nB on the controller, or a click: cancel.",
                         kMenuX, 200, kMenuW, 34, col::text);
        int key = 0, got = 0;
        while ((key = GetKeyPressed()) != 0) if (got == 0) got = key;
        if (got == KEY_BACKSPACE) {
            b3::set_keys(pic_, controls_capture_, "none");
            save();
            controls_capture_ = -1;
        } else if (got != 0 && !b3::key_name_of(got).empty()) {
            b3::set_keys(pic_, controls_capture_, b3::key_name_of(got));
            save();
            controls_capture_ = -1;
        } else if (got == 0 && (ui_.in().back || ui_.in().click)) {
            controls_capture_ = -1;
        }
        if (controls_capture_ < 0) ui_.consume();
        ui_.prompts({{"B", "Cancel"}});
        return;
    }
    ui_.header("Controls", "Button swaps work on every controller and the keyboard. Holding Select still opens the in-game menu");
    std::vector<Ui::Item> items;
    for (int i = 0; i < n; ++i) {
        const std::string to = b3::button_target(pic_, i);
        std::string to_label = to;
        for (const auto& x : cb) if (to == x.name) to_label = x.label;
        items.push_back({std::string(cb[i].label) + " button", to == cb[i].name ? to_label : "Gives " + to_label, true, true,
                         std::string("Steam Deck: ") + cb[i].deck});
    }
    for (int i = 0; i < n; ++i)
        items.push_back({std::string(cb[i].label) + " on the keyboard", keys_label(b3::keys_of(pic_, i)), false, true,
                         "Press A, then the key"});
    items.push_back({"Reset controls", "", false, b3::controls_changed(pic_), "Every button gives itself, and the standard keys"});
    items.push_back({"Back"});
    auto a = ui_.menu(items, &sel_, kMenuX, 150, kMenuW, kH - 222, 62);
    auto back = [this] { go(Screen::Settings, settings_row("controls")); };
    if ((a == Ui::Act::Left || a == Ui::Act::Right) && sel_ < n) {
        b3::step_button(pic_, sel_, a == Ui::Act::Right ? 1 : -1);
        save();
    } else if (a == Ui::Act::Activate) {
        if (sel_ >= n && sel_ < 2 * n) {
            controls_capture_ = sel_ - n;
            while (GetKeyPressed() != 0) {}  // the key that chose this row must not become its key
            ui_.consume();
        } else if (sel_ == 2 * n && b3::controls_changed(pic_)) {
            b3::reset_controls(pic_);
            save();
        } else if (sel_ == 2 * n + 1) back();
    } else if (ui_.in().back) back();
    if (sel_ < n) ui_.prompts({{"B", "Back"}});  // the row's arrows show left/right changes it
    else ui_.prompts({{"A", "Select"}, {"B", "Back"}});
}

std::string App::disc_location_label() const {
    if (cfg_.disc_location.empty()) return "Internal storage";
    for (const auto& o : b3::storage_options_here())
        if (!o.root.empty() && o.root == fs::path(cfg_.disc_location)) return o.label;
    return "Drive not connected";
}

// Beta 3 "game files": where the disc files go. Choosing a place saves the setting; the files themselves are moved (copied,
// checked, then the old copy removed) by install-engine.sh the next time it runs, which "Move now" does straight away.
void App::draw_game_files() {
    ui_.header("Game files", "Where the game's disc files go (about 2.4 GB). Your saves, settings and the game itself stay on internal storage");
    static std::vector<b3::StorageOption> opts;
    static int frames = 0;
    if (frames++ % 120 == 0) opts = b3::game_files_options(b3::storage_options_here());
    std::vector<Ui::Item> items;
    for (const auto& o : opts) {
        const bool current = o.root.empty() ? cfg_.disc_location.empty() : o.root == fs::path(cfg_.disc_location);
        items.push_back({o.label + (current ? "  (current)" : ""), b3::human_size(o.free_bytes) + " free", false, o.usable, o.note});
    }
    items.push_back({"Back"});
    auto back = [this] { go(game_files_back_, game_files_back_ == Screen::Settings ? settings_row("gamefiles") : 2); };
    auto a = ui_.menu(items, &sel_, kMenuX, 150, kMenuW, kH - 222, 70);
    if (a == Ui::Act::Activate) {
        if (sel_ >= static_cast<int>(opts.size())) { back(); return; }
        const auto& o = opts[sel_];
        const std::string want = o.root.empty() ? "" : o.root.string();
        if (!items[sel_].enabled || want == cfg_.disc_location) { if (items[sel_].enabled) back(); return; }
        auto apply = [this, want] {
            cfg_.disc_location = want;
            b3::set_disc_location(want);
            save_cfg();
        };
        Dialog d;
        d.title = "Put the game files on " + o.label + "?";
        if (b3::game_installed()) {
            d.body = "The disc files (about 2.4 GB) are copied there and checked, then the old copy is removed. Your saves and settings "
                     "stay on internal storage. The setup runs again to do it: your saves are backed up first, and only what "
                     "has changed is rebuilt.";
            if (!o.root.empty()) d.body += "\n\nThe game then needs this card or drive in to start.";
            d.buttons = {"Move now", "Move at the next update", "Cancel"};
            d.on_choice = [this, apply, back](int i) {
                if (i == 2) return;
                apply();
                if (i == 0) start_install(false); else back();
            };
        } else {
            d.body = "The disc files go there when the game is built. Your saves and settings stay on internal storage.";
            d.buttons = {"OK", "Cancel"};
            d.on_choice = [apply, back](int i) { if (i == 0) { apply(); back(); } };
        }
        dialog(std::move(d));
    } else if (ui_.in().back) back();
    ui_.prompts({{"A", "Select"}, {"B", "Back"}});
}

std::string App::build_location_label() const {
    if (cfg_.build_location.empty()) return "Internal storage";
    for (const auto& o : b3::storage_options_here())
        if (!o.root.empty() && o.root == fs::path(cfg_.build_location)) return o.label;
    return "Drive not connected";
}

void App::draw_build_location() {
    ui_.header("Build files", "Where the build files go (about 8 GB). The game and your saves always stay on internal storage");
    static std::vector<b3::StorageOption> opts;
    static int frames = 0;
    if (frames++ % 120 == 0) opts = b3::storage_options_here();  // refresh every couple of seconds (a card may be plugged in)
    std::vector<Ui::Item> items;
    for (const auto& o : opts) {
        const bool current = o.root.empty() ? cfg_.build_location.empty() : o.root == fs::path(cfg_.build_location);
        items.push_back({o.label + (current ? "  (current)" : ""), b3::human_size(o.free_bytes) + " free", false, o.usable, o.note});
    }
    items.push_back({"Back"});
    auto back = [this] { go(build_location_back_, build_location_back_ == Screen::Settings ? settings_row("buildloc") : 1); };
    auto a = ui_.menu(items, &sel_, kMenuX, 150, kMenuW, kH - 222, 70);
    if (a == Ui::Act::Activate) {
        if (sel_ >= static_cast<int>(opts.size())) { back(); return; }
        const auto& o = opts[sel_];
        const std::string want = o.root.empty() ? "" : o.root.string();
        if (!o.usable || want == cfg_.build_location) { if (o.usable) back(); return; }
        const fs::path old_work = b3::work_dir();
        const uint64_t old_bytes = b3::folder_bytes(old_work);
        auto apply = [this, want, back](bool remove_old, const fs::path& old) {
            cfg_.build_location = want;
            b3::set_build_location(want);
            save_cfg();
            if (remove_old && (old.filename() == "work" || old.filename() == "budokai3-recomp-build")) {
                std::error_code ec;
                fs::remove_all(old, ec);
            }
            back();
        };
        Dialog d;
        d.title = "Move the build files to " + o.label + "?";
        d.body = b3::game_installed()
                     ? "The next update or rebuild will build there from scratch (60 to 90 minutes). Your game keeps working until then."
                     : "The build will use " + o.label + ".";
        if (old_bytes > 0) {
            d.body += "\n\nThe old build files (" + b3::human_size(old_bytes) + ") are in " + old_work.string() + ".";
            d.buttons = {"Move, and delete the old build files", "Move, keep the old ones for now", "Cancel"};
            d.on_choice = [apply, old_work](int i) {
                if (i == 0) apply(true, old_work);
                else if (i == 1) apply(false, old_work);
            };
        } else {
            d.buttons = {"Move", "Cancel"};
            d.on_choice = [apply, old_work](int i) { if (i == 0) apply(false, old_work); };
        }
        dialog(std::move(d));
    } else if (ui_.in().back) back();
    ui_.prompts({{"A", "Select"}, {"B", "Back"}});
}

void App::draw_mods() {
    ui_.header("Mods and texture packs", "Changes are used the next time the game starts");
    static std::vector<b3::ModInfo> mods;
    static uint64_t pack_files = 0;
    static int frames = 0;
    if (frames++ % 180 == 0) {  // look again every few seconds (a mod may have just been copied in)
        mods = b3::list_mods(b3::mods_dir());
        pack_files = b3::count_files(b3::texture_pack_dir());
    }
    auto save_mods = [this] {
        std::string err;
        if (!b3::save_enabled(b3::mods_dir(), mods, &err)) message("Couldn't save the mod list", err);
    };
    auto save_pic = [this] {
        if (fs::exists(b3::game_dir())) b3::save_picture_settings(b3::game_dir() / "settings.txt", pic_);
    };
    std::vector<Ui::Item> items;
    for (size_t i = 0; i < mods.size(); ++i) {
        const auto& m = mods[i];
        std::string note = m.author.empty() ? "" : "by " + m.author;
        if (!m.version.empty()) note += std::string(note.empty() ? "" : ", ") + "version " + m.version;
        note += std::string(note.empty() ? "" : ". ") +
                (m.files == 0 ? "No replacement files found: check the mod's readme for where its files go"
                              : std::to_string(m.files) + (m.files == 1 ? " file" : " files"));
        if (m.enabled) note += ". Load order " + std::to_string(i + 1) + " (later wins)";
        items.push_back({m.name, on_off(m.enabled), true, true, note});
    }
    const int n = static_cast<int>(mods.size());
    if (n == 0)
        items.push_back({"No mods yet", "", false, false, "Put each mod in its own folder in " + b3::mods_dir().string()});
    const int first_other = static_cast<int>(items.size());
    items.push_back({"Texture packs", on_off(pic_.texture_packs), true, true,
                     pack_files ? std::to_string(pack_files) + " pack files installed"
                                : "No pack installed. Packs go in " + b3::texture_pack_dir().string()});
    items.push_back({"Save textures for pack makers", on_off(pic_.texture_dump), true, true,
                     "Saves every texture the game shows to the texture folder. Slow, many files: leave off to play"});
    items.push_back({"Open the mods folder", "", false, true, "Desktop Mode only"});
    items.push_back({"Open the texture folder", "", false, true, "Desktop Mode only"});
    items.push_back({"Back"});
    auto a = ui_.menu(items, &sel_, kMenuX, 150, kMenuW, kH - 222, 66);
    auto open_dir = [this](const fs::path& p) {
        std::error_code ec;
        fs::create_directories(p, ec);
        if (!b3::open_external(p.string()))
            message("Couldn't open the folder", "It's " + p.string() + ". In Game Mode there's nothing to open folders with; "
                                                   "use Desktop Mode.");
    };
    if (sel_ < n && (a == Ui::Act::Left || a == Ui::Act::Right || a == Ui::Act::Activate)) {
        mods[sel_].enabled = !mods[sel_].enabled;
        save_mods();
    } else if (sel_ < n && ui_.in().alt && mods[sel_].enabled && sel_ > 0) {
        std::swap(mods[sel_], mods[sel_ - 1]);  // load earlier (the one below now wins over it)
        --sel_;
        save_mods();
    } else if (sel_ == first_other && a != Ui::Act::None) {
        pic_.texture_packs = !pic_.texture_packs;
        save_pic();
    } else if (sel_ == first_other + 1 && a != Ui::Act::None) {
        pic_.texture_dump = !pic_.texture_dump;
        save_pic();
    } else if (a == Ui::Act::Activate && sel_ == first_other + 2) {
        open_dir(b3::mods_dir());
    } else if (a == Ui::Act::Activate && sel_ == first_other + 3) {
        open_dir(b3::textures_dir() / "SLUS-20998");
    } else if ((a == Ui::Act::Activate && sel_ == first_other + 4) || ui_.in().back) {
        frames = 0;
        go(Screen::Settings, settings_row("mods"));
        return;
    }
    if (sel_ < n && mods[sel_].enabled && sel_ > 0) ui_.prompts({{"A", "On / Off"}, {"X", "Load earlier"}, {"B", "Back"}});
    else ui_.prompts({{"A", "Change"}, {"B", "Back"}});
}

void App::draw_game_options() {
    ui_.header("Graphics and sound", "Changes are saved straight away and used the next time the game starts");
    const auto& rows = b3::game_option_rows();
    std::vector<Ui::Item> items;
    for (const auto& r : rows) items.push_back({r.label, b3::option_value_label(pic_, r.key), true, true, r.detail});
    items.push_back({"Reset colour", "", false, b3::colour_changed(pic_), "Brightness, contrast, colour strength and gamma back to 50"});
    items.push_back({"Back"});
    const int n = static_cast<int>(rows.size());
    auto a = ui_.menu(items, &sel_, kMenuX, 150, kMenuW, kH - 222, 62);
    bool changed = false;
    if ((a == Ui::Act::Left || a == Ui::Act::Right) && sel_ < n) {
        b3::step_option(pic_, rows[sel_].key, a == Ui::Act::Right ? 1 : -1);
        changed = true;
    } else if (a == Ui::Act::Activate) {
        if (sel_ == n && b3::colour_changed(pic_)) { b3::reset_colour(pic_); changed = true; }
        else if (sel_ == n + 1) go(Screen::Settings, settings_row("options"));
    } else if (ui_.in().back) go(Screen::Settings, settings_row("options"));
    if (changed && fs::exists(b3::game_dir())) b3::save_picture_settings(b3::game_dir() / "settings.txt", pic_);
    ui_.prompts({{"A", "Change"}, {"B", "Back"}});
}

// Settings rows by name, so adding a row never means renumbering every screen that returns here.
namespace {
const std::vector<std::string>& settings_rows() {
    static const std::vector<std::string> r = {"shape", "resolution", "options", "controls", "buildloc", "gamefiles", "mods",
                                               "always", "updates", "debug", "rebuild", "uninstall", "back"};
    return r;
}
}  // namespace
int App::settings_row(const std::string& id) const {
    const auto& r = settings_rows();
    for (size_t i = 0; i < r.size(); ++i) if (r[i] == id) return static_cast<int>(i);
    return 0;
}

void App::draw_settings() {
    ui_.header("Settings", "Changes are saved straight away");
    const auto& ws = b3::widescreen_choices();
    const auto& up = b3::upscale_choices();
    int wi = index_of(ws, pic_.widescreen), ui = std::clamp(pic_.upscale - 1, 0, 2);
    std::vector<Ui::Item> items;
    for (const auto& id : settings_rows()) {
        if (id == "shape") items.push_back({"Picture shape", ws[wi].label, true, true, ws[wi].detail});
        else if (id == "resolution") items.push_back({"Resolution", up[ui].label, true, true, up[ui].detail});
        else if (id == "options") items.push_back({"Graphics and sound", "", false, true, "Sharpening, smoothing, colour, sound and vibration"});
        else if (id == "controls") items.push_back({"Controls", b3::controls_changed(pic_) ? "Changed" : "Standard", false, true, "Swap buttons, and choose keyboard keys"});
        else if (id == "buildloc") items.push_back({"Build files", build_location_label(), false, true, "Where the build files go (about 8 GB). The game and saves stay on internal storage"});
        else if (id == "gamefiles") items.push_back({"Game files", disc_location_label(), false, true, "Where the game's disc files go (about 2.4 GB). Your saves and settings stay on internal storage"});
        else if (id == "mods") items.push_back({"Mods and texture packs", "", false, true, "Turn mods on and off, and texture pack settings"});
        else if (id == "always") items.push_back({"Always show this screen", on_off(cfg_.always_show_screen), true, true, "Off: starting goes straight into the game"});
        else if (id == "updates") items.push_back({"Check for updates", on_off(cfg_.check_updates), true, true, "Only asks GitHub for the newest version; never downloads by itself"});
        else if (id == "debug") items.push_back({"Bug report mode", on_off(cfg_.debug_mode), true, true, "Extra detail in the game's log (a little slower)"});
        else if (id == "rebuild") items.push_back({"Rebuild the game", "", false, true, "Runs the build again; your saves are backed up first"});
        else if (id == "uninstall") items.push_back({"Uninstall...", "", false, true, "Removes the built game; you choose whether to keep saves"});
        else items.push_back({"Back"});
    }
    auto a = ui_.menu(items, &sel_, kMenuX, 150, kMenuW, kH - 222, 70);
    const std::string id = settings_rows()[std::clamp(sel_, 0, static_cast<int>(settings_rows().size()) - 1)];
    if (a == Ui::Act::Left || a == Ui::Act::Right) {
        const int d = a == Ui::Act::Right ? 1 : -1;
        if (id == "shape") pic_.widescreen = ws[(wi + d + ws.size()) % ws.size()].value;
        else if (id == "resolution") pic_.upscale = (ui + d + 3) % 3 + 1;
        else if (id == "always") cfg_.always_show_screen = !cfg_.always_show_screen;
        else if (id == "updates") cfg_.check_updates = !cfg_.check_updates;
        else if (id == "debug") cfg_.debug_mode = !cfg_.debug_mode;
        if ((id == "shape" || id == "resolution") && fs::exists(b3::game_dir())) b3::save_picture_settings(b3::game_dir() / "settings.txt", pic_);
        if (id == "always" || id == "updates" || id == "debug") save_cfg();
    } else if (a == Ui::Act::Activate) {
        if (id == "options") go(Screen::GameOptions);
        else if (id == "controls") go(Screen::Controls);
        else if (id == "buildloc") { build_location_back_ = Screen::Settings; go(Screen::BuildLocation); }
        else if (id == "gamefiles") { game_files_back_ = Screen::Settings; go(Screen::GameFiles); }
        else if (id == "mods") go(Screen::Mods);
        else if (id == "rebuild") {
            Dialog d;
            d.title = "Rebuild the game?";
            d.body = "This runs the build again (60 to 90 minutes if everything has to be compiled). Your saves are backed up first.";
            d.buttons = {"Rebuild", "Cancel"};
            d.on_choice = [this](int i) { if (i == 0) start_install(false); };
            dialog(std::move(d));
        } else if (id == "uninstall") {
            Dialog d;
            d.title = "Uninstall?";
            d.body = "This removes the built game, its logs and the build files. Your disc image is never touched.";
            d.buttons = {"Uninstall, keep my saves", "Uninstall and delete my saves too", "Cancel"};
            d.on_choice = [this](int i) {
                if (i == 2) return;
                auto do_it = [this](bool keep) {
                    std::string sum, err;
                    if (b3::uninstall(keep, &sum, &err)) { removed_summary_ = sum; go(Screen::Removed); }
                    else message("Uninstall stopped", err);
                };
                if (i == 0) { do_it(true); return; }
                Dialog c;
                c.title = "Delete your saves too?";
                c.body = "Your memory cards and every save backup will be deleted. This can't be undone.";
                c.buttons = {"Keep my saves", "Delete everything"};
                c.on_choice = [do_it](int j) { do_it(j == 0); };
                dialog(std::move(c));
            };
            dialog(std::move(d));
        } else if (id == "back") go(Screen::Start, 1);
    } else if (ui_.in().back) go(Screen::Start, 1);
    ui_.prompts({{"A", "Change"}, {"B", "Back"}});
}

void App::draw_update_offer() {
    if (!rel_) { go(Screen::Start); return; }
    ui_.header("Update available: " + rel_->name, "You have " + b3::program_version());
    float y = 160;
    const std::string notes = b3::notes_as_plain_text(rel_->notes, rel_->name);
    y += ui_.text_wrapped(notes.empty() ? "No notes for this version." : notes, kMenuX, y, kMenuW, 24, col::text, 9) + 16;
    ui_.text_wrapped("Download size " + human_size(rel_->archive_size) +
                         ". Your saves are backed up first. Rebuilding afterwards takes a few minutes, or 60 to 90 minutes if the "
                         "game code changed.",
                     kMenuX, y, kMenuW, 24, col::muted, 2);
    std::vector<Ui::Item> items = {{"Update now"}, {offer_from_splash_ ? "Not now (play)" : "Not now"}};
    auto a = ui_.menu(items, &sel_, kMenuX, std::max(y + 90, 500.0f), 620, 150);
    auto not_now = [this] {
        b3::snooze(cfg_, *rel_, b3::unix_now());
        save_cfg();
        if (offer_from_splash_) play();
        else go(Screen::Start);
    };
    if (a == Ui::Act::Activate) {
        if (sel_ == 0) {
            std::string err;
            if (dl_.start(*rel_, &err)) go(Screen::Downloading);
            else message("Couldn't start the download", err);
        } else not_now();
    } else if (ui_.in().back) not_now();
    ui_.prompts({{"A", "Select"}, {"B", "Not now"}});
}

void App::draw_downloading() {
    ui_.header("Downloading " + (rel_ ? rel_->name : std::string("the update")), "");
    ui_.progress_bar(kMenuX, 240, kMenuW, 28, dl_.fraction());
    ui_.text(std::to_string(static_cast<int>(dl_.fraction() * 100)) + "%", kMenuX, 282, 36, col::accent);
    ui_.text("Checked against its checksum before it's used.", kMenuX, 340, 24, col::muted);
    if (ui_.in().back) {
        Dialog d;
        d.title = "Stop the download?";
        d.body = "Nothing has been changed yet.";
        d.buttons = {"Keep going", "Stop"};
        d.on_choice = [this](int i) { if (i == 1) dl_.cancel(); };
        dialog(std::move(d));
    }
    ui_.prompts({{"B", "Stop"}});
}

void App::apply_downloaded_update() {
    std::string err;
    if (b3::cards_have_data() && !b3::backup_saves("before-update", nullptr, &err)) {
        message("Update not installed", "Backing up your saves failed, so nothing was changed. " + err, [this] { go(Screen::Start); });
        return;
    }
    if (!b3::apply_update(dl_.archive(), b3::program_dir(), &err)) {
        message("Update not installed", err, [this] { go(Screen::Start); });
        return;
    }
    std::error_code ec;
    fs::remove(dl_.archive(), ec);
    cfg_.rebuild_pending = true;
    save_cfg();
    restart_self();  // the new launcher starts the rebuild
}

void App::draw_saves() {
    ui_.header("Saves", "Memory cards are backed up automatically before every install and update");
    const auto backups = b3::list_backups();
    std::vector<Ui::Item> items = {
        {"Back up now", "", false, b3::cards_have_data()},
        {"Restore a backup", std::to_string(backups.size()), false, !backups.empty()},
        {"Import saves from an older install", "", false, true, "For example the alpha's game/disc/mc0"},
        {"Open the backups folder", "", false, !b3::in_game_mode(), b3::backups_dir().string()},
        {"Back"},
    };
    auto a = ui_.menu(items, &sel_, kMenuX, 160, kMenuW, kH - 240, 84);
    if (a == Ui::Act::Activate) {
        if (sel_ == 0) {
            fs::path out;
            std::string err;
            if (b3::backup_saves("manual", &out, &err)) message("Saves backed up", "Copied and checked: " + out.string());
            else message("Backup failed", err);
        } else if (sel_ == 1) go(Screen::RestoreList);
        else if (sel_ == 2) offer_alpha_import(true, nullptr);
        else if (sel_ == 3) { std::error_code ec; fs::create_directories(b3::backups_dir(), ec); b3::open_external(b3::backups_dir().string()); }
        else go(Screen::Start, 3);
    } else if (ui_.in().back) go(Screen::Start, 3);
    ui_.prompts({{"A", "Select"}, {"B", "Back"}});
}

void App::draw_restore() {
    ui_.header("Restore a backup", "Your current saves are backed up before anything is replaced");
    const auto backups = b3::list_backups();
    std::vector<Ui::Item> items;
    for (const auto& b : backups) items.push_back({b.label, human_size(b.bytes)});
    items.push_back({"Back"});
    auto a = ui_.menu(items, &sel_, kMenuX, 160, kMenuW, kH - 240, 70);
    if (a == Ui::Act::Activate) {
        if (sel_ >= static_cast<int>(backups.size())) { go(Screen::Saves, 1); return; }
        const b3::SaveBackup b = backups[sel_];
        Dialog d;
        d.title = "Restore this backup?";
        d.body = "Replace your current saves with the backup from " + b.label + "? Your current saves are backed up first.";
        d.buttons = {"Restore", "Cancel"};
        d.on_choice = [this, b](int i) {
            if (i != 0) return;
            std::string err;
            if (b3::restore_saves(b, &err)) message("Restored", "Your saves are now the ones from " + b.label + ".", [this] { go(Screen::Saves); });
            else message("Restore failed", err);
        };
        dialog(std::move(d));
    } else if (ui_.in().back) go(Screen::Saves, 1);
    ui_.prompts({{"A", "Select"}, {"B", "Back"}});
}

void App::draw_help() {
    ui_.header("Help and logs", "");
    const std::string body =
        "Something wrong? Check the known issues, then report it on GitHub:\n" + std::string(b3::kIssuesPage) + "\n\n" +
        "For the most useful report: turn on Bug report mode, play until it goes wrong, then copy the logs to the Desktop "
        "and attach them.\n\nThe game's log: " + (b3::game_dir() / "budokai3-log.txt").string() +
        "\nSaves: " + (b3::game_dir() / "disc" / "mc0").string();
    float y = 150 + ui_.text_wrapped(body, kMenuX, 150, kMenuW, 24, col::text);
    std::vector<Ui::Item> items = {
        {"Copy the logs to the Desktop"},
        {"Bug report mode", on_off(cfg_.debug_mode), true, true},
        {"Open the bug report page", "", false, !b3::in_game_mode(), b3::in_game_mode() ? "Desktop Mode only" : ""},
        {"Back"},
    };
    auto a = ui_.menu(items, &sel_, kMenuX, y + 20, 820, kH - 100 - y, 74);
    if (a == Ui::Act::Left || a == Ui::Act::Right) {
        if (sel_ == 1) { cfg_.debug_mode = !cfg_.debug_mode; save_cfg(); }
    } else if (a == Ui::Act::Activate) {
        if (sel_ == 0) {
            fs::path out;
            std::string err;
            if (b3::copy_logs_to_desktop(&out, &err)) message("Logs copied", "Saved to " + out.string());
            else message("No logs copied", err);
        } else if (sel_ == 2) b3::open_external(b3::kIssuesPage);
        else if (sel_ == 3) go(Screen::Start, 4);
    } else if (ui_.in().back) go(Screen::Start, 4);
    ui_.prompts({{"A", "Select"}, {"B", "Back"}});
}

void App::draw_removed() {
    ui_.header("Uninstalled", "");
    ui_.text_wrapped(removed_summary_, kMenuX, 160, kMenuW, 24, col::text);
    std::vector<Ui::Item> items = {{"Quit"}};
    if (ui_.menu(items, &sel_, kMenuX, kH - 180, 400, 80) == Ui::Act::Activate || ui_.in().back) quit_ = true;
    ui_.prompts({{"A", "Quit"}});
}
}  // namespace b3ui

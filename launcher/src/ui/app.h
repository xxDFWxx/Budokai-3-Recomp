// The launcher's screens: first-run setup, the start screen, settings, updates, saves, help.
#pragma once
#include <functional>
#include <future>
#include <optional>
#include <string>
#include <vector>

#include "core/config.h"
#include "core/disc.h"
#include "core/engine.h"
#include "core/shortcuts.h"
#include "core/storage.h"
#include "core/system.h"
#include "core/update.h"
#include "ui.h"

namespace b3ui {
enum class Screen {
    Splash,          // later starts: "hold Select for options", then straight into the game
    Welcome, ResumeAsk, FindDisc, Browse, Checking, DiscResult, SystemProblems, PickShape, PickRes, Confirm,
    Installing, InstallFailed, AddToSteam, Done,
    Start, Settings, GameOptions, Controls, BuildLocation, GameFiles, Mods, UpdateOffer, Downloading, Saves, RestoreList, Help, Removed,
};

struct Dialog {
    std::string title, body;
    std::vector<std::string> buttons;  // first = default
    std::function<void(int)> on_choice;
    int sel = 0;
    int cancel = -1;                   // button chosen by B (-1 = last button)
};

class App {
public:
    explicit App(Ui& ui, std::vector<std::string> argv) : ui_(ui), argv_(std::move(argv)) {}
    void begin();             // decides the first screen
    void frame();             // one frame: input, logic, drawing
    bool wants_quit() const { return quit_; }
    bool wants_game() const { return launch_; }
    bool debug_mode() const { return cfg_.debug_mode; }
    bool on_close_request();  // window closed: false = keep running (an install is going)
    // Developer aid for screenshots (B3L_SCREEN=<name>): shows one screen with made-up data. Never used by players.
    void debug_screen(const std::string& name);

private:
    void go(Screen s, int sel = 0);
    void dialog(Dialog d);
    void message(const std::string& title, const std::string& body, std::function<void()> then = nullptr);
    void save_cfg();
    void start_scan();
    void start_check(const std::filesystem::path& p);
    void enter_browse(const std::filesystem::path& dir);
    void start_install(bool is_update);
    void finish_install();
    void play();
    void restart_self();
    void apply_downloaded_update();
    // Offers the alpha's saves (if any); 'then' runs afterwards either way.
    void offer_alpha_import(bool ask_when_none, std::function<void()> then);
    std::string installed_version() const;

    // screens
    void draw_splash();
    void draw_welcome();
    void draw_resume();
    void draw_find();
    void draw_browse();
    void draw_checking();
    void draw_disc_result();
    void draw_system();
    void draw_pick(bool shape);
    void draw_confirm();
    void draw_installing();
    void draw_failed();
    void draw_add_to_steam();
    void draw_done();
    void draw_start();
    void draw_settings();
    void draw_game_options();  // Beta 2: graphics, colour and sound
    void draw_build_location();  // Beta 2: where the build files go
    void draw_mods();            // Beta 3: mods and texture packs
    std::string build_location_label() const;
    Screen build_location_back_ = Screen::Settings;  // where B goes from BuildLocation
    void draw_game_files();  // Beta 3: where the disc files go
    void draw_controls();    // Beta 3: button swap and keyboard keys
    int controls_capture_ = -1;  // Controls: the button whose keyboard key is being chosen (-1 = none)
    int settings_row(const std::string& id) const;
    std::string disc_location_label() const;
    Screen game_files_back_ = Screen::Settings;  // where B goes from GameFiles
    void draw_update_offer();
    void draw_downloading();
    void draw_saves();
    void draw_restore();
    void draw_help();
    void draw_removed();
    void draw_dialog();

    Ui& ui_;
    std::vector<std::string> argv_;
    b3::LauncherConfig cfg_;
    b3::PictureSettings pic_;
    Screen screen_ = Screen::Welcome;
    int sel_ = 0;
    std::optional<Dialog> dialog_;
    bool quit_ = false, launch_ = false;
    double screen_t0_ = 0;

    // disc finding
    std::future<std::vector<b3::FoundIso>> scan_;
    bool scanning_ = false;
    std::vector<b3::FoundIso> isos_;
    std::filesystem::path browse_dir_;
    struct BrowseEntry { std::string name; std::filesystem::path path; bool dir; uint64_t size; };
    std::vector<BrowseEntry> browse_;
    std::future<b3::DiscInfo> check_;
    b3::DiscInfo disc_;
    b3::SystemCheck sys_;

    // install
    b3::InstallRun run_;
    bool install_is_update_ = false;
    std::string done_title_;
    b3::ShortcutPlan steam_plan_;
    std::future<std::string> steam_job_;  // "" = done, else what went wrong

    // updates
    b3::UpdateCheck upd_;
    std::optional<b3::ReleaseInfo> rel_;
    bool offer_from_splash_ = false;
    b3::UpdateDownload dl_;
    std::string removed_summary_;
    std::string banner_;      // one line shown on the start screen
};
}  // namespace b3ui

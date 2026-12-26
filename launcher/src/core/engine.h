// Runs install-engine.sh (the tested install steps) and turns its output into a progress screen.
//
// install-engine.sh prints machine-readable lines when B3_ENGINE=1 (see launcher/README.md):
//   @@B3 STEP <n> <total> <text>     a numbered install step starts
//   @@B3 ERROR <text>                what went wrong (then HINT lines, then the script exits non-zero)
//   @@B3 HINT <text>                 what the player can do about it
//   @@B3 DONE                        everything finished
// Without them it still works from the normal output: "[n/7] text (12:00, 3 min so far)" step lines,
// setup.sh's "=== 4/6 ... ===" stage lines, ninja's "[done/total] Building ..." lines and "ERROR:" / "  -> " lines.
#pragma once
#include <chrono>
#include <deque>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "proc.h"

namespace b3 {
struct InstallProgress {
    int step = 0, steps = 7;
    std::string step_text;          // "Building the game from your disc"
    std::string stage_id;           // setup.sh stage: "1/6", "2/6", "2b/6", "3/6", "4/6", "5/6", "6/6"
    std::string stage_text;         // "generate C++ from SLUS_209.98"
    int ninja_done = 0, ninja_total = 0;
    int big_total = 0, big_done = 0; // the big VU1 files among them (setup.sh says how many are left to compile)
    bool compile_started = false;    // setup.sh said the compile begins (its first file can take minutes)
    bool done = false;
    bool saw_protocol = false;      // install-engine.sh speaks @@B3: ignore the fallback step lines
    std::string error;
    std::vector<std::string> hints;
    std::deque<std::string> recent; // last lines, for the error screen
};

// Feeds one output line into the state. Pure; tested in tests/test_core.cpp.
void feed_install_line(InstallProgress& s, const std::string& line);
// 0..1, from the step, the setup.sh stage and ninja's counter (weights from the Deck's alpha build timings).
double install_fraction(const InstallProgress& s);
// The compile step in units of one ordinary file; a big VU1 file counts as many.
double compile_units_done(const InstallProgress& s);
double compile_units_total(const InstallProgress& s);
// Seconds left in the compile step after 't' seconds in it (the Deck's usual rate, replaced by the measured one as it goes).
double compile_eta_s(const InstallProgress& s, double t);
// One plain line for the screen: "Compiling the game: 812 of 2,042 files".
std::string install_status_line(const InstallProgress& s);

class InstallRun {
public:
    // Starts install-engine.sh from the program folder. 'disc' = the ISO (or extracted folder) to build from.
    bool start(const std::filesystem::path& program_dir, const std::filesystem::path& disc,
               const std::filesystem::path& game_dir, bool debug, std::string* err);
    void update();                  // call every frame
    bool running() const { return running_; }
    bool succeeded() const { return finished_ && exit_code_ == 0 && progress_.done; }
    bool failed() const { return finished_ && !succeeded(); }
    bool cancelled() const { return cancelled_; }
    void cancel();
    const InstallProgress& progress() const { return progress_; }
    double elapsed_s() const;
    double eta_s() const;           // < 0 = not known yet
    std::filesystem::path log_path() const { return log_path_; }

private:
    Process proc_;
    InstallProgress progress_;
    std::ofstream log_;
    std::filesystem::path log_path_;
    std::chrono::steady_clock::time_point t0_;
    bool running_ = false, finished_ = false, cancelled_ = false;
    int exit_code_ = -1;
    std::chrono::steady_clock::time_point compile_t0_;  // when the compile began
    bool compiling_ = false;
};

std::string format_count(int n);  // 2042 -> "2,042"
}  // namespace b3

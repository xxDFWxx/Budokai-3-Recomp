#include "engine.h"

#include <cstdio>
#include <cstdlib>
#include <regex>

#include "util.h"

namespace b3 {
namespace {
// Share of the whole install per setup.sh stage (step 5), from the alpha's Deck timings: downloads and tools are
// minutes, compiling the game is most of the hour.
const std::map<std::string, double> kStageWeight = {
    {"1/6", 0.02}, {"2/6", 0.03}, {"2b/6", 0.03}, {"3/6", 0.05}, {"4/6", 0.06}, {"5/6", 0.01}, {"6/6", 0.80},
};
const char* kStageOrder[] = {"0/6", "1/6", "2/6", "2b/6", "3/6", "4/6", "5/6", "6/6"};
// Steps 1-4 (checks, find disc, extract, saves) and 6-7 (settings, shortcut) share what's left.
const double kBefore[] = {0.0, 0.005, 0.005, 0.04, 0.0};  // weight of steps 1..4 (index = step)
constexpr double kBuildShare = 0.95;                          // step 5
// Measured on the Deck (Zig, 4 jobs): 24 VU1 files take 32 of the 52 minutes, the other 2,018 files the rest.
constexpr double kBigFile = 115;          // one big file = this many ordinary ones
constexpr double kUnitsPerSecond = 1.53;  // the Deck's rate, where the estimate starts
constexpr double kPriorSeconds = 600;     // how much that starting rate counts

std::string human_stage(const std::string& id, const std::string& raw) {
    if (id == "0/6") return "Checking the game program";
    if (id == "1/6") return "Getting the build tools";
    if (id == "2/6") return "Downloading PS2Recomp";
    if (id == "2b/6") return "Downloading PCSX2's graphics renderer";
    if (id == "3/6") return "Building the translator";
    if (id == "4/6") return "Translating the game's code";
    if (id == "5/6") return "Preparing the translated code";
    if (id == "6/6") return "Compiling the game";
    return raw;
}
}  // namespace

std::string format_count(int n) {
    std::string s = std::to_string(n), out;
    int c = 0;
    for (auto it = s.rbegin(); it != s.rend(); ++it) {
        if (c && c % 3 == 0) out.insert(out.begin(), ',');
        out.insert(out.begin(), *it);
        c++;
    }
    return out;
}

void feed_install_line(InstallProgress& s, const std::string& raw) {
    const std::string line = raw;
    if (!starts_with(line, "@@B3")) {  // protocol lines are for the launcher, not for the player to read
        s.recent.push_back(line);
        while (s.recent.size() > 40) s.recent.pop_front();
    }

    static const std::regex proto(R"(^@@B3 (STEP|ERROR|HINT|DONE)\s*(.*)$)");
    static const std::regex proto_step(R"(^(\d+)\s+(\d+)\s+(.*)$)");
    static const std::regex step_line(R"(^\[(\d+)/(\d+)\] (.*?)\s+\(\d\d:\d\d, \d+ min so far\)\s*$)");
    static const std::regex stage_line(R"(^=== (\d+b?/6) (.*) ===$)");
    static const std::regex ninja_line(R"(^\[(\d+)/(\d+)\] (Building|Linking|Generating|Running|Copying))");
    static const std::regex big_line(R"(^big files to compile: (\d{1,4})$)");
    std::smatch m;
    if (std::regex_match(line, m, proto)) {
        s.saw_protocol = true;
        const std::string kind = m[1], rest = trim(m[2]);
        if (kind == "STEP") {
            std::smatch p;
            if (std::regex_match(rest, p, proto_step)) {
                s.step = std::stoi(p[1]);
                s.steps = std::max(1, std::stoi(p[2]));
                s.step_text = trim(p[3]);
                s.stage_id.clear(); s.stage_text.clear();
                s.ninja_done = s.ninja_total = 0;
            }
        } else if (kind == "ERROR") {
            s.error = rest;
            s.hints.clear();
        } else if (kind == "HINT") {
            s.hints.push_back(rest);
        } else if (kind == "DONE") {
            s.done = true;
        }
        return;
    }
    if (!s.saw_protocol && std::regex_match(line, m, step_line)) {
        s.step = std::stoi(m[1]);
        s.steps = std::max(1, std::stoi(m[2]));
        s.step_text = m[3];
        s.stage_id.clear(); s.stage_text.clear();
        s.ninja_done = s.ninja_total = 0;
        return;
    }
    if (std::regex_match(line, m, stage_line)) {
        s.stage_id = m[1];
        s.stage_text = human_stage(s.stage_id, m[2]);
        s.ninja_done = s.ninja_total = 0;
        s.big_done = s.big_total = 0;
        return;
    }
    if (std::regex_match(line, m, big_line)) { s.big_total = std::stoi(m[1]); s.compile_started = true; return; }
    if (std::regex_search(line, m, ninja_line)) {
        s.ninja_done = std::stoi(m[1]);
        s.ninja_total = std::stoi(m[2]);
        if (line.find("vu1_aot_shard") != std::string::npos && ++s.big_done > s.big_total) s.big_total = s.big_done;
        return;
    }
    if (!s.saw_protocol) {
        if (starts_with(line, "ERROR: ")) { s.error = trim(line.substr(7)); s.hints.clear(); return; }
        if (starts_with(line, "  -> ") && !s.error.empty()) { s.hints.push_back(trim(line.substr(5))); return; }
        if (starts_with(line, "== Done in ")) s.done = true;
    }
}

double compile_units_done(const InstallProgress& s) { return s.ninja_done + (kBigFile - 1) * s.big_done; }
double compile_units_total(const InstallProgress& s) { return s.ninja_total + (kBigFile - 1) * s.big_total; }
double compile_eta_s(const InstallProgress& s, double t) {
    const double done = compile_units_done(s), rate = (done + kUnitsPerSecond * kPriorSeconds) / (t + kPriorSeconds);
    return (compile_units_total(s) - done) / rate + 120;  // + install, settings, preparing the graphics
}

double install_fraction(const InstallProgress& s) {
    if (s.done) return 1.0;
    double f = 0;
    for (int i = 1; i < std::min(s.step, 5); i++) f += kBefore[i];
    if (s.step < 5) return std::min(f, 0.99);
    if (s.step > 5) return std::min(0.99, kBuildShare + 0.05 + 0.01 * (s.step - 5));
    // Step 5: setup.sh's stages.
    f = 0.05;  // steps 1-4 done
    double stage_sum = 0;
    for (const auto& [k, w] : kStageWeight) stage_sum += w;
    for (const char* id : kStageOrder) {
        if (s.stage_id == id) break;
        auto it = kStageWeight.find(id);
        if (it != kStageWeight.end()) f += kBuildShare * it->second / stage_sum;
    }
    auto cur = kStageWeight.find(s.stage_id);
    if (cur != kStageWeight.end() && s.ninja_total > 0)
        f += kBuildShare * cur->second / stage_sum * compile_units_done(s) / compile_units_total(s);
    return std::min(f, 0.99);
}

std::string install_status_line(const InstallProgress& s) {
    if (s.done) return "Finished";
    std::string t = s.stage_text.empty() ? s.step_text : s.stage_text;
    if (s.stage_id == "6/6" && s.ninja_total > 0)
        t += ": " + format_count(s.ninja_done) + " of " + format_count(s.ninja_total) + " files" +
             (s.big_done < s.big_total ? " (the big ones take several minutes)" : "");
    else if (s.ninja_total > 0)
        t += " (" + std::to_string(s.ninja_done * 100 / s.ninja_total) + "%)";
    return t;
}

bool InstallRun::start(const std::filesystem::path& program_dir, const std::filesystem::path& disc,
                       const std::filesystem::path& game_dir, bool debug, std::string* err) {
    const auto script = program_dir / "install-engine.sh";
    if (!std::filesystem::exists(script)) {
        if (err) *err = "install-engine.sh is missing from " + program_dir.string() + ". Unpack the whole download again.";
        return false;
    }
    std::error_code ec;
    std::filesystem::create_directories(logs_dir(), ec);
    log_path_ = logs_dir() / ("install-" + now_stamp() + ".txt");
    log_.open(log_path_, std::ios::trunc);
    progress_ = InstallProgress{};
    std::map<std::string, std::string> env = {
        {"B3_ENGINE", "1"},       // machine-readable progress lines
        {"B3_YES", "1"},          // no questions: the launcher asked them already
        {"B3_DATA_DIR", data_dir().string()},   // logs/ and work/ (the build files) live there, not in the program folder
        {"B3_GAME_DIR", game_dir.string()},
        {"B3_WORK", work_dir().string()},
        // Beta 3: where the disc files should be ("" = game/disc). install-engine.sh moves them if they're elsewhere.
        {"B3_DISC_DIR", wanted_disc_dir() == game_dir / "disc" ? "" : wanted_disc_dir().string()},
    };
    if (debug) env["B3_DEBUG"] = "1";
    std::vector<std::string> argv;
    // Keep the machine awake while it builds (SteamOS: logind). Only if a quick test inhibit works here,
    // so a machine without logind still builds.
    if (std::getenv("B3_NO_INHIBIT") == nullptr && std::filesystem::exists("/usr/bin/systemd-inhibit") &&
        run_and_wait({"systemd-inhibit", "--what=sleep:idle", "--mode=block", "--who=Budokai 3 (Recomp)",
                      "--why=test", "true"}, nullptr, 5) == 0)
        argv = {"systemd-inhibit", "--what=sleep:idle", "--mode=block", "--who=Budokai 3 (Recomp)",
                "--why=Building the game"};
    argv.insert(argv.end(), {"/bin/bash", script.string()});
    if (!disc.empty()) argv.push_back(disc.string());
    if (!proc_.start(argv, env, program_dir.string())) {
        if (err) *err = "couldn't start install-engine.sh";
        return false;
    }
    t0_ = std::chrono::steady_clock::now();
    running_ = true;
    finished_ = cancelled_ = false;
    exit_code_ = -1;
    compiling_ = false;
    log_ << "# launcher: started install-engine.sh " << (disc.empty() ? "" : disc.string()) << " at " << now_readable() << "\n";
    return true;
}

void InstallRun::update() {
    if (!running_) return;
    const auto lines = proc_.poll_lines();
    for (const auto& l : lines) {
        log_ << l << "\n";
        feed_install_line(progress_, l);
    }
    if (!lines.empty()) log_.flush();  // so the log is complete even if the machine loses power
    if (progress_.stage_id == "6/6" && (progress_.compile_started || progress_.ninja_total > 0) && !compiling_) {
        compile_t0_ = std::chrono::steady_clock::now();
        compiling_ = true;
    }
    if (!proc_.running()) {
        for (const auto& l : proc_.poll_lines()) {
            log_ << l << "\n";
            feed_install_line(progress_, l);
        }
        exit_code_ = proc_.exit_code();
        running_ = false;
        finished_ = true;
        log_ << "# launcher: install-engine.sh exited with " << exit_code_ << (cancelled_ ? " (cancelled)" : "") << "\n";
        log_.flush();
        if (exit_code_ != 0 && progress_.error.empty())
            progress_.error = cancelled_ ? "Stopped. Finished parts are kept; Resume carries on from there."
                                         : "The install stopped unexpectedly (exit code " + std::to_string(exit_code_) + ").";
    }
}

void InstallRun::cancel() {
    if (!running_) return;
    cancelled_ = true;
    proc_.terminate();
    update();
}

double InstallRun::elapsed_s() const {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0_).count();
}

double InstallRun::eta_s() const {
    const auto& p = progress_;
    if (p.stage_id == "6/6" && compiling_ && p.ninja_total > 0)
        return compile_eta_s(p, std::chrono::duration<double>(std::chrono::steady_clock::now() - compile_t0_).count());
    if (p.step > 5) return 90;  // picture settings and preparing the graphics
    return -1;  // the compile is most of the time, and how much of it is left isn't known before it starts (resumed installs)
}
}  // namespace b3

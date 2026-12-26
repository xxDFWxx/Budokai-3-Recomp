// Child processes without blocking the screen: install-engine.sh, curl, tar.
#pragma once
#include <sys/types.h>

#include <map>
#include <string>
#include <vector>

namespace b3 {
class Process {
public:
    Process() = default;
    ~Process();
    Process(const Process&) = delete;
    Process& operator=(const Process&) = delete;

    // Starts argv[0] (searched in PATH) in its own process group, with stdout and stderr on one pipe.
    // 'env' entries are added to (or replace) this process's environment. 'cwd' empty = current folder.
    bool start(const std::vector<std::string>& argv, const std::map<std::string, std::string>& env = {},
               const std::string& cwd = "");
    // Reads whatever output is ready (never blocks) and returns complete lines.
    std::vector<std::string> poll_lines();
    std::string poll_raw();         // raw bytes ready now (for curl's JSON)
    bool running();                 // false once it has exited (reaps it)
    int exit_code() const { return exit_code_; }  // valid when !running(); -1 = killed by a signal
    void terminate();               // SIGTERM to the whole group, then SIGKILL after 3 s
    pid_t pid() const { return pid_; }

private:
    pid_t pid_ = -1;
    int fd_ = -1;
    int exit_code_ = -1;
    bool exited_ = false;
    std::string partial_;
};

// Runs a short command to the end (for tar, small checks). Returns the exit code; output in *out.
int run_and_wait(const std::vector<std::string>& argv, std::string* out = nullptr, int timeout_s = 120);
}  // namespace b3

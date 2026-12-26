#include "proc.h"

#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <cstdlib>
#include <cstring>
#include <thread>

extern char** environ;

namespace b3 {
Process::~Process() {
    if (pid_ > 0 && !exited_) terminate();
    if (fd_ >= 0) close(fd_);
}

bool Process::start(const std::vector<std::string>& argv, const std::map<std::string, std::string>& env,
                    const std::string& cwd) {
    if (argv.empty() || pid_ > 0) return false;
    int p[2];
    if (pipe2(p, O_CLOEXEC) != 0) return false;
    // Build the environment before fork (no allocation in the child).
    std::map<std::string, std::string> merged;
    for (char** e = environ; e && *e; ++e) {
        const char* eq = std::strchr(*e, '=');
        if (eq) merged[std::string(*e, static_cast<size_t>(eq - *e))] = eq + 1;
    }
    // Steam sets these for what it starts (overlay, its own libraries); curl, tar and the compiler must not get them.
    merged.erase("LD_PRELOAD");
    merged.erase("LD_LIBRARY_PATH");
    for (const auto& [k, v] : env) merged[k] = v;
    std::vector<std::string> env_strs;
    for (const auto& [k, v] : merged) env_strs.push_back(k + "=" + v);
    std::vector<char*> envp, args;
    for (auto& s : env_strs) envp.push_back(s.data());
    envp.push_back(nullptr);
    std::vector<std::string> argv_copy = argv;
    for (auto& s : argv_copy) args.push_back(s.data());
    args.push_back(nullptr);

    pid_t pid = fork();
    if (pid < 0) { close(p[0]); close(p[1]); return false; }
    if (pid == 0) {
        setpgid(0, 0);
        dup2(p[1], 1);
        dup2(p[1], 2);
        int devnull = open("/dev/null", O_RDONLY);
        if (devnull >= 0) dup2(devnull, 0);  // no terminal: scripts take their defaults
        if (!cwd.empty() && chdir(cwd.c_str()) != 0) _exit(126);
        execvpe(args[0], args.data(), envp.data());
        _exit(127);
    }
    setpgid(pid, pid);
    close(p[1]);
    fd_ = p[0];
    fcntl(fd_, F_SETFL, fcntl(fd_, F_GETFL) | O_NONBLOCK);
    pid_ = pid;
    exited_ = false;
    exit_code_ = -1;
    partial_.clear();
    return true;
}

std::string Process::poll_raw() {
    std::string out;
    if (fd_ < 0) return out;
    char buf[8192];
    for (;;) {
        ssize_t n = read(fd_, buf, sizeof buf);
        if (n > 0) { out.append(buf, static_cast<size_t>(n)); continue; }
        if (n == 0) { close(fd_); fd_ = -1; }
        break;
    }
    return out;
}

std::vector<std::string> Process::poll_lines() {
    partial_ += poll_raw();
    std::vector<std::string> lines;
    size_t start = 0;
    for (;;) {
        // ninja and curl redraw one line with \r; treat it as a line end too
        size_t nl = partial_.find_first_of("\r\n", start);
        if (nl == std::string::npos) break;
        if (nl > start) lines.push_back(partial_.substr(start, nl - start));
        start = nl + 1;
    }
    partial_.erase(0, start);
    if (fd_ < 0 && !partial_.empty()) { lines.push_back(partial_); partial_.clear(); }
    return lines;
}

bool Process::running() {
    if (pid_ <= 0 || exited_) return false;
    int status = 0;
    pid_t r = waitpid(pid_, &status, WNOHANG);
    if (r == 0) return true;
    exited_ = true;
    if (r == pid_) exit_code_ = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    return false;
}

void Process::terminate() {
    if (pid_ <= 0 || exited_) return;
    kill(-pid_, SIGTERM);
    for (int i = 0; i < 30; i++) {
        if (!running()) return;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    kill(-pid_, SIGKILL);
    int status = 0;
    waitpid(pid_, &status, 0);
    exited_ = true;
    exit_code_ = -1;
}

int run_and_wait(const std::vector<std::string>& argv, std::string* out, int timeout_s) {
    Process p;
    if (!p.start(argv)) return -1;
    auto t0 = std::chrono::steady_clock::now();
    std::string acc;
    while (p.running()) {
        acc += p.poll_raw();
        if (std::chrono::steady_clock::now() - t0 > std::chrono::seconds(timeout_s)) { p.terminate(); break; }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    acc += p.poll_raw();
    if (out) *out = acc;
    return p.exit_code();
}
}  // namespace b3

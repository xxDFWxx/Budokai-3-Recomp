#include "system.h"

#include <sys/statvfs.h>

#include <sstream>

#include "util.h"

namespace b3 {
std::vector<std::string> missing_flags(const std::string& cpuinfo) {
    std::string flags;
    for (const auto& l : split_lines(cpuinfo)) {
        if (starts_with(l, "flags")) { flags = " " + l.substr(l.find(':') + 1) + " "; break; }
    }
    std::vector<std::string> missing;
    for (const char* f : {"avx2", "bmi2", "fma", "movbe"})  // x86-64-v3, same list as install-engine.sh
        if (flags.find(std::string(" ") + f + " ") == std::string::npos) missing.push_back(f);
    return missing;
}

uint64_t mem_available_from(const std::string& meminfo) {
    for (const auto& l : split_lines(meminfo)) {
        if (!starts_with(l, "MemAvailable:")) continue;
        std::istringstream s(l.substr(13));
        uint64_t kb = 0;
        s >> kb;
        return kb * 1024;
    }
    return 0;
}

SystemCheck check_system(const std::filesystem::path& dir, uint64_t need_bytes) {
    SystemCheck c;
    const std::string cpuinfo = read_file("/proc/cpuinfo", 1 << 20).value_or("");
    for (const auto& l : split_lines(cpuinfo)) {
        if (starts_with(l, "model name")) { c.cpu_name = trim(l.substr(l.find(':') + 1)); break; }
    }
    c.missing_cpu_flags = missing_flags(cpuinfo);
    if (!c.missing_cpu_flags.empty()) {
        c.cpu_ok = false;
        c.problems.push_back("This CPU is too old: the game needs AVX2 (Intel 2013 Haswell / AMD Zen or newer).");
    }
    // Free space on the drive that will hold the data folder (or its nearest existing parent).
    std::filesystem::path p = dir;
    std::error_code ec;
    while (!p.empty() && !std::filesystem::exists(p, ec)) p = p.parent_path();
    struct statvfs st{};
    if (!p.empty() && statvfs(p.c_str(), &st) == 0) c.free_bytes = uint64_t(st.f_bavail) * st.f_frsize;
    c.need_bytes = need_bytes;
    if (c.free_bytes < need_bytes) {
        c.space_ok = false;
        c.problems.push_back("Not enough free space: " + human_size(c.free_bytes) + " free, the build needs about " +
                             human_size(need_bytes) + ". Free " + human_size(need_bytes - c.free_bytes) + " and try again.");
    }
    c.mem_available = mem_available_from(read_file("/proc/meminfo", 1 << 16).value_or(""));
    if (c.mem_available < 3ull * 1024 * 1024 * 1024) {
        c.memory_ok = false;
        c.problems.push_back("Only " + human_size(c.mem_available) +
                             " of memory free; the build needs at least 3 GB. Close other programs and games, then try again.");
    }
    c.ok = c.cpu_ok && c.space_ok && c.memory_ok;
    return c;
}
}  // namespace b3

// Checks this machine before a build: CPU, free space, memory.
#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace b3 {
struct SystemCheck {
    bool ok = true;
    bool cpu_ok = true, space_ok = true, memory_ok = true;
    std::string cpu_name;
    std::vector<std::string> missing_cpu_flags;
    uint64_t free_bytes = 0, need_bytes = 0;
    uint64_t mem_available = 0;
    std::vector<std::string> problems;  // one line each, for the player
};

// need_bytes: free space the build needs on the drive holding 'dir' (install-engine.sh: about 12 GB for a first install).
SystemCheck check_system(const std::filesystem::path& dir, uint64_t need_bytes);
// For tests: the parts that read /proc.
std::vector<std::string> missing_flags(const std::string& cpuinfo);
uint64_t mem_available_from(const std::string& meminfo);
}  // namespace b3

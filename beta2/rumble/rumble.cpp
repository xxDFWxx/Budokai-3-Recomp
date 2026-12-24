#include "rumble.h"

#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>

namespace b3rumble {
namespace {
constexpr size_t kBits = sizeof(unsigned long) * 8;
bool test_bit(const unsigned long* a, int bit) { return (a[bit / kBits] >> (bit % kBits)) & 1; }
int64_t now_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
}  // namespace

std::vector<Device> list_rumble_devices() {
    std::vector<Device> out;
    std::error_code ec;
    std::vector<std::string> paths;
    for (auto& e : std::filesystem::directory_iterator("/dev/input", ec)) {
        const std::string n = e.path().filename().string();
        if (n.rfind("event", 0) == 0) paths.push_back(e.path().string());
    }
    std::sort(paths.begin(), paths.end());
    for (const auto& p : paths) {
        bool writable = true;
        int fd = ::open(p.c_str(), O_RDWR | O_CLOEXEC | O_NONBLOCK);
        if (fd < 0) { writable = false; fd = ::open(p.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK); }
        if (fd < 0) continue;
        unsigned long ff[(FF_CNT + kBits - 1) / kBits] = {};
        char name[256] = {};
        const bool ok = ioctl(fd, EVIOCGBIT(EV_FF, sizeof ff), ff) >= 0 && test_bit(ff, FF_RUMBLE);
        ioctl(fd, EVIOCGNAME(sizeof name - 1), name);
        ::close(fd);
        if (ok) out.push_back({p, name, writable});
    }
    return out;
}

int pick_device(const std::vector<Device>& devs, const std::string& prefer) {
    auto find = [&](auto pred) {
        for (size_t i = 0; i < devs.size(); i++) if (devs[i].writable && pred(lower(devs[i].name))) return static_cast<int>(i);
        return -1;
    };
    int i = -1;
    if (!prefer.empty()) i = find([&](const std::string& n) { return n == lower(prefer); });
    if (i < 0) i = find([](const std::string& n) { return n.find("x-box 360") != std::string::npos || n.find("steam virtual") != std::string::npos; });
    if (i < 0) i = find([](const std::string& n) { return n.find("steam deck") != std::string::npos; });
    if (i < 0) i = find([](const std::string&) { return true; });
    return i;
}

Motors from_dualshock2(uint8_t small_on, uint8_t large, float strength) {
    strength = std::clamp(strength, 0.0f, 1.0f);
    Motors m;
    m.strong = static_cast<uint16_t>(std::min(65535.0f, large * 257.0f * strength));
    m.weak = small_on ? static_cast<uint16_t>(65535.0f * 0.75f * strength) : 0;  // the small motor is a fixed buzz
    return m;
}

Rumble::~Rumble() { close(); }

bool Rumble::open(const std::string& path) {
    close();
    fd_ = ::open(path.c_str(), O_RDWR | O_CLOEXEC | O_NONBLOCK);
    return fd_ >= 0;
}

bool Rumble::set(Motors m, int hold_ms) {
    if (fd_ < 0) return false;
    hold_ms_ = std::max(50, hold_ms);
    if (m.strong == 0 && m.weak == 0) { stop(); return true; }
    ff_effect e{};
    e.type = FF_RUMBLE;
    e.id = static_cast<int16_t>(effect_id_);  // -1 uploads a new one, otherwise updates ours in place
    e.u.rumble.strong_magnitude = m.strong;
    e.u.rumble.weak_magnitude = m.weak;
    e.replay.length = static_cast<uint16_t>(hold_ms_);
    if (ioctl(fd_, EVIOCSFF, &e) < 0) return false;
    effect_id_ = e.id;
    input_event ev{};
    ev.type = EV_FF;
    ev.code = static_cast<uint16_t>(effect_id_);
    ev.value = 1;
    if (write(fd_, &ev, sizeof ev) != static_cast<ssize_t>(sizeof ev)) return false;
    cur_ = m;
    last_ms_ = now_ms();
    return true;
}

void Rumble::tick() {
    if (fd_ < 0 || (cur_.strong == 0 && cur_.weak == 0)) return;
    if (now_ms() - last_ms_ >= hold_ms_ / 2) set(cur_, hold_ms_);
}

void Rumble::stop() {
    if (fd_ < 0) return;
    if (effect_id_ >= 0) {
        input_event ev{};
        ev.type = EV_FF;
        ev.code = static_cast<uint16_t>(effect_id_);
        ev.value = 0;
        (void)!write(fd_, &ev, sizeof ev);
    }
    cur_ = {};
}

void Rumble::close() {
    if (fd_ < 0) return;
    stop();
    if (effect_id_ >= 0) ioctl(fd_, EVIOCRMFF, effect_id_);
    ::close(fd_);
    fd_ = -1;
    effect_id_ = -1;
}
}  // namespace b3rumble

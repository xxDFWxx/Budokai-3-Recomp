// rumble_test: lists the devices that can rumble and buzzes the chosen one, so we can check the Deck's haptics
// respond before wiring rumble into the game.  Usage: rumble_test [--list] [/dev/input/eventN]
#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>

#include "rumble.h"

using namespace b3rumble;
static void hold(Rumble& r, int ms) {
    auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    while (std::chrono::steady_clock::now() < end) { r.tick(); std::this_thread::sleep_for(std::chrono::milliseconds(16)); }
}

int main(int argc, char** argv) {
    auto devs = list_rumble_devices();
    std::printf("Devices that can rumble: %zu\n", devs.size());
    for (const auto& d : devs) std::printf("  %s  \"%s\"%s\n", d.path.c_str(), d.name.c_str(), d.writable ? "" : "  (no write permission)");
    if (argc > 1 && std::strcmp(argv[1], "--list") == 0) return 0;
    std::string path;
    if (argc > 1) path = argv[1];
    else {
        int i = pick_device(devs, "");
        if (i < 0) { std::printf("No writable rumble device. In Game Mode, start this from Steam so its virtual pad exists.\n"); return 1; }
        path = devs[i].path;
    }
    Rumble r;
    if (!r.open(path)) { std::printf("Can't open %s for writing.\n", path.c_str()); return 1; }
    std::printf("Using %s. Hold the Deck with your thumbs on the trackpads.\n", path.c_str());
    struct Step { const char* what; uint8_t small; uint8_t large; int ms; };
    const Step steps[] = {
        {"large motor, half (a light hit)", 0, 128, 600},
        {"large motor, full (a heavy hit)", 0, 255, 600},
        {"small motor (a buzz)", 1, 0, 600},
        {"both, full (a super landing)", 1, 255, 1200},
    };
    for (const auto& s : steps) {
        std::printf("  %s...\n", s.what);
        if (!r.set(from_dualshock2(s.small, s.large), 250)) { std::printf("  sending the effect failed\n"); return 1; }
        hold(r, s.ms);
        r.stop();
        std::this_thread::sleep_for(std::chrono::milliseconds(400));
    }
    std::printf("Done. Did you feel four buzzes, the second and fourth strongest?\n");
    return 0;
}

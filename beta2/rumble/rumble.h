// Beta 2 prep: controller vibration through Linux force feedback (evdev FF_RUMBLE), no new library.
// GLFW (used by raylib, the game's window and input) has no rumble at all, so this talks to the kernel directly.
// On the Steam Deck the "motors" are the touchpad haptics; both Steam's virtual Xbox pad (Game Mode) and the
// hid-steam device ("Steam Deck") accept FF_RUMBLE.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace b3rumble {
struct Device {
    std::string path;   // /dev/input/eventN
    std::string name;   // "Microsoft X-Box 360 pad 0", "Steam Deck", ...
    bool writable = false;
};
// Every input device that says it can rumble.
std::vector<Device> list_rumble_devices();
// Which one to use: the one whose name matches 'prefer' (the gamepad name raylib reports), else Steam's virtual
// pad, else the Deck itself, else the first writable one. -1 = none.
int pick_device(const std::vector<Device>& devs, const std::string& prefer);

// The PS2 DualShock 2 (libpad "act direct" bytes): actuator 0 = small motor, on/off; actuator 1 = large motor, 0-255.
struct Motors { uint16_t strong = 0, weak = 0; };  // Linux magnitudes, 0-65535
Motors from_dualshock2(uint8_t small_on, uint8_t large, float strength = 1.0f);

class Rumble {
public:
    ~Rumble();
    bool open(const std::string& path);
    bool is_open() const { return fd_ >= 0; }
    // Sets both motors. The effect lasts 'hold_ms' unless set() or tick() is called again, so a crashed or paused
    // game never leaves the controller buzzing.
    bool set(Motors m, int hold_ms = 250);
    void tick();          // call each frame: refreshes a non-zero effect before it runs out
    void stop();
    void close();

private:
    int fd_ = -1;
    int effect_id_ = -1;
    Motors cur_{};
    int64_t last_ms_ = 0;
    int hold_ms_ = 250;
};
}  // namespace b3rumble

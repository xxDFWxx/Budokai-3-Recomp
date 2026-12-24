#include <cstdio>
#include "rumble.h"
using namespace b3rumble;
int main() {
    int fail = 0;
    auto chk = [&](bool c, const char* w) { if (!c) { std::printf("FAIL %s\n", w); fail++; } };
    chk(from_dualshock2(0, 0).strong == 0 && from_dualshock2(0, 0).weak == 0, "off");
    chk(from_dualshock2(0, 255).strong == 65535, "large full");
    chk(from_dualshock2(0, 128).strong == 128 * 257, "large half");
    chk(from_dualshock2(1, 0).weak > 40000 && from_dualshock2(1, 0).strong == 0, "small on");
    chk(from_dualshock2(0, 255, 0.5f).strong < 33000, "strength setting");
    chk(from_dualshock2(0, 255, 3.0f).strong == 65535, "strength clamped");
    std::vector<Device> d = {{"/dev/input/event3", "Steam Deck", true}, {"/dev/input/event9", "Microsoft X-Box 360 pad 0", true},
                             {"/dev/input/event2", "Other", false}};
    chk(pick_device(d, "") == 1, "prefers Steam's virtual pad");
    chk(pick_device(d, "Steam Deck") == 0, "prefers the named pad");
    d[1].writable = false;
    chk(pick_device(d, "") == 0, "falls back to the Deck");
    chk(pick_device({{"/dev/input/event2", "x", false}}, "") == -1, "none writable");
    auto real = list_rumble_devices();  // this machine: probably none, must not crash
    std::printf("%s (%zu rumble devices here)\n", fail ? "FAILED" : "all mapping checks passed", real.size());
    return fail ? 1 : 0;
}

// Beta 2: unit test for the vibration wiring (no controller needed).
// From ps2xRuntime/src/lib/host (after the patch): g++ -std=c++17 -I. host_rumble.cpp rumble.cpp /path/to/beta2/rumble/test_host_rumble.cpp -o test_host_rumble -lpthread
#include "host_rumble.h"
#include "rumble.h"
#include <cstdio>
#include <cstdlib>

static int g_fail = 0, g_pass = 0;
#define CHECK(c) do { if (c) ++g_pass; else { ++g_fail; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

int main()
{
    using namespace host_rumble;
    const ActBytes none{{0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}};
    const ActBytes usual{{0, 1, 0xFF, 0xFF, 0xFF, 0xFF}};
    const ActBytes swapped{{1, 0xFF, 0xFF, 0, 0xFF, 0xFF}};

    Motor m = decode(usual, ActBytes{{1, 200, 0, 0, 0, 0}});
    CHECK(m.smallOn == 1 && m.large == 200);
    m = decode(usual, ActBytes{{7, 0, 9, 9, 9, 9}});   // any non-zero small byte = on; unused bytes ignored
    CHECK(m.smallOn == 1 && m.large == 0);
    m = decode(swapped, ActBytes{{90, 0, 0, 1, 0, 0}}); // large in byte 0, small in byte 3
    CHECK(m.smallOn == 1 && m.large == 90);
    m = decode(none, ActBytes{{0, 255, 0, 0, 0, 0}});   // no align call yet: libpad's usual order
    CHECK(m.smallOn == 0 && m.large == 255);

    const Motor buzz{1, 128};
    CHECK(wanted(buzz, true, false, 16).large == 128);
    CHECK(wanted(buzz, false, false, 16).large == 0);                  // setting off
    CHECK(wanted(buzz, true, true, 16).large == 0);                    // quick menu open
    CHECK(wanted(buzz, true, false, kStaleMs + 1).smallOn == 0);       // game stopped reading the pad
    CHECK(wanted(buzz, true, false, kStaleMs).large == 128);

    // Strength reaches the Linux magnitudes.
    auto full = b3rumble::from_dualshock2(1, 255, 1.0f);
    auto half = b3rumble::from_dualshock2(1, 255, 0.5f);
    auto off = b3rumble::from_dualshock2(1, 255, 0.0f);
    CHECK(full.strong == 65535 && half.strong > 32000 && half.strong < 33000 && off.strong == 0 && off.weak == 0);

    // Player 2's calls never drive the controller; pump() with no device and rumble requested must not crash.
    setAlign(1, usual);
    setDirect(1, ActBytes{{1, 255, 0, 0, 0, 0}});
    setenv("PS2X_RUMBLE_DEV", "/nonexistent/event99", 1);
    setDirect(0, ActBytes{{1, 255, 0, 0, 0, 0}});
    pump();
    pump();
    setPaused(true);
    pump();
    shutdown();
    CHECK(true);

    std::printf("%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}

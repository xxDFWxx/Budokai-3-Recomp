// The search for a controller that can vibrate must never hold up the render thread (host_rumble.cpp). No game, no device.
// g++ -std=c++20 -pthread -I<ps2xRuntime>/src/lib/host <...>/host_rumble.cpp <...>/rumble.cpp test_rumble_search.cpp
#include "host_rumble.h"
#include <atomic>
#include <chrono>
#include <cstdio>
#include <thread>

static int g_pass = 0, g_fail = 0;
#define CHECK(c) do { if (c) ++g_pass; else { ++g_fail; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
static std::atomic<int> g_searches{0};
static host_rumble::Found slowFinder(const std::string &)
{
    ++g_searches;
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    return {}; // none found
}
static double pumpMs()
{
    const auto t = std::chrono::steady_clock::now();
    host_rumble::pump();
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count();
}

int main()
{
    host_rumble::setFinderForTests(slowFinder);
    host_rumble::ActBytes off, on;
    on.b[0] = 1;
    on.b[1] = 200;
    host_rumble::setDirect(0, off);
    pumpMs();
    CHECK(g_searches == 0); // a game that doesn't vibrate never looks at the input devices
    double worst = 0;
    for (int i = 0; i < 60; ++i) // a second of frames with the game vibrating; the search takes 0.3 s of it
    {
        host_rumble::setDirect(0, on);
        const double ms = pumpMs();
        worst = ms > worst ? ms : worst;
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }
    std::printf("slowest pump %.2f ms\n", worst);
    CHECK(worst < 50.0);
    CHECK(g_searches == 1); // none found: not searched again straight away (5 s)
    host_rumble::shutdown();
    std::printf("%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}

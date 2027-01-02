// Tests for the slow-frame recorder's row history and dumps (dip_recorder.cpp). No game, no threads.
// g++ -std=c++17 -I<ps2xRuntime>/src/lib/host <ps2xRuntime>/src/lib/host/dip_recorder.cpp test_dip_recorder.cpp
#include "dip_recorder.h"
#include <cstdio>
#include <cstring>
#include <string>

static int g_pass = 0, g_fail = 0;
#define CHECK(c) do { if (c) ++g_pass; else { ++g_fail; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static int countLines(const char *s, const char *prefix)
{
    int n = 0;
    for (const char *p = s; (p = std::strstr(p, prefix)); ++p)
        ++n;
    return n;
}

int main()
{
    static char out[65536];
    dips::Row normal{16.7, {10.0, 0.0, 0.5, 1.0, 0.0}, 8.0, 1, 0};
    dips::Row slow{41.3, {0.0, 22.0, 3.0, 2.0, 0.0}, 0.5, 0, 1};
    int dumps = 0;
    for (int i = 0; i < 100; ++i)
        dumps += dips::pushRowForTests(normal, 25.0, out, sizeof out);
    CHECK(dumps == 0); // ordinary frames never dump
    CHECK(!dips::pushRowForTests(slow, 25.0, out, sizeof out)); // waits for the frames after it
    for (int i = 0; i < 29; ++i)
        CHECK(!dips::pushRowForTests(normal, 25.0, out, sizeof out));
    CHECK(dips::pushRowForTests(normal, 25.0, out, sizeof out)); // the 30th frame after completes the dump
    const std::string d = out;
    CHECK(d.find("slow frame: 41.3 ms") != std::string::npos);
    CHECK(d.find(">   +0  41.3    0     0.0   22.0    3.0    2.0    0.0     0.5        1") != std::string::npos);
    CHECK(d.find("  -60  16.7") != std::string::npos && d.find("  -61") == std::string::npos);
    CHECK(d.find("  +30  16.7") != std::string::npos && d.find("  +31") == std::string::npos);
    CHECK(countLines(out, "[dips]") == 2 + 91);

    // Another slow frame within 2 s of a dump is not dumped (no floods); one after the gap is.
    for (int i = 0; i < 10; ++i)
        dips::pushRowForTests(normal, 25.0, out, sizeof out);
    dips::pushRowForTests(slow, 25.0, out, sizeof out);
    dumps = 0;
    for (int i = 0; i < 40; ++i)
        dumps += dips::pushRowForTests(normal, 25.0, out, sizeof out);
    CHECK(dumps == 0);
    for (int i = 0; i < 100; ++i)
        dips::pushRowForTests(normal, 25.0, out, sizeof out); // well past the 2 s gap
    dips::pushRowForTests(slow, 25.0, out, sizeof out);
    dumps = 0;
    for (int i = 0; i < 30; ++i)
        dumps += dips::pushRowForTests(normal, 25.0, out, sizeof out);
    CHECK(dumps == 1);

    // The game falling behind with every picture on time: 50 vblanks/s (every 6th frame has none) is caught; a 0-then-2
    // wobble and the catch-up after a long frame are not.
    for (int i = 0; i < 150; ++i)
        dips::pushRowForTests(normal, 25.0, out, sizeof out);
    dips::Row none = normal, two = normal;
    none.vbl = 0;
    two.vbl = 2;
    dumps = 0;
    for (int i = 0; i < 300; ++i)
        dumps += dips::pushRowForTests(i % 2 ? two : none, 25.0, out, sizeof out);
    CHECK(dumps == 0);
    bool behind = false;
    for (int i = 0; i < 100; ++i)
        if (dips::pushRowForTests(i % 6 ? normal : none, 25.0, out, sizeof out))
        {
            ++dumps;
            behind = std::strstr(out, "game behind: ") != nullptr && std::strstr(out, "slow frame") == nullptr;
        }
    CHECK(dumps == 1 && behind);

    // At most 40 dumps a run, with a closing line on the last.
    int total = 3;
    bool closing = false;
    for (int k = 0; k < 60; ++k)
    {
        for (int i = 0; i < 130; ++i)
            dips::pushRowForTests(normal, 25.0, out, sizeof out);
        dips::pushRowForTests(slow, 25.0, out, sizeof out);
        for (int i = 0; i < 30; ++i)
            if (dips::pushRowForTests(normal, 25.0, out, sizeof out))
            {
                ++total;
                closing |= std::strstr(out, "no more this run") != nullptr;
            }
    }
    CHECK(total == 40 && closing);
    std::printf("%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}

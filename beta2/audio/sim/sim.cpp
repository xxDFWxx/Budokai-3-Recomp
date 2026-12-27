// Simulates the runtime's audio ring (the real Spu2FrameRing code, linked from ring_orig.o) during frame dips, and
// a parameterised copy of its pop() to compare other catch-up policies. Measures how far playback speed (= pitch)
// moves away from normal, for how long, and how many silent gaps (underruns) happen.
#include "ps2_audio_stream.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

constexpr size_t kRate = 48000;

// Parameterised copy of Spu2FrameRing::pop's rate logic. With deadBand 0.1 and maxDev 0.05 it must match the real one.
struct Policy
{
    const char *name;
    size_t ring, prebuffer, target, maxLat;
    double deadBand, maxDev;
    double knee = 0.0, strongDev = 0.0; // two-stage: beyond knee, ramp up to strongDev
};

struct SimRing
{
    Policy p;
    std::vector<int16_t> s;
    size_t cap, r = 0, w = 0;
    bool starving = true;
    double phase = 0.0;
    uint64_t underruns = 0;
    size_t droppedFrames = 0;
    explicit SimRing(const Policy &pp) : p(pp), s((pp.ring + 1) * 2), cap(pp.ring + 1) {}
    size_t queued() const { return (w + cap - r) % cap; }
    void push(const int16_t *in, size_t n)
    {
        size_t freeN = cap - 1 - queued();
        n = std::min(n, freeN);
        for (size_t i = 0; i < n; ++i)
        {
            s[((w + i) % cap) * 2] = in[i * 2];
            s[((w + i) % cap) * 2 + 1] = in[i * 2 + 1];
        }
        w = (w + n) % cap;
    }
    size_t pop(int16_t *out, size_t frames, double *ratioOut)
    {
        size_t q = queued();
        *ratioOut = 1.0;
        if (starving && q < std::min(p.prebuffer, p.ring))
        {
            std::memset(out, 0, frames * 4);
            return 0;
        }
        starving = false;
        size_t maxLat = std::min(p.maxLat, p.ring), target = std::min(p.target, p.ring);
        if (q > maxLat)
        {
            droppedFrames += q - maxLat;
            r = (r + q - maxLat) % cap;
            q = maxLat;
        }
        double ratio = 1.0;
        if (target)
        {
            double dev = (double(q) - double(target)) / double(target);
            if (p.knee > 0.0)
            {
                double a = std::fabs(dev), sg = dev < 0 ? -1.0 : 1.0;
                if (a > p.deadBand)
                {
                    double gentle = std::min(a - p.deadBand, p.knee - p.deadBand) / (p.knee - p.deadBand) * p.maxDev;
                    double strong = a > p.knee ? std::min((a - p.knee) / (1.0 - p.knee), 1.0) * (p.strongDev - p.maxDev) : 0.0;
                    ratio = 1.0 + sg * (gentle + strong);
                }
            }
            else if (dev > p.deadBand || dev < -p.deadBand)
                ratio = 1.0 + std::clamp(dev, -1.0, 1.0) * p.maxDev;
        }
        *ratioOut = ratio;
        size_t produced = 0;
        double ph = ratio == 1.0 ? 0.0 : phase;
        while (produced < frames)
        {
            size_t base = size_t(ph);
            double frac = ph - double(base);
            if (base >= q || (frac > 0.0 && base + 1 >= q))
                break;
            size_t i0 = (r + base) % cap, i1 = (r + base + 1) % cap;
            for (int c = 0; c < 2; ++c)
            {
                int16_t s0 = s[i0 * 2 + c], s1 = frac > 0.0 ? s[i1 * 2 + c] : s0;
                out[produced * 2 + c] = int16_t(std::lrint(s0 + (s1 - s0) * frac));
            }
            ++produced;
            ph += ratio;
        }
        size_t consumed = std::min(size_t(ph), q);
        phase = ratio == 1.0 ? 0.0 : ph - double(consumed);
        r = (r + consumed) % cap;
        if (produced < frames)
        {
            std::memset(out + produced * 2, 0, (frames - produced) * 4);
            starving = true;
            phase = 0.0;
            ++underruns;
        }
        return produced;
    }
};

// A scenario: game frames per second over time (one entry per 1/60 s slot: true = the game produced its frame).
struct Scenario
{
    const char *name;
    std::function<bool(int slot)> frameDone; // slot = 1/60 s step
    double drift = 0.0; // producer makes (1+drift) x normal audio per frame
};

struct Result
{
    double worstPitchPct = 0;  // largest speed change, in percent
    double offPitchMs = 0;     // time spent not at normal speed
    uint64_t underruns = 0;
    double silenceMs = 0;
    size_t dropped = 0;
};

// Game: on a completed frame pushes 800 frames (16.7 ms) of audio. Host: pulls 480 frames every 10 ms.
template <typename Ring, typename PopFn>
Result run(Ring &ring, PopFn pop, const Scenario &sc, int seconds)
{
    Result res;
    std::vector<int16_t> chunk(1600 * 2, 1000), out(480 * 2);
    double acc = 0.0;
    const int totalMs = seconds * 1000;
    int nextGameMs = 0, slot = 0;
    double gameClock = 0;
    for (int t = 0; t < totalMs; t += 10)
    {
        while (gameClock <= t)
        {
            if (sc.frameDone(slot))
            {
                acc += 800.0 * (1.0 + sc.drift);
                size_t n = size_t(acc);
                acc -= double(n);
                ring.push(chunk.data(), std::min<size_t>(n, 1600));
            }
            ++slot;
            gameClock += 1000.0 / 60.0;
        }
        (void)nextGameMs;
        double ratio = 1.0;
        size_t got = pop(out.data(), 480, &ratio);
        if (t == 8000)
        {
            res.underruns = ring.underruns;
            res.dropped = ring.droppedFrames;
        }
        if (t < 8000)
            continue; // let it settle first
        if (got < 480)
            res.silenceMs += 10.0 * (480 - got) / 480.0;
        if (ratio != 1.0)
        {
            res.offPitchMs += 10;
            res.worstPitchPct = std::max(res.worstPitchPct, std::fabs(ratio - 1.0) * 100.0);
        }
    }
    res.underruns = ring.underruns - res.underruns;
    res.dropped = ring.droppedFrames - res.dropped;
    return res;
}

int main()
{
    // Fight start dips: one stretch of N missed frames at 3 s, or a stretch of slow frames (57 fps for 2 s).
    std::vector<Scenario> scenarios = {
        {"steady 60", [](int) { return true; }},
        {"2 missed frames", [](int s) { return !(s >= 600 && s < 602); }},
        {"5 missed frames", [](int s) { return !(s >= 600 && s < 605); }},
        {"57 fps for 2 s", [](int s) { return !(s >= 600 && s < 720 && s % 20 == 0); }},
        {"57.8 fps for 5 s", [](int s) { return !(s >= 600 && s < 900 && s % 27 == 0); }},
        {"10 missed frames", [](int s) { return !(s >= 600 && s < 610); }},
        {"game audio 3% fast", [](int) { return true; }, 0.03},
        {"game audio 3% slow", [](int) { return true; }, -0.03},
        {"3% slow + 5 missed", [](int s) { return !(s >= 600 && s < 605); }, -0.03},
    };
    std::vector<Policy> policies = {
        {"current (100 ms target, +-10%, up to 5% speed)", kRate / 4, kRate / 25, kRate / 10, kRate / 5, 0.1, 0.05},
        {"A: same buffer, gentle catch-up (+-40%, up to 0.5%)", kRate / 4, kRate / 25, kRate / 10, kRate / 5, 0.4, 0.005},
        {"B: 150 ms target, +-40%, up to 0.5%", kRate * 2 / 5, kRate / 25, kRate * 3 / 20, kRate * 3 / 10, 0.4, 0.005},
        {"C: 150 ms target, +-40%, up to 1%", kRate * 2 / 5, kRate / 25, kRate * 3 / 20, kRate * 3 / 10, 0.4, 0.01},
        {"D: 150 ms, fill fully before playing, +-40%, up to 0.5%", kRate * 2 / 5, kRate * 3 / 20, kRate * 3 / 20, kRate * 3 / 10, 0.4, 0.005},
        {"E: 200 ms, fill fully before playing, +-40%, up to 0.5%", kRate / 2, kRate / 5, kRate / 5, kRate * 2 / 5, 0.4, 0.005},
        {"F: 150 ms, fill first, gentle to +-50% (0.5%), strong beyond (to 5%)", kRate * 2 / 5, kRate * 3 / 20, kRate * 3 / 20, kRate * 3 / 10, 0.1, 0.005, 0.5, 0.05},
        {"G: 200 ms, fill first, gentle to +-50% (0.5%), strong beyond (to 5%)", kRate / 2, kRate / 5, kRate / 5, kRate * 2 / 5, 0.1, 0.005, 0.5, 0.05},
    };

    // 1. The parameterised copy must match the real code for the current settings.
    for (const Scenario &sc : scenarios)
    {
        Spu2FrameRing real(kRate / 4, kRate / 25, kRate / 5, kRate / 10);
        SimRing copy(policies[0]);
        std::vector<int16_t> chunk(800 * 2), a(480 * 2), b(480 * 2);
        for (size_t i = 0; i < chunk.size(); ++i)
            chunk[i] = int16_t((i * 37) % 2000 - 1000);
        double clock = 0;
        int slot = 0;
        bool same = true;
        for (int t = 0; t < 10000 && same; t += 10)
        {
            while (clock <= t)
            {
                if (sc.frameDone(slot))
                {
                    real.push(chunk.data(), 800);
                    copy.push(chunk.data(), 800);
                }
                ++slot;
                clock += 1000.0 / 60.0;
            }
            double ratio;
            size_t ga = real.pop(a.data(), 480), gb = copy.pop(b.data(), 480, &ratio);
            same = ga == gb && a == b;
        }
        std::printf("copy matches real code, scenario %-18s: %s\n", sc.name, same ? "yes" : "NO");
    }
    std::printf("\n");

    for (const Policy &p : policies)
    {
        std::printf("%s (latency ~%zu ms)\n", p.name, p.target * 1000 / kRate);
        for (const Scenario &sc : scenarios)
        {
            SimRing ring(p);
            Result r = run(ring, [&](int16_t *o, size_t n, double *ra) { return ring.pop(o, n, ra); }, sc, 25);
            std::printf("  %-18s worst speed change %4.2f%%, off normal speed %5.0f ms, silent gaps %llu (%3.0f ms), skipped %4.0f ms\n", sc.name,
                        r.worstPitchPct, r.offPitchMs, (unsigned long long)r.underruns, r.silenceMs, r.dropped * 1000.0 / kRate);
        }
    }
}

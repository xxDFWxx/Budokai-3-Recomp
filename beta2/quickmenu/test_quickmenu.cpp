#include <cstdio>

#include "quickmenu_combo.h"
using namespace b3qm;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

// Runs 'frames' frames of 16 ms with 'raw' held; returns OR of game buttons and whether the panel opened.
struct Run { uint16_t game_or = 0; bool opened = false; int64_t t; };
static Run hold(QuickMenuCombo& q, int64_t& t, uint16_t raw, int frames) {
    Run r{};
    for (int i = 0; i < frames; i++) { auto o = q.update(raw, t); r.game_or |= o.game; r.opened |= o.open_panel; t += 16; }
    r.t = t;
    return r;
}

int main() {
    int64_t t = 0;
    {  // quick tap: never opens the panel, and the game gets Select (late, but it gets it)
        QuickMenuCombo q;
        auto a = hold(q, t, kSelect, 5);   // 80 ms held
        CHECK(!a.opened && !(a.game_or & kSelect));
        auto b = hold(q, t, 0, 3);         // released: forwarded now
        CHECK(!b.opened && (b.game_or & kSelect));
        hold(q, t, 0, 10);                 // the tap lasts about 100 ms...
        auto d = hold(q, t, 0, 5);         // ...and then it's let go
        CHECK(!(d.game_or & kSelect));
    }
    {  // hold: opens once, the game never sees Select
        QuickMenuCombo q;
        auto a = hold(q, t, kSelect, 40);  // 640 ms
        CHECK(a.opened && !(a.game_or & kSelect));
    }
    {  // Select+Start: opens straight away, in either order
        QuickMenuCombo q;
        auto a = hold(q, t, kSelect | kStart, 1);
        CHECK(a.opened && a.game_or == 0);
        QuickMenuCombo q2;
        hold(q2, t, kSelect, 3);
        auto b = hold(q2, t, kSelect | kStart, 1);
        CHECK(b.opened && !(b.game_or & kStart));
    }
    {  // a chord with another button goes to the game as a chord
        QuickMenuCombo q;
        hold(q, t, kSelect, 2);
        auto a = hold(q, t, kSelect | kCross, 3);
        CHECK(!a.opened && (a.game_or & kSelect) && (a.game_or & kCross));
        QuickMenuCombo q2;
        auto b = hold(q2, t, kSelect | kTriangle, 2);  // pressed together
        CHECK(!b.opened && (b.game_or & kSelect));
    }
    {  // other buttons are never delayed
        QuickMenuCombo q;
        auto a = hold(q, t, kCross | kLeft, 1);
        CHECK(a.game_or == (kCross | kLeft));
    }
    {  // after the panel closes, the button that closed it doesn't reach the game
        QuickMenuCombo q;
        hold(q, t, kSelect, 40);
        hold(q, t, 0, 2);
        q.panel_closed();
        auto a = hold(q, t, kCircle, 5);   // B still held from closing
        CHECK(a.game_or == 0);
        hold(q, t, 0, 1);
        auto b = hold(q, t, kCircle, 1);   // a new press reaches the game
        CHECK(b.game_or == kCircle);
    }
    {  // switched off: everything passes straight through
        ComboConfig c;
        c.enabled = false;
        QuickMenuCombo q(c);
        auto a = hold(q, t, kSelect, 40);
        CHECK(!a.opened && (a.game_or & kSelect));
    }
    {  // a long tap (300 ms) reaches the game for at least as long as it was held
        QuickMenuCombo q;
        hold(q, t, kSelect, 19);  // ~300 ms, under the 500 ms hold
        int frames_with_select = 0;
        for (int i = 0; i < 40; i++) { if (q.update(0, t).game & kSelect) frames_with_select++; t += 16; }
        CHECK(frames_with_select >= 18);
    }
    std::printf(fails ? "%d FAILED\n" : "all quick-menu checks passed\n", fails);
    return fails ? 1 : 0;
}

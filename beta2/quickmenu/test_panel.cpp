// Beta 2: tests for the quick menu panel model (quickmenu_panel.cpp). No window needed.
// g++ -std=c++17 -I<runtime>/src/lib/host <runtime>/src/lib/host/quickmenu_panel.cpp test_panel.cpp -o test_panel
#include "quickmenu_panel.h"
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace b3qm;
static int g_pass = 0, g_fail = 0;
#define CHECK(c) do { if (c) ++g_pass; else { ++g_fail; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static int rowIndex(const char *key)
{
    for (size_t i = 0; i < rows().size(); ++i)
        if (std::string(rows()[i].key) == key)
            return static_cast<int>(i);
    return -1;
}

// Press and release one button (two frames 20 ms apart), returning the press's event.
static PanelEvent tap(Panel &p, uint16_t b, int64_t &t)
{
    PanelEvent e = p.update(b, t += 20);
    p.update(0, t += 20);
    return e;
}

int main()
{
    int64_t t = 0;
    // Defaults and current values.
    {
        Panel p({{"volume", "70"}, {"sound_timing", "smooth200"}});
        CHECK(p.values().at("volume") == "70");
        CHECK(p.values().at("rumble") == "on" && p.values().at("widescreen") == "4:3" && p.values().at("upscale") == "1");
        CHECK(p.valueLabel(rows()[rowIndex("sound_timing")]) == "Steady");
        CHECK(p.changedKeys().empty());
    }
    // The Select that opened the panel (still held) doesn't close it; once released, Select closes.
    {
        Panel p({});
        CHECK(p.update(kPadSelect, t += 20).type == PanelEvent::None);
        CHECK(p.update(kPadSelect, t += 20).type == PanelEvent::None);
        CHECK(p.update(0, t += 20).type == PanelEvent::None);
        CHECK(tap(p, kPadSelect, t).type == PanelEvent::Close);
    }
    // Moving, wrapping, and changing a range with left/right.
    {
        Panel p({});
        p.update(0, t += 20);
        CHECK(p.selected() == 0);
        tap(p, kPadUp, t);
        CHECK(p.selected() == static_cast<int>(rows().size()) - 1); // wraps to Quit
        tap(p, kPadDown, t);
        tap(p, kPadDown, t);
        CHECK(p.selected() == rowIndex("volume"));
        PanelEvent e = tap(p, kPadLeft, t);
        CHECK(e.type == PanelEvent::Changed && e.key == "volume" && p.values().at("volume") == "90");
        tap(p, kPadRight, t);
        tap(p, kPadRight, t); // already 100: no change
        CHECK(p.values().at("volume") == "100");
        CHECK(p.changedKeys().size() == 1 && !p.nextStartPending());
    }
    // Holding Left repeats after a delay.
    {
        Panel p({});
        p.update(0, t += 20);
        p.select(rowIndex("volume"));
        p.update(kPadLeft, t += 20);          // 90
        for (int i = 0; i < 10; ++i)          // 200 ms: still before the repeat delay
            p.update(kPadLeft, t += 20);
        CHECK(p.values().at("volume") == "90");
        for (int i = 0; i < 30; ++i)          // 600 ms more: repeats
            p.update(kPadLeft, t += 20);
        CHECK(std::atoi(p.values().at("volume").c_str()) <= 60);
        p.update(0, t += 20);
    }
    // Choices: Cross and Right step forward, Left back, wrapping; next-start settings are flagged.
    {
        Panel p({});
        p.update(0, t += 20);
        p.select(rowIndex("widescreen"));
        tap(p, kPadCross, t);
        CHECK(p.values().at("widescreen") == "16:10");
        tap(p, kPadLeft, t);
        tap(p, kPadLeft, t);
        CHECK(p.values().at("widescreen") == "auto");
        CHECK(p.nextStartPending());
        p.select(rowIndex("sound_timing"));
        Panel q({{"sound_timing", "classic"}});
        q.update(0, t += 20);
        q.select(rowIndex("sound_timing"));
        tap(q, kPadRight, t);
        CHECK(q.values().at("sound_timing") == "steady"); // unlisted value -> first choice
    }
    // Back to the game, and quit needs two presses.
    {
        Panel p({});
        p.update(0, t += 20);
        CHECK(tap(p, kPadCross, t).type == PanelEvent::Close);
        p.select(rowIndex("quit"));
        CHECK(tap(p, kPadCross, t).type == PanelEvent::None && p.quitArmed());
        CHECK(tap(p, kPadCross, t).type == PanelEvent::Quit);
        p.select(rowIndex("quit"));
        tap(p, kPadCross, t);
        tap(p, kPadUp, t); // moving away disarms
        CHECK(!p.quitArmed());
        tap(p, kPadCircle, t);
    }
    // Circle and Start close.
    {
        Panel p({});
        p.update(0, t += 20);
        CHECK(tap(p, kPadCircle, t).type == PanelEvent::Close);
        Panel q({});
        q.update(0, t += 20);
        CHECK(tap(q, kPadStart, t).type == PanelEvent::Close);
    }
    // Saving to settings.txt.
    {
        const std::string old = "# Budokai 3 settings\nwidescreen = 16:10    # 4:3, 16:10, 16:9, auto\nupscale = 2\nVOLUME=40\nmystery = 1\n";
        const std::string out = setSettingsText(old, {{"volume", "70"}, {"rumble", "off"}, {"widescreen", "16:9"}});
        CHECK(out.find("# Budokai 3 settings\n") == 0);
        CHECK(out.find("widescreen = 16:9    # 4:3, 16:10, 16:9, auto\n") != std::string::npos);
        CHECK(out.find("volume = 70\n") != std::string::npos && out.find("VOLUME=40") == std::string::npos);
        CHECK(out.find("upscale = 2\n") != std::string::npos && out.find("mystery = 1\n") != std::string::npos);
        CHECK(out.find("rumble = off    # set in the quick menu\n") != std::string::npos);
        const std::string dup = setSettingsText("volume = 10\nvolume = 20\n", {{"volume", "30"}});
        CHECK(dup.find("volume = 30\n") == 0 && dup.find("# volume = 20") != std::string::npos);
        CHECK(setSettingsText("", {{"fxaa", "on"}}) == "fxaa = on    # set in the quick menu\n");
        CHECK(setSettingsText("a = 1", {}) == "a = 1\n");
    }
    // Opening the menu a second time shows this session's earlier changes (the Deck found it showed start-up values).
    {
        const std::vector<std::pair<std::string, std::string>> atStart = {{"volume", "100"}, {"rumble", "on"}, {"brightness", "50"}};
        Values session;
        Panel first(valuesNow(atStart, session));
        first.update(0, t += 20);
        first.select(rowIndex("volume"));
        tap(first, kPadLeft, t);
        tap(first, kPadLeft, t); // 80
        rememberChanges(first, &session);
        Panel second(valuesNow(atStart, session));
        CHECK(second.values().at("volume") == "80");
        CHECK(second.values().at("brightness") == "50");
        second.update(0, t += 20);
        second.select(rowIndex("brightness"));
        tap(second, kPadRight, t); // 55
        CHECK(second.changedKeys().size() == 1 && second.changedKeys()[0] == "brightness"); // volume isn't re-saved
        rememberChanges(second, &session);
        Panel third(valuesNow(atStart, session));
        CHECK(third.values().at("volume") == "80" && third.values().at("brightness") == "55");
        // Changing a value back to the start-up one is remembered too.
        third.update(0, t += 20);
        third.select(rowIndex("volume"));
        tap(third, kPadRight, t);
        tap(third, kPadRight, t); // 100
        rememberChanges(third, &session);
        CHECK(Panel(valuesNow(atStart, session)).values().at("volume") == "100");
    }
    // Restore defaults: asks twice, puts every setting back, marks only the ones that changed.
    {
        Panel p({{"volume", "60"}, {"rumble", "off"}, {"widescreen", "16:10"}, {"brightness", "50"}, {"sound_timing", "classic"}});
        p.update(0, t += 20);
        p.select(rowIndex("defaults"));
        CHECK(rowIndex("defaults") == rowIndex("quit") - 1);
        CHECK(tap(p, kPadCross, t).type == PanelEvent::None && p.defaultsArmed());
        CHECK(p.values().at("volume") == "60"); // nothing changes on the first press
        PanelEvent e = tap(p, kPadCross, t);
        CHECK(e.type == PanelEvent::Defaults && !p.defaultsArmed());
        CHECK(p.values().at("volume") == "100" && p.values().at("rumble") == "on" && p.values().at("widescreen") == "4:3" &&
              p.values().at("sound_timing") == "steady" && p.values().at("brightness") == "50");
        CHECK(p.lastDefaulted().size() == 4); // brightness was already 50
        CHECK(p.changedKeys().size() == 4 && p.nextStartPending()); // picture shape and sound timing apply next start
        // Moving away disarms it.
        Panel q({{"volume", "60"}});
        q.update(0, t += 20);
        q.select(rowIndex("defaults"));
        tap(q, kPadCross, t);
        tap(q, kPadUp, t);
        CHECK(!q.defaultsArmed());
        q.select(rowIndex("defaults"));
        CHECK(tap(q, kPadCross, t).type == PanelEvent::None); // has to ask again
        // With everything already at defaults, it changes nothing.
        Panel d({});
        d.update(0, t += 20);
        d.select(rowIndex("defaults"));
        tap(d, kPadCross, t);
        CHECK(tap(d, kPadCross, t).type == PanelEvent::Defaults && d.lastDefaulted().empty() && d.changedKeys().empty());
    }
    std::printf("%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}

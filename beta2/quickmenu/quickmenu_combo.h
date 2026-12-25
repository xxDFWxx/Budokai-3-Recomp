// Beta 2 prep: the button logic for the in-game quick menu (settings panel).
// Decided 2026-12-24: hold Select (about 0.5 s) or press Select+Start to open the panel, while a quick tap of Select
// still reaches the game (its "SELECT : Help"). Pure logic, no window or game code: feed it the pad's buttons each
// frame and send the game what it returns.
#pragma once
#include <cstdint>

namespace b3qm {
// PS2 pad bits (libpad order, pressed = 1).
enum : uint16_t {
    kSelect = 1u << 0, kL3 = 1u << 1, kR3 = 1u << 2, kStart = 1u << 3,
    kUp = 1u << 4, kRight = 1u << 5, kDown = 1u << 6, kLeft = 1u << 7,
    kL2 = 1u << 8, kR2 = 1u << 9, kL1 = 1u << 10, kR1 = 1u << 11,
    kTriangle = 1u << 12, kCircle = 1u << 13, kCross = 1u << 14, kSquare = 1u << 15,
};

struct ComboConfig {
    int hold_ms = 500;      // hold Select this long to open the panel
    int tap_ms = 100;       // a released quick tap reaches the game as a press this long
    bool enabled = true;    // off: every button goes straight to the game
};

struct ComboOutput {
    uint16_t game = 0;        // buttons the game should see this frame
    bool open_panel = false;  // true on the one frame the panel should open
};

class QuickMenuCombo {
public:
    explicit QuickMenuCombo(ComboConfig c = {}) : cfg_(c) {}
    // raw = the pad's buttons now; now_ms = a steady clock in milliseconds.
    ComboOutput update(uint16_t raw, int64_t now_ms);
    // Call when the panel closes: the game sees no buttons until every button is let go, so the press that closed
    // the panel (B, Select) doesn't also reach the game.
    void panel_closed();
    void set_config(ComboConfig c) { cfg_ = c; }

private:
    enum class State { Idle, SelectPending, ForwardTap, PassThrough, WaitRelease };
    ComboConfig cfg_;
    State st_ = State::Idle;
    int64_t t0_ = 0;          // when Select went down (pending) or the tap started (forwarding)
    int64_t pressed_for_ = 0; // how long the tapped Select was held, so the game gets at least that
    uint16_t prev_ = 0;
};
}  // namespace b3qm

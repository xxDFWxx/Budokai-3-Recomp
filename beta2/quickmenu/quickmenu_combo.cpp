#include "quickmenu_combo.h"

#include <algorithm>

namespace b3qm {
ComboOutput QuickMenuCombo::update(uint16_t raw, int64_t now) {
    ComboOutput out;
    const uint16_t pressed = raw & ~prev_;  // newly down this frame
    prev_ = raw;
    if (!cfg_.enabled) { st_ = State::Idle; out.game = raw; return out; }
    const uint16_t others = raw & ~kSelect;
    switch (st_) {
        case State::Idle:
            if (pressed & kSelect) {
                if (raw & kStart) { out.open_panel = true; st_ = State::WaitRelease; return out; }
                if (others) { st_ = State::PassThrough; out.game = raw; return out; }  // part of a chord: the game's
                st_ = State::SelectPending;
                t0_ = now;
                out.game = others;  // Select held back for now
                return out;
            }
            out.game = raw;
            return out;
        case State::SelectPending:
            if (!(raw & kSelect)) {  // released before the hold time: a tap, so the game gets it now
                st_ = State::ForwardTap;
                pressed_for_ = now - t0_;
                t0_ = now;
                out.game = raw | kSelect;
                return out;
            }
            if (raw & kStart) { out.open_panel = true; st_ = State::WaitRelease; return out; }
            if (pressed & ~kSelect) { st_ = State::PassThrough; out.game = raw; return out; }  // chord after all
            if (now - t0_ >= cfg_.hold_ms) { out.open_panel = true; st_ = State::WaitRelease; return out; }
            out.game = others;
            return out;
        case State::ForwardTap:
            if (now - t0_ >= std::max<int64_t>(cfg_.tap_ms, pressed_for_)) {
                st_ = State::Idle;
                return update(raw, now);  // handle this frame's buttons normally (prev_ already updated)
            }
            out.game = raw | kSelect;
            return out;
        case State::PassThrough:
            if (!(raw & kSelect)) st_ = State::Idle;
            out.game = raw;
            return out;
        case State::WaitRelease:
            if (raw == 0) st_ = State::Idle;
            return out;  // nothing reaches the game
    }
    out.game = raw;
    return out;
}

void QuickMenuCombo::panel_closed() { st_ = State::WaitRelease; }
}  // namespace b3qm

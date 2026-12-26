// Drawing and input for the launcher: a fixed 1280x800 canvas (the Steam Deck's screen) scaled to the window,
// controller first (D-pad/stick, A, B, X, Select), keyboard and mouse too.
#pragma once
#include <map>
#include <string>
#include <vector>

#include "raylib.h"

namespace b3ui {
inline constexpr int kW = 1280, kH = 800;

namespace col {
inline const Color bg{16, 18, 24, 255};
inline const Color panel{28, 32, 42, 255};
inline const Color panel_hi{44, 50, 66, 255};
inline const Color accent{242, 140, 40, 255};     // orange
inline const Color accent_dim{150, 88, 30, 255};
inline const Color text{236, 238, 242, 255};
inline const Color muted{150, 156, 170, 255};
inline const Color good{110, 200, 120, 255};
inline const Color bad{235, 95, 85, 255};
}  // namespace col

struct Input {
    bool up = false, down = false, left = false, right = false;  // with key-repeat
    bool accept = false, back = false, alt = false;               // A / Enter, B / Esc / Backspace, X
    bool options_held = false;                                    // Select or B or Shift held (splash)
    Vector2 mouse{-1, -1};                                        // on the 1280x800 canvas
    bool mouse_moved = false, click = false;
    float wheel = 0;
    bool using_mouse = false;                                     // last input came from the mouse
};

class Ui {
public:
    void init();
    void shutdown();
    void begin_frame();   // reads input, starts drawing onto the canvas
    void end_frame();     // scales the canvas into the window
    void slow_frames() { slow_ = true; }  // this frame may be followed by a pause: 15 a second instead of 60
    const Input& in() const { return in_; }
    void consume();       // forget this frame's presses (after a screen change, so one press doesn't act twice)
    void set_input(const Input& i) { in_ = i; }

    // Text. Sizes: 22 small, 28 body, 36 heading, 56 title.
    void text(const std::string& s, float x, float y, float size, Color c) const;
    void text_center(const std::string& s, float cx, float y, float size, Color c) const;
    float measure(const std::string& s, float size) const;
    // Wraps into lines no wider than w; returns the height used. max_lines 0 = no limit (adds "..." when cut).
    float text_wrapped(const std::string& s, float x, float y, float w, float size, Color c, int max_lines = 0) const;
    std::vector<std::string> wrap(const std::string& s, float w, float size) const;

    void header(const std::string& title, const std::string& subtitle = "") const;
    // Bottom bar of controller prompts, e.g. {{"A", "Select"}, {"B", "Back"}}.
    void prompts(const std::vector<std::pair<std::string, std::string>>& p) const;
    void progress_bar(float x, float y, float w, float h, double f) const;
    void spinner(float cx, float cy, float r) const;

    struct Item {
        std::string label;
        std::string value;        // shown on the right, with arrows when adjustable
        bool adjustable = false;  // left/right change it
        bool enabled = true;
        std::string note;         // small grey line under the label
    };
    enum class Act { None, Activate, Left, Right };
    // A vertical list. Handles up/down (wrapping), mouse hover/click, A and left/right. Returns what happened to
    // item *sel. Scrolls when it doesn't fit in 'h'.
    Act menu(const std::vector<Item>& items, int* sel, float x, float y, float w, float h, float row_h = 64);

private:
    Font font_{};
    bool own_font_ = false;
    RenderTexture2D canvas_{};
    Input in_;
    float hold_[4] = {0, 0, 0, 0};  // repeat timers: up, down, left, right
    Vector2 last_mouse_{-1, -1};
    int frame_ = 0;               // the mouse is ignored for the first frames (its start position isn't a choice)
    bool slow_ = false, was_slow_ = false;
    std::map<long, int> scroll_;  // per menu (keyed by its position)
};
}  // namespace b3ui

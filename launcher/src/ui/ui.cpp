#include "ui.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>

#include "core/proc.h"
#include "core/util.h"

namespace b3ui {
namespace {
std::vector<std::string> font_candidates() {
    std::vector<std::string> c;
    if (const char* f = std::getenv("B3_FONT")) c.push_back(f);
    std::string out;
    if (b3::run_and_wait({"fc-match", "-f", "%{file}", "sans-serif:style=Regular"}, &out, 5) == 0 && !out.empty())
        c.push_back(b3::trim(out));
    for (const char* p : {"/usr/share/fonts/noto/NotoSans-Regular.ttf", "/usr/share/fonts/TTF/DejaVuSans.ttf",
                          "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
                          "/usr/share/fonts/liberation/LiberationSans-Regular.ttf",
                          "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf"})
        c.push_back(p);
    return c;
}
}  // namespace

void Ui::init() {
    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_VSYNC_HINT | FLAG_MSAA_4X_HINT);
    SetTraceLogLevel(LOG_WARNING);
    InitWindow(kW, kH, "Budokai 3 (Recomp)");
    SetExitKey(KEY_NULL);  // Esc means Back, not quit
    SetTargetFPS(60);
    canvas_ = LoadRenderTexture(kW, kH);
    SetTextureFilter(canvas_.texture, TEXTURE_FILTER_BILINEAR);
    // ASCII, Latin-1 and a few punctuation marks for release notes.
    std::vector<int> cps;
    for (int c = 32; c < 127; c++) cps.push_back(c);
    for (int c = 160; c < 256; c++) cps.push_back(c);
    for (int c : {0x2013, 0x2014, 0x2018, 0x2019, 0x201C, 0x201D, 0x2026, 0x2022}) cps.push_back(c);
    for (const auto& path : font_candidates()) {
        std::error_code ec;
        if (path.empty() || !std::filesystem::exists(path, ec)) continue;
        Font f = LoadFontEx(path.c_str(), 64, cps.data(), static_cast<int>(cps.size()));
        if (f.texture.id != 0 && f.glyphCount > 0 && f.glyphs && f.glyphs['A' - 32].advanceX > 0) {
            font_ = f;
            own_font_ = true;
            break;
        }
        UnloadFont(f);
    }
    if (!own_font_) font_ = GetFontDefault();
    SetTextureFilter(font_.texture, TEXTURE_FILTER_BILINEAR);
}

void Ui::shutdown() {
    if (own_font_) UnloadFont(font_);
    UnloadRenderTexture(canvas_);
    CloseWindow();
}

void Ui::begin_frame() {
    const float dt = GetFrameTime();
    Input n;
    // Mouse position on the canvas
    const float sw = static_cast<float>(GetScreenWidth()), sh = static_cast<float>(GetScreenHeight());
    const float scale = std::min(sw / kW, sh / kH);
    const float ox = (sw - kW * scale) / 2, oy = (sh - kH * scale) / 2;
    Vector2 m = GetMousePosition();
    n.mouse = {(m.x - ox) / scale, (m.y - oy) / scale};
    n.mouse_moved = (std::fabs(m.x - last_mouse_.x) + std::fabs(m.y - last_mouse_.y)) > 2 && last_mouse_.x >= 0 && frame_ > 30;
    frame_++;
    last_mouse_ = m;
    n.click = IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && frame_ > 30;
    n.wheel = GetMouseWheelMove();

    bool held[4] = {IsKeyDown(KEY_UP) || IsKeyDown(KEY_W), IsKeyDown(KEY_DOWN) || IsKeyDown(KEY_S),
                    IsKeyDown(KEY_LEFT) || IsKeyDown(KEY_A), IsKeyDown(KEY_RIGHT) || IsKeyDown(KEY_D)};
    n.accept = IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER) || IsKeyPressed(KEY_SPACE);
    n.back = IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_BACKSPACE);
    n.alt = IsKeyPressed(KEY_X);
    n.options_held = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_ESCAPE);
    for (int g = 0; g < 4; g++) {
        if (!IsGamepadAvailable(g)) continue;
        held[0] |= IsGamepadButtonDown(g, GAMEPAD_BUTTON_LEFT_FACE_UP) || GetGamepadAxisMovement(g, GAMEPAD_AXIS_LEFT_Y) < -0.55f;
        held[1] |= IsGamepadButtonDown(g, GAMEPAD_BUTTON_LEFT_FACE_DOWN) || GetGamepadAxisMovement(g, GAMEPAD_AXIS_LEFT_Y) > 0.55f;
        held[2] |= IsGamepadButtonDown(g, GAMEPAD_BUTTON_LEFT_FACE_LEFT) || GetGamepadAxisMovement(g, GAMEPAD_AXIS_LEFT_X) < -0.55f;
        held[3] |= IsGamepadButtonDown(g, GAMEPAD_BUTTON_LEFT_FACE_RIGHT) || GetGamepadAxisMovement(g, GAMEPAD_AXIS_LEFT_X) > 0.55f;
        n.accept |= IsGamepadButtonPressed(g, GAMEPAD_BUTTON_RIGHT_FACE_DOWN);
        n.back |= IsGamepadButtonPressed(g, GAMEPAD_BUTTON_RIGHT_FACE_RIGHT);
        n.alt |= IsGamepadButtonPressed(g, GAMEPAD_BUTTON_RIGHT_FACE_LEFT);
        n.options_held |= IsGamepadButtonDown(g, GAMEPAD_BUTTON_MIDDLE_LEFT) || IsGamepadButtonDown(g, GAMEPAD_BUTTON_RIGHT_FACE_RIGHT);
    }
    bool* out[4] = {&n.up, &n.down, &n.left, &n.right};
    for (int i = 0; i < 4; i++) {
        if (!held[i]) { hold_[i] = 0; continue; }
        if (hold_[i] == 0) *out[i] = true;                   // first press
        const float before = hold_[i];
        hold_[i] += dt;
        // repeat after 0.35 s, then every 0.09 s
        if (before >= 0.35f && std::floor((before - 0.35f) / 0.09f) != std::floor((hold_[i] - 0.35f) / 0.09f)) *out[i] = true;
        if (before < 0.35f && hold_[i] >= 0.35f) *out[i] = true;
    }
    const bool pad_or_key = n.up || n.down || n.left || n.right || n.accept || n.back || n.alt;
    n.using_mouse = pad_or_key ? false : (n.mouse_moved || n.click || n.wheel != 0) ? true : in_.using_mouse;
    in_ = n;

    BeginTextureMode(canvas_);
    ClearBackground(col::bg);
}

void Ui::consume() {
    Input n;
    n.mouse = in_.mouse;
    n.using_mouse = in_.using_mouse;
    n.options_held = in_.options_held;
    in_ = n;
}

void Ui::end_frame() {
    EndTextureMode();
    BeginDrawing();
    ClearBackground(BLACK);
    const float sw = static_cast<float>(GetScreenWidth()), sh = static_cast<float>(GetScreenHeight());
    const float scale = std::min(sw / kW, sh / kH);
    const Rectangle src{0, 0, static_cast<float>(kW), -static_cast<float>(kH)};
    const Rectangle dst{(sw - kW * scale) / 2, (sh - kH * scale) / 2, kW * scale, kH * scale};
    DrawTexturePro(canvas_.texture, src, dst, {0, 0}, 0, WHITE);
    EndDrawing();
    if (slow_ != was_slow_) SetTargetFPS(slow_ ? 15 : 60);
    was_slow_ = slow_;
    slow_ = false;
}

void Ui::text(const std::string& s, float x, float y, float size, Color c) const {
    DrawTextEx(font_, s.c_str(), {std::round(x), std::round(y)}, size, size / 32.0f, c);
}

float Ui::measure(const std::string& s, float size) const { return MeasureTextEx(font_, s.c_str(), size, size / 32.0f).x; }

void Ui::text_center(const std::string& s, float cx, float y, float size, Color c) const {
    text(s, cx - measure(s, size) / 2, y, size, c);
}

std::vector<std::string> Ui::wrap(const std::string& s, float w, float size) const {
    std::vector<std::string> lines;
    for (const auto& para : b3::split_lines(s)) {
        if (b3::trim(para).empty()) { lines.emplace_back(); continue; }
        std::string cur;
        size_t i = 0;
        while (i < para.size()) {
            size_t sp = para.find(' ', i);
            std::string word = para.substr(i, sp == std::string::npos ? std::string::npos : sp - i);
            i = sp == std::string::npos ? para.size() : sp + 1;
            std::string trial = cur.empty() ? word : cur + " " + word;
            if (!cur.empty() && measure(trial, size) > w) { lines.push_back(cur); cur = word; }
            else cur = trial;
            // a single word wider than the line (a long path): cut it
            while (measure(cur, size) > w && cur.size() > 8) {
                size_t cut = cur.size();
                while (cut > 1 && measure(cur.substr(0, cut), size) > w) cut--;
                lines.push_back(cur.substr(0, cut));
                cur = cur.substr(cut);
            }
        }
        lines.push_back(cur);
    }
    return lines;
}

float Ui::text_wrapped(const std::string& s, float x, float y, float w, float size, Color c, int max_lines) const {
    auto lines = wrap(s, w, size);
    const float lh = size * 1.3f;
    int n = 0;
    for (size_t i = 0; i < lines.size(); i++) {
        if (max_lines > 0 && n == max_lines - 1 && i + 1 < lines.size()) { text(lines[i] + " ...", x, y + n * lh, size, c); n++; break; }
        text(lines[i], x, y + n * lh, size, c);
        n++;
    }
    return n * lh;
}

void Ui::header(const std::string& title, const std::string& subtitle) const {
    DrawRectangle(0, 0, kW, 4, col::accent);
    text(title, 64, 44, 48, col::text);
    if (!subtitle.empty()) text(subtitle, 66, 102, 26, col::muted);
}

void Ui::prompts(const std::vector<std::pair<std::string, std::string>>& p) const {
    DrawRectangle(0, kH - 64, kW, 64, col::panel);
    float x = kW - 48;
    for (auto it = p.rbegin(); it != p.rend(); ++it) {
        const float lw = measure(it->second, 24);
        x -= lw;
        text(it->second, x, kH - 46, 24, col::text);
        x -= 44;
        DrawCircle(static_cast<int>(x + 17), kH - 32, 17, col::panel_hi);
        DrawCircleLines(static_cast<int>(x + 17), kH - 32, 17, col::muted);
        text_center(it->first, x + 17, kH - 45, 22, col::text);
        x -= 36;
    }
}

void Ui::progress_bar(float x, float y, float w, float h, double f) const {
    f = std::clamp(f, 0.0, 1.0);
    DrawRectangleRounded({x, y, w, h}, 0.5f, 8, col::panel_hi);
    if (f > 0) DrawRectangleRounded({x, y, std::max(h, static_cast<float>(w * f)), h}, 0.5f, 8, col::accent);
}

void Ui::spinner(float cx, float cy, float r) const {
    const float t = static_cast<float>(GetTime());
    for (int i = 0; i < 8; i++) {
        const float a = t * 4.0f + i * 0.785f;
        const unsigned char alpha = static_cast<unsigned char>(60 + 195 * i / 7);
        DrawCircleV({cx + std::cos(a) * r, cy + std::sin(a) * r}, r * 0.18f, Color{242, 140, 40, alpha});
    }
}

Ui::Act Ui::menu(const std::vector<Item>& items, int* sel, float x, float y, float w, float h, float row_h) {
    if (items.empty()) return Act::None;
    const int n = static_cast<int>(items.size());
    int& menu_scroll_ = scroll_[static_cast<long>(y) * 4096 + static_cast<long>(x)];
    *sel = std::clamp(*sel, 0, n - 1);
    // skip disabled items when moving
    auto step = [&](int d) {
        for (int k = 0; k < n; k++) {
            *sel = (*sel + d + n) % n;
            if (items[*sel].enabled) break;
        }
    };
    if (!items[*sel].enabled) step(1);  // never rest on a greyed-out item
    if (in_.up) step(-1);
    if (in_.down) step(1);
    const int visible = std::max(1, static_cast<int>(h / row_h));
    if (in_.wheel != 0 && n > visible) menu_scroll_ = std::clamp(menu_scroll_ - static_cast<int>(in_.wheel), 0, n - visible);
    if (*sel < menu_scroll_) menu_scroll_ = *sel;
    if (*sel >= menu_scroll_ + visible) menu_scroll_ = *sel - visible + 1;

    Act act = Act::None;
    for (int i = menu_scroll_; i < std::min(n, menu_scroll_ + visible); i++) {
        const float ry = y + (i - menu_scroll_) * row_h;
        const Rectangle r{x, ry, w, row_h - 8};
        const bool hover = in_.using_mouse && CheckCollisionPointRec(in_.mouse, r) && items[i].enabled;
        if (hover && in_.mouse_moved) *sel = i;
        const bool focused = (i == *sel);
        DrawRectangleRounded(r, 0.18f, 8, focused ? col::panel_hi : col::panel);
        if (focused) DrawRectangleRounded({x, ry, 6, row_h - 8}, 0.5f, 4, col::accent);
        const Color tc = items[i].enabled ? col::text : col::muted;
        const bool has_note = !items[i].note.empty();
        const float ty = ry + (row_h - 8) / 2 - (has_note ? 26 : 15);
        text(items[i].label, x + 28, ty, 28, tc);
        if (has_note) text(items[i].note, x + 28, ty + 34, 20, col::muted);
        if (!items[i].value.empty()) {
            const float vw = measure(items[i].value, 28);
            float vx = x + w - 32 - vw;
            if (items[i].adjustable) {
                const float cy = ry + (row_h - 8) / 2;
                const Color ac = focused ? col::accent : col::muted;
                DrawTriangle({x + w - 26, cy - 10}, {x + w - 26, cy + 10}, {x + w - 12, cy}, ac);  // right
                vx -= 18;
                DrawTriangle({vx - 26, cy}, {vx - 12, cy + 10}, {vx - 12, cy - 10}, ac);           // left
            }
            text(items[i].value, vx, ry + (row_h - 8) / 2 - 15, 28, focused ? col::accent : col::muted);
        }
        if (hover && in_.click) {
            *sel = i;
            if (items[i].adjustable) {
                act = Act::Right;  // a click steps to the next value
            } else {
                act = Act::Activate;
            }
        }
    }
    if (n > visible) {  // scroll bar
        const float bh = h * visible / n, by = y + (h - bh) * menu_scroll_ / std::max(1, n - visible);
        DrawRectangleRounded({x + w + 10, by, 6, bh}, 0.5f, 4, col::panel_hi);
    }
    if (act == Act::None && items[*sel].enabled) {
        if (in_.accept) act = items[*sel].adjustable ? Act::Right : Act::Activate;
        else if (items[*sel].adjustable && in_.left) act = Act::Left;
        else if (items[*sel].adjustable && in_.right) act = Act::Right;
    }
    return act;
}
}  // namespace b3ui

// Keyboard and mouse play ([keyboard] in the settings file): keys press the console controller's buttons and move
// its left stick, on player 1's port (or player 2's), together with any controller there. The keys are read only
// while the game window has the focus, and the mouse buttons only with the pointer over the picture.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <chrono>
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "app/app.h"
#include "core/input.h"
#include "core/keys.h"
#include "core/log.h"

namespace keys {

std::atomic<bool> g_used{false};  // a key or mouse button has pressed something since the start

namespace {

// each action's keys, as virtual-key codes, from the settings at the first read
struct Bindings {
    std::vector<uint8_t> vk[kCount];
};

std::string Trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

// parsed again when a key setting changes (settings reloaded or edited while the game runs); the parsed list is
// swapped in whole, so a reader on another thread never sees one half built
const Bindings& Get() {
    static std::mutex m;
    static std::string src[kCount];
    static std::shared_ptr<const Bindings> cur;
    static thread_local std::shared_ptr<const Bindings> held;   // keeps the list a caller got alive until its next read
    std::lock_guard lock(m);
    const app::Settings& s = app::Get();
    bool same = cur != nullptr;
    for (uint32_t a = 0; same && a < kCount; a++) same = src[a] == s.keys[a];
    if (!same) {
        auto nbp = std::make_shared<Bindings>();
        Bindings& nb = *nbp;
        for (uint32_t a = 0; a < kCount; a++) {
            const std::string& text = s.keys[a];
            size_t start = 0;
            while (start <= text.size()) {
                size_t comma = text.find(',', start);
                std::string name = Trim(text.substr(start, comma == std::string::npos ? std::string::npos : comma - start));
                start = comma == std::string::npos ? text.size() + 1 : comma + 1;
                if (name.empty()) continue;
                bool found = false;
                for (const Key& k : kKeys)
                    if (_stricmp(k.name, name.c_str()) == 0) {
                        nb.vk[a].push_back(k.vk);
                        found = true;
                    }
                if (!found) LOGW("keyboard: unknown key \"%s\" for %s", name.c_str(), kSettingKeys[a]);
            }
        }
        LOGR("keyboard: %s, player %u", s.keyboard ? "on" : "off", s.keyboard_player);
        for (uint32_t a = 0; a < kCount; a++) src[a] = s.keys[a];
        cur = std::move(nbp);
    }
    held = cur;
    return *held;
}

// keys held as the in-game menu opened or closed: not read again until let go (Esc closing it would pause the game)
std::atomic<uint64_t> g_swallowed[4];

// keys pressed since the keyboard player's pad was last read (window thread: Latch): a tap shorter than the game's
// frame still counts
std::atomic<uint64_t> g_latched[4];

// the mouse since the pad was last read (window thread: Mouse): raw movement in counts, wheel notches
std::atomic<int32_t> g_mouse_dx{0}, g_mouse_dy{0}, g_wheel{0};
float g_aim_x = 0, g_aim_y = 0;  // the aim the mouse holds the stick at, easing back when it stops
float g_cam_x = 0, g_cam_y = 0;  // the same for the camera (the right stick, mouse_camera)

// latched: the taps since the last read, taken all at once (Merge): a tap that arrives while the keys are being read
// is kept for the next read instead of being cleared unseen (audit, 19 Nov)
bool Down(uint8_t vk, bool mouse_ok, const uint64_t* latched) {
    bool mouse = vk <= 0x06 && vk != 0x03;
    if (mouse && !mouse_ok) return false;
    bool down = (GetAsyncKeyState(vk) & 0x8000) != 0 || (latched[vk >> 6] & (1ull << (vk & 63)));
    uint64_t bit = 1ull << (vk & 63);
    std::atomic<uint64_t>& w = g_swallowed[vk >> 6];
    if (w.load() & bit) {
        if (down) return false;
        w &= ~bit;
    }
    return down;
}

}  // namespace

void Latch(uint32_t vk) {
    auto one = [](uint32_t v) { g_latched[(v >> 6) & 3] |= 1ull << (v & 63); };
    // the window's messages name Shift, Ctrl and Alt without a side: both sides count
    if (vk == VK_SHIFT) one(VK_LSHIFT), one(VK_RSHIFT);
    else if (vk == VK_CONTROL) one(VK_LCONTROL), one(VK_RCONTROL);
    else if (vk == VK_MENU) one(VK_LMENU), one(VK_RMENU);
    else if (vk < 256) one(vk);
}

void Mouse(void* hwnd, uint32_t msg, uintptr_t wp, intptr_t lp) {
    static bool registered = false;
    if (!registered && hwnd) {
        RAWINPUTDEVICE d{0x01, 0x02, 0, static_cast<HWND>(hwnd)};  // generic desktop, mouse; no RIDEV_NOLEGACY
        registered = RegisterRawInputDevices(&d, 1, sizeof d) != FALSE;
    }
    if (msg == WM_INPUT) {
        RAWINPUT r;
        UINT size = sizeof r;
        if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lp), RID_INPUT, &r, &size, sizeof(RAWINPUTHEADER)) != UINT(-1) &&
            r.header.dwType == RIM_TYPEMOUSE && !(r.data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE)) {
            g_mouse_dx += r.data.mouse.lLastX;
            g_mouse_dy += r.data.mouse.lLastY;
        }
    } else if (msg == WM_MOUSEWHEEL) {
        g_wheel += GET_WHEEL_DELTA_WPARAM(wp);   // raw: a smooth wheel's small steps add up to a notch (Merge)
    }
    (void)wp;
}

void Swallow() {
    for (auto& w : g_latched) w = 0;
    for (const Key& k : kKeys)
        if (GetAsyncKeyState(k.vk) & 0x8000) g_swallowed[k.vk >> 6] |= 1ull << (k.vk & 63);
}

bool Claims(int port) {
    const app::Settings& s = app::Get();
    return s.keyboard && uint32_t(port) + 1 == s.keyboard_player;
}

bool Over() {
    HWND w = static_cast<HWND>(app::Window());
    if (!w || GetForegroundWindow() != w) return false;
    POINT p;
    RECT r;
    if (!GetCursorPos(&p) || !ScreenToClient(w, &p) || !GetClientRect(w, &r)) return false;
    return p.x >= r.left && p.x < r.right && p.y >= r.top && p.y < r.bottom;
}

// input::Poll, after the game's own changes to the pad (kGame.pad): the keys go on top, so a layout made for the
// controller does not move them
void Merge(int port, input::Pad& p) {
    const app::Settings& s = app::Get();
    if (!s.keyboard || uint32_t(port) + 1 != s.keyboard_player) return;
    const Bindings& b = Get();
    p.connected = true;  // the game sees a controller on the port, so the keys work without one plugged in
    HWND w = static_cast<HWND>(app::Window());
    // a wheel notch is a tap of WheelUp or WheelDown, for moves bound to the wheel (#115), held for three reads so a
    // game reading its pad less often than this runs (logic at 30, picture at 120) still sees it
    static int wheel_up = 0, wheel_down = 0;
    if (!w || GetForegroundWindow() != w || app::OverlayOpen()) {
        // the mouse's movement and wheel meanwhile (scrolling the F10 menu, another window) don't reach the game later,
        // nor the rest of a notch begun before (it went on pressing for two reads after the F10 menu closed)
        g_mouse_dx = 0;
        g_mouse_dy = 0;
        g_wheel = 0;
        wheel_up = wheel_down = 0;
        return;
    }
    bool mouse_ok = Over();
    bool menus = app::kGame.in_menus && app::kGame.in_menus();
    // the wheel and the right click in the menus: a game that can't tell its menus (The Fellowship) has them whenever
    // its world isn't on screen (#115: the wheel did nothing in its menus)
    bool mouse_menus = menus || (!app::kGame.in_menus && app::kGame.camera_live && !app::kGame.camera_live());
    bool held[kCount] = {};
    bool any = false;
    bool right_click = false;  // the right button held, in the menus going back instead of its action
    uint64_t latched[4];
    for (int i = 0; i < 4; i++) latched[i] = g_latched[i].exchange(0);
    int32_t dx = g_mouse_dx.exchange(0), dy = g_mouse_dy.exchange(0), raw = g_wheel.exchange(0);
    int32_t wheel = raw / WHEEL_DELTA;   // whole notches; the rest waits for the next steps
    if (!mouse_ok) dx = dy = wheel = raw = 0;
    if (raw % WHEEL_DELTA) g_wheel += raw % WHEEL_DELTA;
    if (!mouse_ok) wheel_up = wheel_down = 0;   // the pointer off the window: no notch carries on
    if (wheel > 0) wheel_up = 3;
    if (wheel < 0) wheel_down = 3;
    if (wheel_up > 0) { latched[0] |= 1ull << 0x0E; wheel_up--; }
    if (wheel_down > 0) { latched[0] |= 1ull << 0x0F; wheel_down--; }
    for (uint32_t a = 0; a < kCount; a++)
        for (uint8_t vk : b.vk[a]) {
            if (mouse_menus && s.mouse_menus && vk == VK_RBUTTON) {
                right_click = right_click || Down(vk, mouse_ok, latched);
                continue;
            }
            if (Down(vk, mouse_ok, latched)) {
                held[a] = true;
                any = true;
            }
        }
    if (mouse_menus && s.mouse_menus) {
        if (right_click) held[kB] = any = true;
        if (wheel > 0) held[kDpadUp] = any = true;
        if (wheel < 0) held[kDpadDown] = any = true;
    }
    // the mouse's movement as a rate, counts per 60th of a second: read once a frame, the same hand movement gave half
    // the tilt at 120 fps that it gave at 60, so the mouse felt slower the faster the game ran (#115)
    // A fine clock: GetTickCount64 moves in 15.6 ms steps, which made the same movement give up to four times the tilt
    // on alternate frames (review, 28 Nov)
    static std::chrono::steady_clock::time_point last{};
    auto now = std::chrono::steady_clock::now();
    float per = last.time_since_epoch().count() ? std::chrono::duration<float>(now - last).count() * 60.0f : 1.0f;
    last = now;
    per = std::max(0.25f, std::min(4.0f, per));
    // mouse aiming: while the ranged attack's keys are held, the mouse's movement holds the left stick over, as far as
    // it moved (about 40 counts for full tilt at 100%), easing back over a few frames when it stops
    float ax = 0, ay = 0;
    if (s.mouse_aim && !menus && held[kLeftTrigger]) {
        float k = float(s.mouse_sensitivity) / 100.0f / 40.0f;
        auto toward = [](float cur, float want) {
            float v = want != 0 ? want : cur * 0.6f;
            return std::fabs(v) < 0.02f ? 0.0f : std::max(-1.0f, std::min(1.0f, v));
        };
        g_aim_x = toward(g_aim_x, float(dx) / per * k);
        g_aim_y = toward(g_aim_y, float(s.mouse_invert_y ? dy : -dy) / per * k);
        ax = g_aim_x;
        ay = g_aim_y;
        if (ax != 0 || ay != 0) any = true;
    } else {
        g_aim_x = g_aim_y = 0;
    }
    // mouse camera (#106): otherwise the mouse's movement holds the right stick over the same way, in games whose right
    // stick turns a free camera
    float cx = 0, cy = 0;
    if (app::kGame.mouse_camera && s.mouse_camera && !menus && !held[kLeftTrigger] &&
        (!app::kGame.camera_live || app::kGame.camera_live())) {
        float k = float(s.mouse_sensitivity) / 100.0f / 40.0f;
        auto toward = [](float cur, float want) {
            float v = want != 0 ? want : cur * 0.6f;
            return std::fabs(v) < 0.02f ? 0.0f : std::max(-1.0f, std::min(1.0f, v));
        };
        // the mouse's own invert, the game's stick orientation and the game's camera invert settings (#106 again: the
        // mouse camera was upside down in The Fellowship, and its invert settings left the mouse as it was)
        bool flip_y = s.mouse_invert_y != app::kGame.mouse_camera_flip_y;
        if (app::kGame.camera_invert && s.invert_camera_y) flip_y = !flip_y;
        bool flip_x = app::kGame.mouse_camera_flip_x;
        if (app::kGame.camera_invert && s.invert_camera_x) flip_x = !flip_x;
        g_cam_x = toward(g_cam_x, float(flip_x ? -dx : dx) / per * k);
        g_cam_y = toward(g_cam_y, float(flip_y ? dy : -dy) / per * k);
        cx = g_cam_x;
        cy = g_cam_y;
        if (cx != 0 || cy != 0) any = true;
    } else {
        g_cam_x = g_cam_y = 0;
    }
    if (!any) return;
    if (!g_used.exchange(true)) LOGR("keyboard: first key press");
    // in the game's menus Esc (Start's keys) goes back, and Enter (A's) goes on the way those menus take it
    if (menus) {
        bool start = held[kStart];
        if (app::kGame.menu_accept_start) {
            held[kStart] = held[kA];
            held[kA] = false;
        } else {
            held[kStart] = app::kGame.menu_start_with_a && held[kA] &&
                           (!app::kGame.start_with_a_now || app::kGame.start_with_a_now());
        }
        held[kB] = held[kB] || start;
    }
    // the left stick: the keys' direction at full tilt (a diagonal no further than a straight push), part way with walk (half, or the game's walk_tilt)
    int mx = int(held[kMoveRight]) - int(held[kMoveLeft]), my = int(held[kMoveUp]) - int(held[kMoveDown]);
    if (mx || my) {
        float walk = app::kGame.walk_tilt > 0.0f ? app::kGame.walk_tilt : 0.5f;
        float len = held[kWalk] ? walk : 1.0f;
        // a diagonal no further than a straight push; a game's own walk tilt is per direction (each way past its threshold)
        if (mx && my && !(held[kWalk] && app::kGame.walk_tilt > 0.0f)) len *= 0.70710678f;
        p.lx = int16_t(std::lround(mx * len * 32767));
        p.ly = int16_t(std::lround(my * len * 32767));
    } else if (ax != 0 || ay != 0) {
        p.lx = int16_t(std::lround(ax * 32767));
        p.ly = int16_t(std::lround(ay * 32767));
    }
    if (cx != 0 || cy != 0) {   // (a controller's own right stick, when it's pushed further, wins)
        int16_t rx = int16_t(std::lround(cx * 32767)), ry = int16_t(std::lround(cy * 32767));
        if (std::abs(int(rx)) > std::abs(int(p.rx))) p.rx = rx;
        if (std::abs(int(ry)) > std::abs(int(p.ry))) p.ry = ry;
    }
    // the analog buttons, A B X Y black white left trigger right trigger, as input::Pad::analog
    for (uint32_t i = 0; i < 8; i++)
        if (held[kA + i]) p.analog[i] = 255;
    // dpad up/down/left/right, start, back, left thumb, right thumb, as input::Pad::buttons
    const Action bits[8] = {kDpadUp, kDpadDown, kDpadLeft, kDpadRight, kStart, kBack, kLeftStick, kRightStick};
    for (int i = 0; i < 8; i++)
        if (held[bits[i]]) p.buttons |= uint16_t(1u << i);
}

// the first key bound to an action, for the game's button prompts and the overlay; empty when none
std::string FirstKey(Action a) {
    const std::string& text = app::Get().keys[a];
    size_t comma = text.find(',');
    return Trim(comma == std::string::npos ? text : text.substr(0, comma));
}

}  // namespace keys

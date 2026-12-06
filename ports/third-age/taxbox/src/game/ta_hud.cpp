// The Third Age: [graphics] hud_edges, as Return of the King's port has it (same engine family, same placement).
//
// The game draws its 2D (HUD, text, menus) through an orthographic projection (0x1896A0, from the matrix at
// 0x2704F0), which the SDK reports to gpu::g_ortho_place with each draw's extent. Without hud_edges the menus are
// stretched with the 16:9 frame, and the HUD in play keeps its 4:3 shape in the middle (GitHub #37). With hud_edges, in play, HUD pieces keep their 4:3 shape and each group of
// pieces near a side moves out to that edge; groups in the middle stay centred. Pieces are grouped by touching boxes
// of the frame before (the HUD barely moves between frames), as ROTK does. Left alone: the front end, movies, fades
// and other draws across the whole screen, copies of the screen, and wide bands.
#include <algorithm>
#include <atomic>
#include <functional>
#include <vector>

#include "app/app.h"
#include "gpu/backend.h"
#include "gpu/common.h"
#include "gpu/texture.h"
#include "gpu/vertex.h"

namespace ta {
bool g_hud_edges = false;            // [graphics] hud_edges
std::atomic<uint32_t> g_frame_no{0};  // counted at each frame's end (ta_framerate.cpp TA_FrameWait)
bool InMenus();                       // ta_state.cpp
}

namespace {
struct Box {
    float x0, x1, y0, y1;
    int side = 0;
};
struct Groups {
    uint32_t frame = ~0u;
    std::vector<Box> drawn, groups;
} g_groups;

void MakeGroups() {
    std::vector<Box>& d = g_groups.drawn;
    std::vector<int> group(d.size());
    for (size_t i = 0; i < d.size(); i++) group[i] = int(i);
    std::function<int(int)> find = [&](int i) { return group[size_t(i)] == i ? i : group[size_t(i)] = find(group[size_t(i)]); };
    constexpr float kGap = 0.04f;
    for (size_t i = 0; i < d.size(); i++)
        for (size_t j = i + 1; j < d.size(); j++)
            if (d[i].x0 <= d[j].x1 + kGap && d[j].x0 <= d[i].x1 + kGap && d[i].y0 <= d[j].y1 + kGap && d[j].y0 <= d[i].y1 + kGap)
                group[size_t(find(int(i)))] = find(int(j));
    std::vector<Box> box(d.size(), Box{1e9f, -1e9f, 1e9f, -1e9f});
    for (size_t i = 0; i < d.size(); i++) {
        Box& g = box[size_t(find(int(i)))];
        g = {std::min(g.x0, d[i].x0), std::max(g.x1, d[i].x1), std::min(g.y0, d[i].y0), std::max(g.y1, d[i].y1)};
    }
    g_groups.groups.clear();
    for (size_t i = 0; i < d.size(); i++) {
        if (find(int(i)) != int(i)) continue;
        Box g = box[i];
        g.side = g.x0 < -0.5f && g.x1 < 0.1f ? -1 : g.x1 > 0.5f && g.x0 > -0.1f ? 1 : 0;
        g_groups.groups.push_back(g);
    }
    d.clear();
}

bool Place2D(const gpu::State& s, float x0, float x1, float y0, float y1, float& a, float& b) {
    if (!app::Widescreen() || gpu::g_movie.load()) return false;
    // an ultrawide screen (wider than 16:9, GitHub #35): the 3D fills it, the 2D (menus, text, HUD) is held at 16:9 in
    // the middle, as ROTK's port does, or text would be stretched to more than twice its width
    float frame = app::FrameAspect();
    bool ultra = frame > 16.0f / 9.0f + 0.01f;
    bool edges = ta::g_hud_edges && !ta::InMenus();
    // a 16:9 screen without hud_edges: the menus stretch with the frame as before; the HUD in play keeps its 4:3
    // shape, centred (GitHub #37: it was stretched sideways)
    if (!edges && !ultra && ta::InMenus()) return false;
    uint32_t w, h;
    gpu::SurfaceSize(s.rt, w, h);
    if (w != 640 || h != 480) return false;  // the screen, not a texture the game draws into
    uint32_t now = ta::g_frame_no.load();
    if (now != g_groups.frame) {
        g_groups.frame = now;
        MakeGroups();
    }
    bool spans = x0 <= -0.98f && x1 >= 0.98f, tall = y0 <= -0.98f && y1 >= 0.98f;
    gpu::TextureDesc d{};
    bool textured = s.textures[0] && gpu::Describe(s.textures[0], d);
    // a vertex program's 2D piece (gpu::g_ortho_place_programs): the HUD's and menus' pictures, bars and highlights
    bool program = (s.vs_handle & 1) && s.vs && !s.vs->program.empty();
    // the minimap's dark backing (GitHub #119, 1.9.12's and 1.9.13's snapshots): an untextured quad as wide as (at
    // some angles also as tall as) the screen, turned
    // with the map, clipped to the map's circle by the depth its mask wrote just before (a depth test other than
    // ALWAYS). Left wide, its turned edge crossed the circle at some angles and cut the backing off; it moves with
    // the map. It tests LESSEQUAL against that mask without writing depth; a fade or a full-screen overlay doesn't.
    // 1.9.13 also asked for it not to be full height, and at the angles where it was, it stayed wide.
    bool masked = s.rs[gpu::kRsZEnable] && gpu::SimpleState(s, gpu::kMZFunc) == 0x203 && !gpu::SimpleState(s, gpu::kMZWriteEnable);
    if (!textured) {  // untextured: fades, flat overlays
        if (spans && !masked) return false;
        // hud_edges in play: the fixed pipeline's flat overlays as before (review, 1.7.6); a program's (a bar, a
        // highlight band) is a HUD piece and moves with its group below
        if (edges && !program && !masked) return false;
        if (!edges) {
            // the same shape as the textured pieces they sit behind: menus up to 21:9, the HUD 4:3 (#37)
            a = (ta::InMenus() ? std::min(frame, 21.0f / 9.0f) : 4.0f / 3.0f) / frame;
            b = 0;
            return true;
        }
    }
    if (textured && d.width >= 640 && d.height >= 480) return false;        // a copy of the screen
    bool edge_y = y0 <= -0.98f || y1 >= 0.98f;
    bool band = (y1 - y0) < 0.5f && edge_y;
    if (spans && (tall || band)) return false;
    if (!spans && (x0 <= -0.98f || x1 >= 0.98f) && edge_y && band && (x1 - x0) >= 0.8f) return false;
    // a 16:9 screen in play: a piece across the whole width (a dialog or subtitle backdrop, a bar) keeps the width, as
    // before #37's change (review)
    if (!edges && !ultra && spans) return false;
    if (!edges) {  // without hud_edges: the HUD keeps its 4:3 shape, centred (#37); menus up to 21:9 (#35)
        a = (ta::InMenus() ? std::min(frame, 21.0f / 9.0f) : 4.0f / 3.0f) / frame;
        b = 0;
        if (ta::InMenus() && a < 0.999f) gpu::g_frame_sides = a;  // black beyond it
        return true;
    }
    a = (4.0f / 3.0f) / frame;
    g_groups.drawn.push_back({x0, x1, y0, y1});
    float cx = (x0 + x1) / 2, cy = (y0 + y1) / 2;
    int side = 2;
    for (const Box& g : g_groups.groups)
        if (cx >= g.x0 && cx <= g.x1 && cy >= g.y0 && cy <= g.y1) side = g.side;
    if (side == 2)
        for (const Box& g : g_groups.groups)
            if (x0 <= g.x1 && g.x0 <= x1 && y0 <= g.y1 && g.y0 <= y1) side = g.side;
    if (side == 2) side = x0 < -0.5f && x1 < 0.1f ? -1 : x1 > 0.5f && x0 > -0.1f ? 1 : 0;
    b = side < 0 ? a - 1 : side > 0 ? 1 - a : 0;
    return true;
}
}  // namespace

namespace ta {
void InitHud() {
    gpu::g_ortho_place = Place2D;
    // the HUD's and the menus' pictures (portraits, boxes, bars, the minimap) are drawn through vertex programs, their
    // text through the fixed pipeline: both are placed, or the text keeps its 4:3 shape in the middle while the
    // pictures stretch with the frame and nothing lines up (GitHub #95; job 442's capture)
    gpu::g_ortho_place_programs = true;
}
}  // namespace ta

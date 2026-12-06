#pragma once
#include <algorithm>
#include <atomic>
#include <string>
#include <deque>
#include <vector>
#include <filesystem>
#include <mutex>
#include <cstdint>
#include <memory>

#include "gpu/state.h"

namespace gpu {

// D3DCLEAR flags as the XDK defines them
enum : uint32_t {
    kClearTarget = 0xF0,  // ARGB channels
    kClearZ = 0x01,
    kClearStencil = 0x02,
};

class Backend {
public:
    virtual ~Backend() = default;
    // the title's back buffer size, the output window may differ
    virtual bool Init(uint32_t width, uint32_t height) = 0;
    // why Init returned false, for the log; null when it gave no reason
    virtual const char* InitError() const { return nullptr; }
    // rects: count D3DRECTs (4 x int32), null for the whole viewport
    virtual void Clear(const State& s, uint32_t count, const uint8_t* rects, uint32_t flags, uint32_t color, float z,
                       uint32_t stencil) = 0;
    // indices: the title's 16 bit indices, null for non indexed draws, then start is the first vertex
    virtual void Draw(const State& s, uint32_t prim, uint32_t start, uint32_t count, const uint8_t* indices) = 0;
    virtual void Copy(const Surface& src, const Surface& dst, uint32_t count, uint32_t src_rects_va,
                      uint32_t dst_points_va) = 0;
    virtual void Present(const Surface& front) = 0;
    // on the game's own thread, once a frame after its Present (and the frame cap): where the game's next frame
    // starts, so frame generation's latency markers and the Reflex / XeLL sleep time the game, not the renderer
    virtual void GameFrame() {}
    // on the game's own thread, just before each Present it asks for (swap: the Swap's own, not a re-shown picture
    // while the game is held): frame generation numbers each frame here, so the game thread's markers and the
    // renderer's carry the same number for the same frame
    virtual void PresentQueued(bool /*swap*/) {}
    // the CPU is about to touch this resource's memory: write GPU results back first
    virtual void Sync(uint32_t data_va, uint32_t size) = 0;
    // a lock that does not wait for the GPU (NOOVERWRITE): a result a frame or two old is what the console gives too
    virtual void SyncLate(uint32_t data_va) = 0;
    // SyncLate in two for the render thread: DeliverLate (any thread) writes the newest finished copy to guest memory,
    // false when there is none recent; RecordLate (in order with the draws) starts a copy for a later lock
    virtual bool DeliverLate(uint32_t) { return false; }
    virtual void RecordLate(uint32_t) {}
    virtual void Flush() = 0;
    virtual void SetGamma(const uint8_t* ramp /*3 x 256*/) = 0;

    // the XDK's visibility tests: the pixels drawn that pass the depth and stencil tests between Begin and End, which
    // names the test. QueryResult gives the newest finished count for the index, in the title's pixels; false while
    // none has finished. Read from the title's thread while the draws go on.
    virtual void BeginQuery() {}
    virtual void EndQuery(uint32_t /*index*/) {}
    virtual bool QueryResult(uint32_t /*index*/, uint32_t& /*pixels*/) { return false; }
    virtual bool Queries() const { return false; }  // counts them at all

    // the XDK's fences and busy checks against the render thread; a backend that draws at once is never behind
    virtual uint32_t Fence() { return ++fence_; }
    virtual bool FencePending(uint32_t) { return false; }
    virtual void WaitFence(uint32_t) {}
    virtual bool Busy(uint32_t /*resource*/) { return false; }
    virtual void WaitResource(uint32_t /*resource*/) {}

private:
    uint32_t fence_ = 0;
};

std::unique_ptr<Backend> CreateBackend();
// the Direct3D 12 backend (gpu/d3d12.cpp); CreateBackend (gpu/backend.cpp) picks it
std::unique_ptr<Backend> CreateD3D12Backend();
// the Vulkan backend (gpu/vk.cpp), [graphics] renderer = 1; when its Init fails the caller takes Direct3D 12 instead
std::unique_ptr<Backend> CreateVulkanBackend();
// the same backend driven from a thread of its own: calls return once recorded
std::unique_ptr<Backend> CreateThreadedBackend(std::unique_ptr<Backend> inner);

// perf diagnostic: the title's thread recording for the render thread, and waiting on it
inline std::atomic<uint64_t> g_perf_capture_ns{0}, g_perf_wait_ns{0}, g_perf_waits{0};
inline std::atomic<uint64_t> g_perf_wait_kind_ns[6];  // read-back, resource, fence, flush, copy, next frame
inline std::atomic<uint64_t> g_perf_sync_late{0}, g_perf_sync_block{0};  // read-backs the title waited for, by cause

// \ (or M) in a test run (XBE_CAPTURE_DIR, capture.bat): save the next frame, every draw and target, under diag::CaptureDir
inline std::atomic<bool> g_capture{false};
// \ (the key above Enter): the next frame as shown, a PNG in app::ScreenshotDir
inline std::atomic<bool> g_screenshot{false};
// Test runs (renderer comparisons): XBE_SHOT_FRAMES=900,1200 asks for a screenshot at those presented frames, so a
// Direct3D 12 and a Vulkan run shoot the same moment of a scene (a pad script's SHOT is by the clock). Called once a
// frame before each Present; nothing happens without the variable.
void ShotAtFrame();
// [ : sharpening off while held off, to compare; a press switches it back on
inline std::atomic<bool> g_sharpen_off{false};
// F8: texture pack replacements off (the game's own textures drawn), to compare; a press switches them back on
inline std::atomic<bool> g_pack_off{false};
// F7: a comparison pair of screenshots: this frame as it is, the next with texture packs the other way round (then back)
inline std::atomic<bool> g_pack_pair{false};
// a game's request (any thread): the movie picture now on, at its kept size with its black film bars cut off, written
// as a PNG to this path (the launcher's backgrounds). Taken once at the next presented movie frame that isn't nearly
// black; the path is then cleared. Empty: none. Direct3D 12 only.
inline std::mutex g_art_shot_lock;
inline std::string g_art_shot;
// the game shows a full-screen movie (its frame fills the back buffer): presented by [graphics] movie_display,
// movie_sharpening and cutscene_audio_delay instead of as a game frame
inline std::atomic<bool> g_movie{false};
// set by a game: how movie_display "fit" shows the movie on screen. kMovieFit: film bars above and below, its middle
// 16:9 is shown; kMovieWide: a widescreen film squeezed into the 4:3 frame (anamorphic), the whole frame shown 16:9;
// kMovie43: a 4:3 picture, shown 4:3
constexpr uint32_t kMovieFit = 0, kMovieWide = 1, kMovie43 = 2;
inline std::atomic<uint32_t> g_movie_shape{kMovieFit};
// frames the renderer has presented (both backends, on the thread that draws): for draw observers that count per frame
// (g_draw_observer runs a frame or two behind the game's own Present when the render thread is on)
inline std::atomic<uint32_t> g_backend_presents{0};
// the frames presented a second, as the renderer last counted them (half a second at a time): for the snapshot
inline std::atomic<float> g_backend_fps{0.0f};
// the snapshot (\ pressed, app main.cpp): the game frames still to log in full (each game Present counts one down,
// d3d8.cpp), and where its capture goes (set before g_capture; the renderer takes it, or makes its own folder)
inline std::atomic<int> g_snapshot_frames{0};
std::filesystem::path NewCaptureDir();   // common.cpp
// each game frame's time (d3d8 Swap calls NoteFrame), the last 4096 kept for the snapshot (\): milliseconds, oldest first
void NoteFrame();
std::vector<float> RecentFrameTimes();
inline std::mutex g_snapshot_m;
inline std::filesystem::path g_snapshot_dir;
inline std::filesystem::path g_snapshot_recent_dir;   // \: the last seconds' pictures go here (backends take it)
// \: for the next seconds every frame logs what it did to surfaces other than the screen: draws and clears into each
// target (with the first texture read), copies between surfaces and the CPU's locks (#122: what a page turn does to
// The Fellowship of the Ring's journal pages). The steady clock's ms until then, 0 when off (xdk/d3d8.cpp)
inline std::atomic<int64_t> g_trace_targets_until{0};
// set by a game: where kMovieFit's window sits, its bottom edge as a share of the frame's height (0: centred). A
// movie whose picture runs lower than a film's bars (a logo with a line of text at the bottom) keeps that line.
inline std::atomic<float> g_movie_fit_bottom{0.0f};
// set by a game: the widest kMovieFit goes on a wider screen, its films' own shape (16:9 unless set; ROTK's are 1.84:1)
inline std::atomic<float> g_movie_fit_max{16.0f / 9.0f};
// set by a game: how far kMovieFit zooms in past Fit (1: none), for films with bars wider than 16:9; the sides are
// cut off
inline std::atomic<float> g_movie_fit_zoom{1.0f};
// set by a game: draw on a second core (1), on the game's own thread (0), or the build's choice (-1). Read once, when
// the device is made (xdk/d3d8.cpp RenderThread).
inline std::atomic<int> g_render_thread{-1};
// kMovieFit's window top for a window that is `share` of the frame's height
inline float MovieFitTop(float share) {
    float b = g_movie_fit_bottom;
    if (b <= 0.0f) return 0.5f - share / 2;
    return std::clamp(b - share, 0.0f, 1.0f - share);
}
// set by a game that shows its 4:3 frame wider (app::FrameAspect): render targets get that much more width, so the
// frame is drawn at the screen's own resolution instead of stretched sideways. Off: targets keep the guest's shape.
inline std::atomic<bool> g_wide_targets{false};
// set by a game: called with each draw's state before it is drawn (to look at what the game draws). Null for none.
using DrawObserver = void (*)(const State& s);
inline DrawObserver g_draw_observer = nullptr;
// set by a game whose vertex programs carry their own projection: their 3D positions' x times this (4:3 / the frame's
// shape for widescreen), 0 to leave them; fixed function projections go through g_projection_hook instead
inline std::atomic<float> g_program_widen{0.0f};
// set by a game: a free camera test (The Two Towers, TT_FREECAM). The 3D is turned in the vertex shader: each 3D
// position back into the camera's view space (p11, p22: the projection's _11 and _22), turned by yaw and pitch
// (radians) about a point pivot units in front of the camera (0: the camera itself), and projected again; depth as
// a + b / z (reversed depth). Off while g_orbit_on is false.
inline std::atomic<bool> g_orbit_on{false};
inline std::atomic<float> g_orbit_yaw{0.0f}, g_orbit_pitch{0.0f}, g_orbit_pivot{0.0f};
inline std::atomic<float> g_orbit_p11{1.0f}, g_orbit_p22{1.0f}, g_orbit_a{0.0f}, g_orbit_b{0.0f};
// set by the render thread for the draw it is giving the backend: nothing but the draw's own data (vertex streams,
// indices) has changed since the draw before, no clear, copy or other command between them, so the backend may draw
// it with the shaders, pipeline, textures and constants it chose for that draw (D3D12: the repeat path). Render
// thread only; false without one.
inline bool g_draw_same_state = false;
// set by a game: alpha to coverage for cut-outs (leaves, grass, fences) when anti-aliasing is on
inline std::atomic<bool> g_alpha_edges{false};
// point sprites (D3DRS_POINTSPRITEENABLE) drawn as textured squares, as the console does; off: one pixel per point, as
// before. Set per game (GitHub #55: The Two Towers' map screen burns along its edges with them)
inline std::atomic<bool> g_point_sprites{false};
// set by a game: fixed function fog distances scaled by this (a longer draw distance), density divided by it
inline std::atomic<float> g_fog_scale{1.0f};
// ] : the colour look shown, from [graphics] colour_look at start, the key steps through them while playing
inline std::atomic<uint32_t> g_colour_look{0};
constexpr uint32_t kColourLooks = 4;

}  // namespace gpu

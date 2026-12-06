// Direct3D 8 (XDK 5849) entry points the title calls, implemented on the host renderer.
// Resource creation, locking and the XG helpers stay recompiled: they only manage memory.
#include <algorithm>
#include "core/state_gen.h"
#include <array>
#include <bitset>
#include <cstdlib>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <string>
#include <mutex>
#include <map>
#include <thread>
#include <unordered_map>
#include <unordered_set>

#include "app/app.h"
#include "core/diag.h"
#include "gpu/backend.h"
#include "gpu/texture.h"
#include "gpu/vertex.h"

namespace gpu::vk {
bool Probe();  // gpu/vk_probe.cpp
}
#include "kernel/kernel.h"
#include "kernel/lockstep.h"
#include "xdk/netplay.h"
#include "xdk/d3d8.h"
#include "xdk/hle.h"
#include "xdk/layout.h"

// LOG_FIRST_R: core/log.h

// testing: vertex logs for draws the frame captures don't show (pushed and UP vertices). Off unless XBE_CAPTURE_DIR
// is set; the first few of each kind, plus every one between XBE_VTX_LOG_START and XBE_VTX_LOG_END seconds
// (at most 600 lines)
static bool VtxLog(std::atomic<int>& first, int n) {
    // the snapshot's frames (\ pressed): every one, up to 400 lines a snapshot
    static std::atomic<int> snap_lines{0};
    static int snap_seen = 0;
    if (int f = gpu::g_snapshot_frames.load(); f > 0) {
        if (f == 3 && snap_seen != 3) snap_lines = 0;   // a new snapshot (main.cpp sets 3)
        snap_seen = f;
        return snap_lines.fetch_add(1) < 400;
    }
    if (diag::CaptureDir().empty()) return false;
    static const double s = std::getenv("XBE_VTX_LOG_START") ? std::atof(std::getenv("XBE_VTX_LOG_START")) : -1;
    static const double e = std::getenv("XBE_VTX_LOG_END") ? std::atof(std::getenv("XBE_VTX_LOG_END")) : -1;
    static const auto t0 = std::chrono::steady_clock::now();
    static std::atomic<int> windowed{0};
    if (first.fetch_add(1) < n) return true;
    double now = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    return now >= s && now <= e && windowed.fetch_add(1) < 600;
}



using namespace kernel;

// configs written before the SDK knew the name
#ifndef SYM_D3DDevice_DrawIndexedVerticesUP
#define SYM_D3DDevice_DrawIndexedVerticesUP FFFFFE10
#define HAS_D3DDevice_DrawIndexedVerticesUP 0
#endif
#ifndef SYM_D3D_CommonSetRenderTarget
#define SYM_D3D_CommonSetRenderTarget FFFFFE30
#define HAS_D3D_CommonSetRenderTarget 0
#endif
#ifndef SYM_D3DDevice_BeginPush
#define SYM_D3DDevice_BeginPush FFFFFE00
#define HAS_D3DDevice_BeginPush 0
#endif
#ifndef SYM_D3DDevice_EndPush
#define SYM_D3DDevice_EndPush FFFFFE01
#define HAS_D3DDevice_EndPush 0
#endif
// The Third Age (LTCG): its inlined library code reads the current vertex shader object at a device field
// (D3D_DeviceVertexShaderField, +0x794) that the console's CreateDevice points at a default shader
// (D3D_DefaultVertexShader, 0x2397F0). The host's CreateDevice clears the device, so it sets the same pointer.
#ifndef HAS_D3D_DefaultVertexShader
#define HAS_D3D_DefaultVertexShader 0
#define SYM_D3D_DefaultVertexShader 0
#endif
#ifndef HAS_D3D_DeviceVertexShaderField
#define HAS_D3D_DeviceVertexShaderField 0
#define SYM_D3D_DeviceVertexShaderField 0
#endif
#ifndef HAS_D3D_FvfShader
#define HAS_D3D_FvfShader 0
#endif
#ifndef SYM_D3DDevice_SetPalette
#define SYM_D3DDevice_SetPalette FFFFFE02
#define HAS_D3DDevice_SetPalette 0
#endif
#ifndef SYM_D3DDevice_GetVertexShaderFunction
#define SYM_D3DDevice_GetVertexShaderFunction FFFFFE03
#define HAS_D3DDevice_GetVertexShaderFunction 0
#endif

namespace d3d {

namespace {

// A/B switch: 0 draws on the title's thread, as before
#ifndef XBE_RENDER_THREAD
#define XBE_RENDER_THREAD 1
#endif
// XBE_RENDER_THREAD=0 or 1 in the environment overrides the build's choice, to compare the two without a rebuild
// then a game's setting (gpu::g_render_thread, [graphics] second_core: -1 not set), then the build's choice. Decided once,
// when the device is made (the settings are read by then), and kept.
bool RenderThread() {
    static const bool on = [] {
        const char* e = std::getenv("XBE_RENDER_THREAD");
        if (e) return e[0] != '0';
        int set = gpu::g_render_thread.load();
        return set >= 0 ? set != 0 : bool(XBE_RENDER_THREAD);
    }();
    return on;
}

// D3D globals of this build
constexpr uint32_t kDevice = SYM(D3D_Device);        // the static CDevice, g_pDevice points at it
constexpr uint32_t kDevicePtr = SYM(D3D_pDevice);
constexpr uint32_t kIndexData = SYM(D3D_IndexData);  // index data base the inline draws read
constexpr uint32_t kDirtyFlags = SYM(D3D_DirtyFlags);
constexpr uint32_t kTextureState = SYM(D3D_DeferredTextureState);  // [4][32]
constexpr uint32_t kRenderState = SYM(D3D_RenderState);            // [166]
constexpr uint32_t kStreams = SYM(D3D_Streams);                    // [16] stride, offset, buffer
constexpr uint32_t kSimpleEncode = SYM(D3D_SimpleRenderStateEncode);

// CDevice fields mirrored so the recompiled getters and resource code see what the XDK would
constexpr uint32_t kDevPush = XDK_CDevice_Push, kDevThreshold = XDK_CDevice_PushThreshold,
                   kDevBaseVertex = XDK_CDevice_BaseVertex, kDevIndexBuffer = XDK_CDevice_IndexBuffer,
                   kDevTextures = XDK_CDevice_Textures, kDevRenderTarget = XDK_CDevice_RenderTarget,
                   kDevDepth = XDK_CDevice_Depth, kDevSwapCount = XDK_CDevice_SwapCount,
                   kDevBackBuffer = XDK_CDevice_BackBuffer, kDevFrontBuffer = XDK_CDevice_FrontBuffer,
                   kDevZScale = XDK_CDevice_ZScale, kDevSuperX = XDK_CDevice_SuperSampleX,
                   kDevSuperY = XDK_CDevice_SuperSampleY, kDevTransforms = XDK_CDevice_Transforms,
                   kDevPalettes = XDK_CDevice_Palettes;
constexpr uint32_t kStageStates = XDK_TextureState_Stage, kStreamSize = XDK_Stream_Size;

gpu::State g_state;
std::unique_ptr<gpu::Backend> g_backend;
uint32_t g_screen_pixels = 640 * 480;  // the back buffer's, for visibility tests a backend cannot count
std::recursive_mutex g_lock;

std::unordered_map<uint32_t, std::shared_ptr<gpu::VertexShader>> g_vs;
// vertex program memory, see D3DDevice_LoadVertexShader: as the console has it, one run of instructions (4 dwords
// each) that a load overwrites only where the new program lands
std::vector<uint32_t> g_vs_words;      // 4 per instruction
std::vector<uint32_t> g_vs_word_type;  // per instruction: 1 + the type of the program that last wrote it (0: never written)
struct SelectedProgram {
    std::vector<uint32_t> run;  // the instructions it was made from (made again when the memory there changes)
    std::shared_ptr<gpu::VertexShader> vs;
};
std::map<std::pair<uint32_t, uint32_t>, SelectedProgram> g_vs_selected;  // (declaration, address)
// a program written into the memory at an address (LoadVertexShader, and SetVertexShader at 0 as the console's does)
// only the instructions the new program lands on change; a program loaded below that ran into them now runs into the
// new one (SelectVertexShader reads the memory as it is when it's selected)
void WriteProgramMemory(const gpu::VertexShader& vs, uint32_t address) {
    size_t n = vs.program.size() / 4;
    if (g_vs_word_type.size() < address + n) {
        g_vs_word_type.resize(address + n, 0);
        g_vs_words.resize((address + n) * 4, 0);
    }
    std::copy(vs.program.begin(), vs.program.begin() + n * 4, g_vs_words.begin() + size_t(address) * 4);
    std::fill(g_vs_word_type.begin() + address, g_vs_word_type.begin() + address + n, vs.program_type + 1);
}
std::unordered_map<uint32_t, std::shared_ptr<gpu::PixelShader>> g_ps;
std::array<uint32_t, 3> g_buffers{};  // front, back surfaces
uint32_t g_buffer_count = 2;
bool g_title_surfaces = false;  // the color buffers came from the title's present params
uint32_t g_depth = 0;
uint32_t g_scratch_push = 0, g_scratch_size = 0;
uint32_t g_walk = 0;  // first scratch command not read yet

uint32_t Dev(uint32_t off) { return R32(kDevice + off); }
void SetDev(uint32_t off, uint32_t v) { W32(kDevice + off, v); }

// The device's own references: a count in bits 19 to 22 of the resource's first dword. A surface's first one
// also holds its parent. The library's functions do it when the image has them, inlined ones are done here.
void AddRef(X86Context& ctx, uint32_t res) {
    if (!res) return;
#if HAS_D3D_InternalAddRef
    GUEST_CALL(D3D_InternalAddRef, ctx, {res});
#else
    (void)ctx;
    uint32_t common = R32(res);
    if (!(common & 0x780000) && (common & 0x70000) == 0x50000)
        if (uint32_t parent = R32(res + 0x14)) W32(parent, R32(parent) + 0x80000);
    W32(res, R32(res) + 0x80000);
#endif
}
void Release(X86Context& ctx, uint32_t res) {
    if (!res) return;
#if HAS_D3D_InternalRelease
    GUEST_CALL(D3D_InternalRelease, ctx, {res});
#else
    (void)ctx;
    // the library frees a resource nothing holds any more; without its function the memory stays
    auto drop = [](uint32_t r) {
        W32(r, R32(r) - 0x80000);
        if (!(R32(r) & 0x78FFFF)) LOG_FIRST(8, "d3d: resource %08X is not freed, the image has no D3D_InternalRelease", r);
    };
    uint32_t common = R32(res);
    if ((common & 0x780000) == 0x80000 && (common & 0x70000) == 0x50000)
        if (uint32_t parent = R32(res + 0x14)) drop(parent);
    drop(res);
#endif
}

void Walk(uint32_t end);

// Hardware commands a caller still pushes go to a scratch buffer, rewound at every request once Walk has read it
uint32_t ScratchPush(uint32_t bytes = 0) {
    Walk(Dev(kDevPush));
    uint32_t need = std::max<uint32_t>(0x10000, (bytes + 0x1FFF) & ~0xFFFu);
    if (need > g_scratch_size) {
        // the larger buffer first: when it can't be had, the old one stays (logged) rather than a push pointer of 0
        uint32_t larger = mem::AllocContiguous(need, 0, 0xFFFFFFFF, 0x1000);
        if (larger) {
            if (g_scratch_push) mem::FreeContiguous(g_scratch_push);
            g_scratch_push = larger;
            g_scratch_size = need;
        } else {
            LOG_FIRST(4, "d3d: no %u bytes for the push buffer, keeping %u", need, g_scratch_size);
        }
    }
    SetDev(kDevPush, g_scratch_push);
    SetDev(kDevThreshold, g_scratch_push + g_scratch_size - 0x1000);
    g_walk = g_scratch_push;
    return g_scratch_push;
}

gpu::Surface SurfaceOf(uint32_t header) {
    gpu::Surface s;
    s.header = header;
    if (header) {
        s.data = R32(header + 4);
        s.format = R32(header + 12);
        s.size = R32(header + 16);
    }
    return s;
}

uint32_t NewSurface(uint32_t w, uint32_t h, uint32_t fmt, uint32_t bpp) {
    uint32_t pitch = (w * bpp + 63) & ~63u;
    uint32_t data = mem::AllocContiguous(pitch * h, 0, 0xFFFFFFFF, 0x1000);
    uint32_t hdr = mem::AllocSystem(24);
    W32(hdr + 0, 0x000D0001);  // surface, one reference, one internal reference held by the device
    W32(hdr + 4, mem::PhysicalFromVirtual(data));
    W32(hdr + 8, 0);
    W32(hdr + 12, 0x00010021 | (fmt << 8));  // dma A, 2D, one level
    W32(hdr + 16, (w - 1) | (h - 1) << 12 | (pitch / 64 - 1) << 24);
    W32(hdr + 20, 0);
    return hdr;
}

bool g_walking = false;  // inside Walk: the commands it draws are its own

// The device lock, the title's own pushed commands since run first: a draw or state change it pushed itself comes
// before the call's own (The Fellowship of the Ring pushes Begin, inline vertices and End for its particles, then
// calls SetVertexShader for the next mesh; walked later, the particles took the mesh's shader)
struct DeviceLock {
    std::lock_guard<std::recursive_mutex> lock{g_lock};
    DeviceLock() {
        ++kernel::ls::t_keep_turn;  // lockstep: no turn passed while it's held (lockstep.h)
        if (!g_walking) Walk(Dev(kDevPush));
    }
    ~DeviceLock() { --kernel::ls::t_keep_turn; }
    DeviceLock(const DeviceLock&) = delete;
    DeviceLock& operator=(const DeviceLock&) = delete;
};

// the device's transforms as last taken (D3DTS 0-9: view, projection, texture 0-3, world 0-3), raw
float g_dev_transforms[10][16];

// a transform into the renderer's state: the projection through the widescreen hook
void TakeTransform(uint32_t t, const void* m) {
    if (static std::atomic<int> n{0}; VtxLog(n, 0)) {  // testing: which transform changes when, against the draws
        const float* f = static_cast<const float*>(m);
        LOGR("d3d: transform %u <- %g %g %g %g / %g %g %g %g / %g %g %g %g / %g %g %g %g%s", t, f[0], f[1], f[2], f[3], f[4],
             f[5], f[6], f[7], f[8], f[9], f[10], f[11], f[12], f[13], f[14], f[15], g_walking ? " (walking)" : "");
    }
    std::memcpy(g_dev_transforms[t], m, 64);
    uint32_t pc = t < 2 ? t + 2 : t < 6 ? t + 14 : t + 250;
    std::memcpy(g_state.transforms[pc].data(), m, 64);
    if (t == 1 && gpu::g_projection_hook) gpu::g_projection_hook(g_state.transforms[pc].data());
}

// a title's inlined SetTransform (The Third Age, LTCG: 0xCE06D, 0x1897B6 and more copy 16 dwords to the device
// and set its dirty flags) changes the device's copy without the library call: what changed is taken here, when the
// console would load it into the GPU (the library's flush). Taken at once instead, the fade it draws after Start
// with its own pushed vertices used the 3D camera's projection it had just stored and became a box in the top left.
void TakeTransformsNow() {
    if constexpr (kDevTransforms != 0xFFFFFFFFu) {
        std::lock_guard<std::recursive_mutex> lock{g_lock};
        for (uint32_t t = 0; t < 10; t++) {
            const void* m = HostPtr(kDevice + kDevTransforms + t * 64);
            if (std::memcmp(m, g_dev_transforms[t], 64)) {
                LOG_FIRST(1, "d3d: a transform the title set itself (inlined SetTransform), taken at the flush");
                TakeTransform(t, m);
            }
        }
    }
}

void SyncDeferred() {
    // what the title pushed itself since (constants its inlined SetVertexShaderConstant wrote, The Fellowship of the
    // Ring's movie quad's among them) comes before the draw
    if (!g_walking) Walk(Dev(kDevPush));
    // deferred states live in the title's memory, the inline SetRenderState and SetTextureStageState write them
    // a title's inlined SetTransform: taken at library draws and at the title's own flush (TakeDeviceTransforms),
    // not while its pushed vertices are walked. Job 076's log: The Third Age pushes each menu word right after
    // storing an identity view and then stores its 3D camera's view again before the next library call; taken
    // during the walk, the camera's view placed every word off its panel, so no menu had text. (0f76dd0 tried this
    // before the setters walked first, 2f8a798, and the menu then broke for that other reason.)
    if (!g_walking) TakeTransformsNow();
    for (uint32_t i = gpu::kRsDeferredFirst; i < gpu::kRsComplexFirst; i++) g_state.rs[i] = R32(kRenderState + i * 4);
    for (int s = 0; s < 4; s++)
        for (uint32_t i = 0; i < gpu::kTssBumpEnvMat00; i++) g_state.tss[s][i] = R32(kTextureState + (s * kStageStates + i) * 4);
}

float ZScale(const gpu::Surface& zs) {
    uint32_t f = zs.header ? (zs.format >> 8) & 0xFF : 0x2E;
    return f == 0x2C || f == 0x30 ? 65535.0f : 16777215.0f;
}

bool g_own_constants = false;  // D3DSCM_NORESERVEDCONSTANTS: c-38 and c-37 are the title's

// c-38 and c-37 hold the viewport scale and offset, as D3D_GetViewportOffsetAndScale computes them
void UpdateViewportConstants() {
    auto& v = g_state.viewport;
    g_state.zscale = ZScale(g_state.zs);
    float hw = v.w * 0.5f, hh = v.h * 0.5f;
    if (!g_own_constants) {
        g_state.vsc[58] = {hw, -hh, (v.max_z - v.min_z) * g_state.zscale, 0};
        g_state.vsc[59] = {v.x + g_state.ss_offset_x + hw, v.y + g_state.ss_offset_y + hh, v.min_z * g_state.zscale, 0};
    }
    // the viewport as the library's SetViewport stores it, for inlined readers
    if (XDK_CDevice_Viewport != xdk::kUnknown) {
        uint32_t p = kDevice + XDK_CDevice_Viewport;
        W32(p, v.x);
        W32(p + 4, v.y);
        W32(p + 8, v.w);
        W32(p + 12, v.h);
        std::memcpy(HostPtr(p + 16), &v.min_z, 4);
        std::memcpy(HostPtr(p + 20), &v.max_z, 4);
    }
}

void SetComplex(uint32_t rs, uint32_t v) {
    g_state.rs[rs] = v;
    W32(kRenderState + rs * 4, v);
}

// The library's default render and texture stage states; its pushes land in the scratch buffer
void ApplyDefaultStates(X86Context& ctx) {
#if HAS_D3D_InitDefaultState
    GUEST_CALL(D3D_InitDefaultState, ctx, {});
#else
    (void)ctx;
    LOG_FIRST(1, "d3d: the image has no D3D_InitDefaultState, default states were not applied");
#endif
}

constexpr bool kVBlank = XDK_CDevice_VBlankCount != xdk::kUnknown && XDK_CDevice_VBlankEvent != xdk::kUnknown &&
                         XDK_CDevice_VBlankCallback != xdk::kUnknown;

std::mutex g_blank_mutex;
std::condition_variable g_blank_cv;
uint64_t g_blank_seq = 0;

// what the library's vertical blank interrupt leaves for the title: count, event, callback
void VerticalBlank(X86Context& ctx) {
    using clock = std::chrono::steady_clock;
    uint32_t info = mem::AllocSystem(12), shown = 0;
    auto next = clock::now();
    int64_t next_v = kernel::ls::Now();  // lockstep: the next blank on virtual time (60 Hz exactly)
    const bool lockstep = kernel::ls::InTurn();
    for (;;) {
        if (lockstep) {
            next_v += 16666667;
            kernel::ls::Block([] { return false; }, next_v);
        } else {
            // fast forward (kernel::Speed): the blanks come that much sooner, so a game paced by them runs faster too
            next = std::max(next + std::chrono::microseconds(16667 / std::max(1u, kernel::Speed())), clock::now());
            std::this_thread::sleep_until(next);
            if (kernel::Frozen()) continue;  // paused: no blanks, as no time passes for the game
        }
        // counted for WaitVBlank first: a frame end that saw this blank's count and then waits must wait for the
        // next one, not wake on this one (review, 1.7.7)
        {
            std::lock_guard<std::mutex> l(g_blank_mutex);
            g_blank_seq++;
        }
        uint32_t count = Dev(XDK_CDevice_VBlankCount) + 1, swaps = Dev(kDevSwapCount);
        SetDev(XDK_CDevice_VBlankCount, count);
        ObjectRef event = FromPointer(kDevice + XDK_CDevice_VBlankEvent);
        SetEvent(*event);
        if (uint32_t callback = Dev(XDK_CDevice_VBlankCallback)) {
            // blank count, swaps shown, 1 when this blank showed one
            W32(info, count);
            W32(info + 4, swaps);
            W32(info + 8, swaps != shown);
            CallGuest(ctx, callback, {info});
        }
        shown = swaps;
        g_blank_cv.notify_all();
        // the title clears the event in its own memory before a wait, which the host object does not see
        if (lockstep)
            kernel::ls::Block([] { return false; }, next_v + 1000000);
        else
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        ResetEvent(*event);
    }
}

}  // namespace

gpu::State& State() { return g_state; }

uint32_t g_swap_blanks = 0;

void WaitVBlank(int max_ms) {
    if (kernel::ls::InTurn()) {
        uint64_t seen;
        {
            std::lock_guard<std::mutex> l(g_blank_mutex);
            seen = g_blank_seq;
        }
        kernel::ls::Block([&] {
            std::lock_guard<std::mutex> l(g_blank_mutex);
            return g_blank_seq != seen;
        }, kernel::ls::Now() + int64_t(max_ms) * 1000000);
        return;
    }
    std::unique_lock<std::mutex> l(g_blank_mutex);
    uint64_t seen = g_blank_seq;
    g_blank_cv.wait_for(l, std::chrono::milliseconds(max_ms), [&] { return g_blank_seq != seen; });
}
std::recursive_mutex& Lock() { return g_lock; }
// the title's own flush: the vertices it pushed before draw with what was flushed before, then what it stored since
// is taken (each pushed primitive of The Third Age's follows a call of its flush override)
void TakeDeviceTransforms() {
    DeviceLock lock;
    TakeTransformsNow();
}

}  // namespace d3d

using namespace d3d;

// device

HLE_STDCALL(Direct3D_CreateDevice, 6) {
    XDK_REQUIRE("d3d", XDK_DATA(D3D_Device), XDK_DATA(D3D_pDevice), XDK_DATA(D3D_DirtyFlags),
                XDK_DATA(D3D_DeferredTextureState), XDK_DATA(D3D_RenderState), XDK_DATA(D3D_Streams),
                XDK_DATA(D3D_SimpleRenderStateEncode));
    XDK_REQUIRE("d3d", XDK_KEY(CDevice_Push), XDK_KEY(CDevice_PushThreshold), XDK_KEY(CDevice_BaseVertex),
                XDK_KEY(CDevice_IndexBuffer), XDK_KEY(CDevice_ZScale), XDK_KEY(CDevice_SuperSampleX),
                XDK_KEY(CDevice_SuperSampleY), XDK_KEY(CDevice_Transforms), XDK_KEY(CDevice_Textures),
                XDK_KEY(CDevice_RenderTarget), XDK_KEY(CDevice_Depth), XDK_KEY(CDevice_BackBuffer),
                XDK_KEY(CDevice_FrontBuffer), XDK_KEY(CDevice_SwapCount), XDK_KEY(CDevice_Size),
                XDK_KEY(DirtyFlags_Texture), XDK_KEY(TextureState_Stage), XDK_KEY(Stream_Size),
                XDK_KEY(Stream_Stride), XDK_KEY(Stream_Buffer));
    DeviceLock lock;
    uint32_t pp = a[4];  // D3DPRESENT_PARAMETERS
    uint32_t w = R32(pp), h = R32(pp + 4), fmt = R32(pp + 8), count = std::max<uint32_t>(R32(pp + 12), 1);
    uint32_t auto_depth = R32(pp + 0x20), depth_fmt = R32(pp + 0x24), interval = R32(pp + 0x30);
    if (!w) w = 640;
    if (!h) h = 480;
    LOGI("d3d: CreateDevice %ux%u format %X buffers %u depth %u format %X interval %X flags %X", w, h, fmt, count,
         auto_depth, depth_fmt, interval, R32(pp + 0x28));
    // XBE_VULKAN_PROBE: what this PC's Vulkan offers, in the log (the Vulkan backend is being written)
    if (std::getenv("XBE_VULKAN_PROBE")) gpu::vk::Probe();
    std::memset(HostPtr(kDevice), 0, XDK_CDevice_Size);
    W32(kDevicePtr, kDevice);
#if HAS_D3D_DefaultVertexShader && HAS_D3D_DeviceVertexShaderField
    LOG_FIRST(1, "d3d: the device's vertex shader starts as the library's default (%08X at +%X)",
              SYM(D3D_DefaultVertexShader), SYM(D3D_DeviceVertexShaderField));
    W32(kDevice + SYM(D3D_DeviceVertexShaderField), SYM(D3D_DefaultVertexShader));
#endif
    ScratchPush();
    // the console's CreateDevice starts every transform as the identity (view, projection, texture 0-3, world 0-3):
    // a title that draws untransformed vertices before it sets any (The Third Age's logo movie, FVF XYZ) relies on
    // it. With zeros the movie's quad collapsed to a point and the film was black with its sound playing.
    LOG_FIRST(1, "d3d: transforms start as the identity");
    {
        static const float kIdentity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        for (uint32_t t = 0; t < 10; t++) {
            std::memcpy(HostPtr(kDevice + kDevTransforms + t * 64), kIdentity, 64);
            TakeTransform(t, kIdentity);
        }
    }

    uint32_t color_fmt = gpu::LinearColorFormat(fmt);
    g_buffer_count = std::min<uint32_t>(count + 1, 3);
    // BufferSurfaces[3] (+0x34) and DepthStencilSurface (+0x40): a title may hand the device its own surfaces, which
    // it then draws into and keeps pointers to (The Two Towers, XDK 4928); the XDK uses them instead of allocating
    uint32_t own = 0;
    for (uint32_t i = 0; i < g_buffer_count; i++) {
        uint32_t t = R32(pp + 0x34 + 4 * i);
        g_buffers[i] = t ? t : NewSurface(w, h, color_fmt, 4);
        own += t != 0;
    }
    g_title_surfaces = own == g_buffer_count;
    g_depth = R32(pp + 0x40);
    if (!g_depth && auto_depth) {
        uint32_t zf = gpu::LinearDepthFormat(depth_fmt);
        g_depth = NewSurface(w, h, zf, zf == 0x30 || zf == 0x31 ? 2 : 4);  // 0x30 LIN_D16, 0x31 LIN_F16
    }
    if (own || R32(pp + 0x40)) LOGI("d3d: title surfaces: %u color buffers, depth %08X", own, R32(pp + 0x40));
    if (!g_backend) {
        g_backend = gpu::CreateBackend();
        bool ok = g_backend->Init(w, h);
        if (!ok && app::Get().renderer == 1) {
            const char* why = g_backend->InitError();
            LOGR("vulkan: not used, Direct3D 12 instead: %s", why ? why : "it could not start");
            g_backend.reset();  // its window surface released before Direct3D 12 takes the window
            g_backend = gpu::CreateD3D12Backend();
            ok = g_backend->Init(w, h);
        } else if (!ok) {
            // Direct3D 12 couldn't start (no d3d12.dll, as under Wine with DXVK alone, or no capable driver):
            // Vulkan before giving up
            LOGR("d3d12: not used, Vulkan instead (no upscalers or frame generation there)");
            g_backend.reset();
            g_backend = gpu::CreateVulkanBackend();
            ok = g_backend->Init(w, h);
            if (ok) app::g_vulkan_fallback = true;   // the in-game corner note says so (review)
        }
        if (!ok) {
#ifdef _WIN32
            HMODULE nt = GetModuleHandleA("ntdll.dll");
            bool wine = nt && GetProcAddress(nt, "wine_get_version");
#else
            bool wine = false;  // (the Linux test build)
#endif
            // under Wine the driver isn't the problem: the Direct3D 12 translation layer is (review)
            app::Fail(app::kExitNoD3D12,
                      wine ? L"Neither Direct3D 12 nor Vulkan could start under Wine. On Linux and the Steam Deck, use "
                             L"Proton, or Wine with vkd3d-proton and a Vulkan graphics driver; on a Mac (CrossOver), turn "
                             L"on D3DMetal for the bottle. The log has the details."
                           : L"Neither Direct3D 12 nor Vulkan could start. Updating the graphics driver may help; the "
                             L"game needs a graphics card with Direct3D 12 or Vulkan 1.2. The log has the details.");
        }
        if (RenderThread()) g_backend = gpu::CreateThreadedBackend(std::move(g_backend));
    }
    g_state = gpu::State{};
    g_state.viewport = {0, 0, w, h, 0.0f, 1.0f};
    g_screen_pixels = w * h;
    SetDev(kDevRenderTarget, g_buffers[1]);
    SetDev(kDevDepth, g_depth);
    SetDev(kDevBackBuffer, g_buffers[1]);
    SetDev(kDevFrontBuffer, g_buffers[1]);
    float one = 1.0f, zs = g_depth && (R32(g_depth + 12) >> 8 & 0xFF) == 0x30 ? 65535.0f : 16777215.0f;
    std::memcpy(HostPtr(kDevice + kDevSuperX), &one, 4);
    std::memcpy(HostPtr(kDevice + kDevSuperY), &one, 4);
    std::memcpy(HostPtr(kDevice + kDevZScale), &zs, 4);
    // fields the library's init sets that inlined library code and the default states read
    if (XDK_CDevice_AutoDepth != xdk::kUnknown) SetDev(XDK_CDevice_AutoDepth, g_depth);
    if (XDK_CDevice_BackBufferScale != xdk::kUnknown) {
        std::memcpy(HostPtr(kDevice + XDK_CDevice_BackBufferScale), &one, 4);
        std::memcpy(HostPtr(kDevice + XDK_CDevice_BackBufferScale + 4), &one, 4);
    }
    // 60 Hz, widescreen
    if (XDK_CDevice_DisplayFlags != xdk::kUnknown) SetDev(XDK_CDevice_DisplayFlags, 0x400000 | (app::Widescreen() ? 0x10000 : 0));
#if HAS_D3D_FvfShader
    if (XDK_CDevice_VertexShader != xdk::kUnknown) SetDev(XDK_CDevice_VertexShader, SYM(D3D_FvfShader));
#endif
    if (kVBlank) {
        // notification event, signalled
        SetDev(XDK_CDevice_VBlankEvent, 0x00040000);
        SetDev(XDK_CDevice_VBlankEvent + 4, 1);
        static bool started = false;
        if (!started) StartHostThread("vertical blank", VerticalBlank);
        started = true;
    }
    g_state.rt = SurfaceOf(g_buffers[1]);
    g_state.zs = SurfaceOf(g_depth);
    UpdateViewportConstants();
    ApplyDefaultStates(ctx);
    if (a[5]) W32(a[5], kDevice);
    return 0;
}

HLE_STDCALL(D3DDevice_Release, 0) { return 1; }

// synchronisation, the renderer never runs behind

namespace trace {  // the snapshot's surface trace, below
bool On();
void Lock(uint32_t res);
}  // namespace trace

HLE_STDCALL(D3D_BlockOnResource, 1) {
    uint32_t res = a[0];
    if (res && g_backend) {
        DeviceLock lock;
        uint32_t type = R32(res) & 0x70000;  // 0x40000 texture, 0x50000 surface
        if (type == 0x40000 || type == 0x50000) {
            uint32_t data = mem::VirtualFromPhysical(R32(res + 4));
            // perf diagnostic: who blocks on which surface, once each
            static std::unordered_set<uint32_t> seen;
            if (diag::Perf() && seen.insert(data).second) {
                uint32_t code[4] = {}, n = 0;
                for (uint32_t i = 0; i < 32 && n < 4; i++) {
                    uint32_t v = R32(ctx.esp + i * 4);
                    if (v >= X86CodeBase && v < X86CodeEnd) code[n++] = v;
                }
                LOGI("d3d: BlockOnResource on surface %08X, stack %08X %08X %08X %08X", data, code[0], code[1], code[2], code[3]);
            }
            // (with the locked resource's size: a target long unused is read back only into a resource of its own
            // size - review: memory re-used for something smaller would get old pixels over its neighbours)
            gpu::TextureDesc td;
            // lockstep (online co-op): what the graphics card drew differs between PCs (vendor, render scale), so it
            // never goes into the game's memory, where it would make the two games differ; the GPU's own copy is
            // still what later draws use
            if (kernel::ls::g_on) {
                LOG_FIRST_R(4, "d3d: read-back of %08X skipped in lockstep (GPU output differs between PCs)", data);
            } else {
                g_backend->Sync(data, gpu::Describe(res, td) ? gpu::TotalSize(td) : 0);
            }
        } else {
            g_backend->WaitResource(res);
        }
    }
    if (gpu::g_trace_targets_until.load(std::memory_order_relaxed) && trace::On()) trace::Lock(res);
    gpu::MarkDirty(res);
    return 0;
}
// lock(resource, face, level, locked, rect, flags): D3DLOCK_NOOVERWRITE skips the block above, yet a
// title may read what the GPU drew
HLE_WRAP(Lock2DSurface, 6) {
    uint32_t res = a[0];
    if (gpu::g_trace_targets_until.load(std::memory_order_relaxed) && trace::On()) trace::Lock(res);
    if ((a[5] & 0x20) && res && g_backend && kernel::ls::g_on) LOG_FIRST_R(4, "d3d: late read-back skipped in lockstep");
    if ((a[5] & 0x20) && res && g_backend && !kernel::ls::g_on) {  // D3DLOCK_NOOVERWRITE (none in lockstep: above)
        DeviceLock lock;
        g_backend->SyncLate(mem::VirtualFromPhysical(R32(res + 4)));
    }
}
HLE_STDCALL(D3DResource_BlockUntilNotBusy, 1) {
    if (core::t_draw_thread) --core::g_state_gen;  // draw data or a query: not a change of draw state
    if (a[0] && g_backend) {
        DeviceLock lock;
        g_backend->WaitResource(a[0]);
    }
    gpu::MarkDirty(a[0]);
    return 0;
}
HLE_STDCALL(D3DResource_IsBusy, 1) {
    if (core::t_draw_thread) --core::g_state_gen;  // draw data or a query: not a change of draw state
    DeviceLock lock;
    uint32_t res = a[0];
    if (!res) return 0;
    // set on the device, a surface also through its texture
    uint32_t common = R32(res), parent = (common & 0x70000) == 0x50000 ? R32(res + 0x14) : 0;
    if ((common & 0x780000) || (parent && (R32(parent) & 0x780000))) return 1;  // internal reference count
    return g_backend && g_backend->Busy(res) ? 1 : 0;
}
// The XDK's wait for the GPU to pass a point in its push buffer (time a[0]), used by its inlined locks before the CPU
// writes into a vertex buffer or texture the GPU may still read (The Third Age: 0xCE286, 0xD1A78, 0xD1C2C, 0xD8947,
// 0xD898E). Drawn on the calling thread, every recorded draw has already read its memory, so there is nothing to wait
// for. On the render thread (second_core) a recorded draw reads vertex and texture memory only when it runs: without
// a wait the game rewrote a character's vertices while its draw still waited, and the figures were drawn as spikes
// (GitHub #120, Helm's Deep). The push buffer's times aren't ours, so it waits for everything recorded so far.
HLE_STDCALL(D3D_BlockOnTime, 2) {
    DeviceLock lock;
    if (g_backend && RenderThread()) {
        static std::atomic<uint32_t> waits{0};
        if (waits++ == 0) LOGR("d3d: the game waits for the drawing before writing into its buffers (D3D_BlockOnTime, #120)");
        g_backend->WaitFence(g_backend->Fence());
    }
    return 0;
}
HLE_STDCALL(D3DDevice_BlockOnFence, 1) {
    DeviceLock lock;
    if (g_backend) g_backend->WaitFence(a[0]);
    return 0;
}
HLE_STDCALL(D3DDevice_InsertFence, 0) {
    DeviceLock lock;
    return g_backend ? g_backend->Fence() : 0;
}
HLE_STDCALL(D3DDevice_IsFencePending, 1) {
    DeviceLock lock;
    if (kernel::ls::g_on) {
        // lockstep: the answer can't depend on how far the GPU has got, so it is always "done" (after waiting for it)
        if (g_backend) g_backend->WaitFence(a[0]);
        return 0;
    }
    return g_backend && g_backend->FencePending(a[0]) ? 1 : 0;
}
HLE_STDCALL(D3D_SetFence, 1) {
    DeviceLock lock;
    return g_backend ? g_backend->Fence() : 0;
}
HLE_STDCALL(D3D_KickOffAndWaitForIdle, 0) {
    DeviceLock lock;
    if (g_backend) g_backend->Flush();
    return 0;
}
HLE_FASTCALL(CDevice_KickOff, 0) { return 0; }

HLE_STDCALL(D3DDevice_MakeSpace, 0) {
    LOG_FIRST(16, "d3d: MakeSpace from %08X, some caller still pushes hardware commands", R32(ctx.esp));
    DeviceLock lock;
    return ScratchPush();
}
// MakeRequestedSpace(minimum, requested bytes): room for the larger, past the scratch buffer's 64 KB when asked
// (The Fellowship of the Ring's prebuilt push buffers, copied in by its RunPushBuffer)
HLE_STDCALL(D3D_MakeRequestedSpace, 2) {
    LOG_FIRST(16, "d3d: MakeRequestedSpace from %08X, %u / %u bytes", R32(ctx.esp), a[0], a[1]);
    DeviceLock lock;
    return ScratchPush(std::min<uint32_t>(std::max(a[0], a[1]), 64u << 20));
}

HLE_STDCALL(D3DDevice_BlockUntilVerticalBlank, 0) {
    if (kernel::ls::InTurn()) {
        kernel::ls::Block([] { return false; }, kernel::ls::Now() + 16000000);  // lockstep: 16 ms of virtual time
        return 0;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(16));
    return 0;
}
HLE_STDCALL(D3DDevice_SetFlickerFilter, 1) { return 0; }
HLE_STDCALL(D3DDevice_SetSoftDisplayFilter, 1) { return 0; }
HLE_STDCALL(D3DDevice_EnableOverlay, 1) { return 0; }
// the front buffer, read back at the guest size, is kept for the next instance after a quick reboot, which may
// fade from it at its first frames
HLE_STDCALL(D3DDevice_PersistDisplay, 0) {
    DeviceLock lock;
    uint32_t front = g_buffers[0], size = R32(front + 0x10);
    uint32_t pitch = ((size >> 24 & 0xFF) + 1) * 64, height = (size >> 12 & 0xFFF) + 1, bytes = pitch * height;
    uint32_t data = mem::VirtualFromPhysical(R32(front + 4));
    if (g_backend && !kernel::ls::g_on) g_backend->Sync(data, bytes);  // lockstep: no GPU output into guest memory (above)
    if (kernel::ls::g_on) LOG_FIRST_R(4, "d3d: PersistDisplay's read-back skipped in lockstep");
    kernel::SavePersistedDisplay(R32(front), R32(front + 0xC), size, HostPtr(data), bytes);
    LOGI("d3d: PersistDisplay, %u bytes", bytes);
    return 0;
}
HLE_STDCALL(D3DDevice_FlushVertexCache, 0) { return 0; }

HLE_STDCALL(D3DDevice_SetGammaRamp, 2) {
    uint8_t ramp[768];
    std::memcpy(ramp, HostPtr(a[1]), 768);
    DeviceLock lock;  // the backend is the device's (upstream XboxXBE-Recomp af7d5ab)
    if (g_backend) g_backend->SetGamma(ramp);
    return 0;
}

// targets and presentation

namespace d3d {
namespace {
uint32_t SetRenderTarget(X86Context& ctx, uint32_t new_rt, uint32_t new_zs);
}
}  // namespace d3d
HLE_STDCALL(D3DDevice_SetRenderTarget, 2) { return d3d::SetRenderTarget(ctx, a[0], a[1]); }
// LTCG titles (The Fellowship of the Ring, XDK 4831) call SetRenderTarget's body directly: (target, depth, a flag)
HLE_STDCALL(D3D_CommonSetRenderTarget, 3) { return d3d::SetRenderTarget(ctx, a[0], a[1]); }
namespace d3d {
namespace {
uint32_t SetRenderTarget(X86Context& ctx, uint32_t new_rt, uint32_t new_zs) {
    DeviceLock lock;
    uint32_t rt = new_rt ? new_rt : Dev(kDevRenderTarget), zs = new_zs;
    AddRef(ctx, rt);
    uint32_t old_rt = Dev(kDevRenderTarget), old_zs = Dev(kDevDepth);
    SetDev(kDevRenderTarget, rt);
    SetDev(kDevDepth, zs);
    AddRef(ctx, zs);
    Release(ctx, old_rt);
    Release(ctx, old_zs);
    g_state.rt = SurfaceOf(rt);
    g_state.zs = SurfaceOf(zs);
    // SetRenderTarget resets the viewport to the whole target
    uint32_t w, h;
    gpu::SurfaceSize(g_state.rt, w, h);
    g_state.viewport = {0, 0, w, h, 0.0f, 1.0f};
    UpdateViewportConstants();
    return 0;
}
}  // namespace
}  // namespace d3d

HLE_STDCALL(D3DDevice_GetBackBuffer2, 1) {
    int32_t i = int32_t(a[0]);
    uint32_t s = i < 0 ? g_buffers[0] : g_buffers[std::min<uint32_t>(uint32_t(i) + 1, g_buffer_count - 1)];
    W32(s, R32(s) + 1);
    return s;
}

HLE_STDCALL(D3DDevice_GetRenderTarget2, 0) {
    uint32_t s = Dev(kDevRenderTarget);
    if (s) W32(s, R32(s) + 1);
    return s;
}

HLE_STDCALL(D3DDevice_GetDepthStencilSurface2, 0) {
    uint32_t s = Dev(kDevDepth);
    if (s) W32(s, R32(s) + 1);
    return s;
}

namespace {
std::atomic<uint32_t> g_presents{0};
}  // namespace

namespace {
// lockstep (online co-op): the game's clock is virtual (kernel/lockstep.h) and moves only 20 us a safepoint while
// threads run, so a frame that waits for nothing barely moved it: the sound mixer (10 ms of sound per 10 ms of game
// time), vertical blanks and timers ran at about 1% speed (silent sessions; review, 18 Nov 2026). As on the console,
// a picture takes at least one vertical blank (1/60 s) of the game's clock: the wait lets every other participant run
// to then, and depends only on virtual time, so it is the same on both PCs (a game's own frame pacing, longer, comes on
// top: ROTK's frame end, rotk_framerate.cpp). Then this PC sleeps until real time has caught up with the game's clock,
// so the session runs at real speed whatever the rate of pictures (movies show 60 a second, gameplay 30); that sleep
// is host-only and decides nothing the game sees. A PC too slow to keep up just runs behind (no catching up).
void LockstepFramePace() {
    kernel::ls::ResetFloatState();  // after the present: an overlay's hook ran on this thread
    static int64_t last = -1;
    constexpr int64_t kBlank = 1000000000LL / 60;
    const int64_t now = kernel::ls::Now();
    if (last >= 0 && now < last + kBlank) {
        last += kBlank;
        kernel::ls::Block([] { return false; }, last);
    } else {
        last = now;
    }
    using clock = std::chrono::steady_clock;
    static clock::time_point real0 = clock::now();
    static int64_t virt0 = kernel::ls::Now();
    const int64_t ahead = (kernel::ls::Now() - virt0) - std::chrono::duration_cast<std::chrono::nanoseconds>(clock::now() - real0).count();
    if (ahead > 0) {
        std::this_thread::sleep_for(std::chrono::nanoseconds(std::min<int64_t>(ahead, 250000000)));
    } else if (ahead < -250000000) {  // behind by more than a quarter second: start counting again from here
        real0 = clock::now();
        virt0 = kernel::ls::Now();
    }
}
}  // namespace

// the snapshot's surface trace (gpu::g_trace_targets_until): what each frame did to surfaces other than the screen,
// one log line a frame, written at Swap
namespace trace {
std::mutex g_lock;
std::map<std::pair<uint32_t, uint32_t>, uint32_t> g_draws;  // (target, first texture) -> draws
std::map<uint32_t, uint32_t> g_clears, g_locks;
std::string g_copies;
int g_lines = 0;
constexpr int kMaxLines = 3000;
bool On() {
    int64_t until = gpu::g_trace_targets_until.load(std::memory_order_relaxed);
    if (!until) return false;
    int64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(
                      std::chrono::steady_clock::now().time_since_epoch()).count();
    if (now < until && g_lines < kMaxLines) return true;
    gpu::g_trace_targets_until = 0;
    LOGR("trace: surfaces, off again");
    return false;
}
uint32_t Data(const gpu::Surface& su) { return su.header ? mem::VirtualFromPhysical(su.data) : 0; }
uint32_t TexData(uint32_t res) { return res ? mem::VirtualFromPhysical(R32(res + 4)) : 0; }
void Draw(const gpu::State& st) {
    std::lock_guard<std::mutex> l(g_lock);
    g_draws[{Data(st.rt), TexData(st.textures[0])}]++;
}
void Clear(const gpu::State& st) {
    std::lock_guard<std::mutex> l(g_lock);
    g_clears[Data(st.rt)]++;
}
void Lock(uint32_t res) {
    // pictures only (D3DCOMMON type: 4 texture, 5 surface); vertex buffers are locked every frame
    uint32_t type = res ? (R32(res) >> 16) & 7 : 0;
    if (type != 4 && type != 5) return;
    std::lock_guard<std::mutex> l(g_lock);
    g_locks[TexData(res)]++;
}
void Copy(const gpu::Surface& src, const gpu::Surface& dst, uint32_t count) {
    char b[64];
    std::snprintf(b, sizeof(b), " %08X>%08X(%u)", Data(src), Data(dst), count);
    std::lock_guard<std::mutex> l(g_lock);
    if (g_copies.size() < 600) g_copies += b;
}
// at Swap: the frame's line (only frames that did something other than draw to the screen it shows)
void Frame(uint32_t screen) {
    std::lock_guard<std::mutex> l(g_lock);
    std::string line;
    char b[64];
    for (auto& [k, n] : g_draws) {
        if (k.first == screen) continue;
        std::snprintf(b, sizeof(b), " %08X<-%08X x%u", k.first, k.second, n);
        line += b;
    }
    uint32_t to_screen = 0;
    for (auto& [k, n] : g_draws) if (k.first == screen) to_screen += n;
    std::string rest;
    for (auto& [d, n] : g_clears) {
        if (d == screen) continue;  // every frame clears the screen: only clears of other surfaces make a line
        std::snprintf(b, sizeof(b), " %08X x%u", d, n);
        rest += b;
    }
    std::string locks;
    for (auto& [d, n] : g_locks) { std::snprintf(b, sizeof(b), " %08X x%u", d, n); locks += b; }
    if (line.size() > 600) line = line.substr(0, 600) + " ...";
    if (locks.size() > 300) locks = locks.substr(0, 300) + " ...";
    if (!line.empty() || !rest.empty() || !locks.empty() || !g_copies.empty()) {
        LOGR("trace: frame %llu: screen %08X %u draws | into targets:%s | clears:%s | copies:%s | locks:%s",
             (unsigned long long)g_presents, screen, to_screen, line.empty() ? " -" : line.c_str(),
             rest.empty() ? " -" : rest.c_str(), g_copies.empty() ? " -" : g_copies.c_str(),
             locks.empty() ? " -" : locks.c_str());
        g_lines++;
    }
    g_draws.clear();
    g_clears.clear();
    g_locks.clear();
    g_copies.clear();
}
}  // namespace trace

HLE_STDCALL(D3DDevice_Swap, 1) {
    kernel::Blocking told;  // the game told on its own thread, before and after (kernel::g_blocking)
    app::SplashFirstFrame();
    // handed over from the previous instance: the window opens on the second frame, the first picture with
    // anything drawn over it right after
    if (app::HandingOver() && g_presents >= 2) {
        {
            DeviceLock lock;
            if (g_backend) g_backend->Flush();
        }
        app::FinishHandover();
    }
    // the frame cap and frame generation's frame start (the Reflex / XeLL sleep) after the device lock is let go
    // (destructors run in reverse order): loader and streaming threads' D3D calls aren't held up for a whole frame
    struct AfterSwap {
        ~AfterSwap() {
            if (kVBlank && g_swap_blanks && !kernel::ls::g_on) {
                static uint32_t last = 0;
                const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(100);  // a pause: no blanks
                while (Dev(XDK_CDevice_VBlankCount) - last < g_swap_blanks && std::chrono::steady_clock::now() < until)
                    WaitVBlank(4);
                last = Dev(XDK_CDevice_VBlankCount);
            }
            app::Pace();
            if (kernel::ls::g_on && kernel::ls::InTurn()) LockstepFramePace();  // after the device lock (above)
            if (gpu::Backend* b = g_backend.get()) b->GameFrame();
        }
    } after_swap;
    DeviceLock lock;
    g_presents++;
    gpu::NoteFrame();  // the snapshot's frame times
    if (gpu::g_trace_targets_until.load(std::memory_order_relaxed)) {
        if (trace::On()) trace::Frame(trace::Data(SurfaceOf(g_buffers[1])));
    }
    // the snapshot's full logging ends after its frames (app main.cpp Snapshot put the level up)
    if (int f = gpu::g_snapshot_frames.load(); f > 0 && gpu::g_snapshot_frames.compare_exchange_strong(f, f - 1) && f == 1)
        app::SnapshotDone();
    // the kept display is shown until the title presents its own
    kernel::SetSavedDataAddress(0);
    // the ramp an inlined SetGammaRamp left for the vertical blank that shows this swap
    if (g_backend && XDK_CDevice_GammaPending != xdk::kUnknown && XDK_CDevice_GammaRamps != xdk::kUnknown) {
        uint32_t i = Dev(kDevSwapCount) & 1;
        if (Dev(XDK_CDevice_GammaPending + i * 4) == 1) {
            SetDev(XDK_CDevice_GammaPending + i * 4, 0);
            g_backend->SetGamma(static_cast<const uint8_t*>(HostPtr(kDevice + XDK_CDevice_GammaRamps + i * 0x300)));
        }
    }
    kernel::MarkFrameThread();
    if (g_backend) {
        gpu::ShotAtFrame();
        g_backend->PresentQueued(true);
        g_backend->Present(SurfaceOf(g_buffers[1]));
    }
    // online co-op: this frame's input sent, the partner's for the next one in hand. After the present, so a wait for
    // the partner shows this picture (again, with "Waiting for player 2..." over it), not the last one frozen
    netplay::OnFrame([&] {
        if (!g_backend) return;
        g_backend->PresentQueued(false);
        g_backend->Present(SurfaceOf(g_buffers[1]));
    });
    // the in-game menu or a pause in the background: the game waits here, its last picture shown again with the
    // menu over it, until it may go on
    if (app::Paused() && g_backend) app::Hold([&] {
        gpu::ShotAtFrame();
        g_backend->PresentQueued(false);
        g_backend->Present(SurfaceOf(g_buffers[1]));
    });
    if (g_title_surfaces) {
        // surfaces the title supplied (present params +0x34): the title tracks which one is the back buffer itself
        // (The Two Towers flips an index at each Swap and picks its surface by it), so the surfaces rotate, not their
        // memory. The presented back buffer becomes the front buffer, and a render target set to the old
        // back buffer follows to the new one, as the XDK does.
        uint32_t old_back = g_buffers[1], first = g_buffers[0];
        for (uint32_t i = 0; i + 1 < g_buffer_count; i++) g_buffers[i] = g_buffers[i + 1];
        g_buffers[g_buffer_count - 1] = first;
        if (Dev(kDevRenderTarget) == old_back) SetDev(kDevRenderTarget, g_buffers[1]);
        SetDev(kDevBackBuffer, g_buffers[1]);
        SetDev(kDevFrontBuffer, g_buffers[0]);
        g_state.rt = SurfaceOf(Dev(kDevRenderTarget));
        uint32_t n = Dev(kDevSwapCount) + 1;
        SetDev(kDevSwapCount, n);
        return n;
    }
    // like the XDK, the surfaces stay put and their memory rotates: titles keep back buffer pointers and copy its data
    uint32_t last = g_buffers[g_buffer_count - 1], data = R32(last + 4), lk = R32(last + 8);
    for (uint32_t i = g_buffer_count - 1; i > 0; i--) {
        W32(g_buffers[i] + 4, R32(g_buffers[i - 1] + 4));
        W32(g_buffers[i] + 8, R32(g_buffers[i - 1] + 8));
    }
    W32(g_buffers[0] + 4, data);
    W32(g_buffers[0] + 8, lk);
    g_state.rt = SurfaceOf(Dev(kDevRenderTarget));
    uint32_t n = Dev(kDevSwapCount) + 1;
    SetDev(kDevSwapCount, n);
    return n;
}

HLE_STDCALL(D3DDevice_Clear, 6) {
    DeviceLock lock;
    const uint8_t* rects = a[0] && a[1] ? static_cast<const uint8_t*>(HostPtr(a[1])) : nullptr;
    if (gpu::g_trace_targets_until.load(std::memory_order_relaxed) && trace::On()) trace::Clear(g_state);
    if (g_backend) g_backend->Clear(g_state, a[0], rects, a[2], a[3], ArgF(a, 4), a[5]);
    return 0;
}

HLE_STDCALL(D3DDevice_CopyRects, 5) {
    DeviceLock lock;
    if (gpu::g_trace_targets_until.load(std::memory_order_relaxed) && trace::On())
        trace::Copy(SurfaceOf(a[0]), SurfaceOf(a[3]), a[2]);
    if (g_backend) g_backend->Copy(SurfaceOf(a[0]), SurfaceOf(a[3]), a[2], a[1], a[4]);
    return 0;
}

HLE_STDCALL(D3DDevice_SetViewport, 1) {
    DeviceLock lock;
    uint32_t v = a[0];
    // null keeps the stored viewport, as the console's library does (upstream XboxXBE-Recomp 9e96fe5)
    if (v) g_state.viewport = {R32(v), R32(v + 4), R32(v + 8), R32(v + 12), GF(v + 16), GF(v + 20)};
    g_state.scissor_count = 0;
    UpdateViewportConstants();
    return 0;
}

HLE_STDCALL(D3DDevice_SetScissors, 3) {
    DeviceLock lock;
    g_state.scissor_count = std::min<uint32_t>(a[0], 8);
    for (uint32_t i = 0; i < g_state.scissor_count * 4; i++) g_state.scissors[i] = R32(a[2] + i * 4);
    return 0;
}

HLE_STDCALL(D3DDevice_SetScreenSpaceOffset, 2) {
    DeviceLock lock;  // the vertices the title pushed before this draw with the state they were pushed under
    g_state.ss_offset_x = ArgF(a, 0);
    g_state.ss_offset_y = ArgF(a, 1);
    UpdateViewportConstants();
    return 0;
}

// render states

HLE_FASTCALL(D3DDevice_SetRenderState_Simple, 0) {
    DeviceLock lock;  // the vertices the title pushed before this draw with the state they were pushed under
    uint32_t method = a[0] & 0x1FFC, value = a[1];
    g_state.simple[method >> 2] = value;
    return 0;
}

HLE_STDCALL(D3DDevice_SetRenderStateNotInline, 2) {
    DeviceLock lock;  // the vertices the title pushed before this draw with the state they were pushed under
    uint32_t rs = a[0], v = a[1];
    if (rs < gpu::kRsDeferredFirst) {
        uint32_t method = R32(kSimpleEncode + rs * 4) & 0x1FFC;
        g_state.simple[method >> 2] = v;
        W32(kRenderState + rs * 4, v);  // titles read their states back from the library's table
    } else if (rs < gpu::kRsMax) {
        SetComplex(rs, v);
    }
    return 0;
}

#define COMPLEX_STATE(name, rs)                       \
    HLE_STDCALL(D3DDevice_SetRenderState_##name, 1) { \
        SetComplex(rs, a[0]);                         \
        return 0;                                     \
    }
COMPLEX_STATE(PSTextureModes, gpu::kRsPsTextureModes)
COMPLEX_STATE(VertexBlend, gpu::kRsVertexBlend)
COMPLEX_STATE(FogColor, gpu::kRsFogColor)
COMPLEX_STATE(FillMode, gpu::kRsFillMode)
COMPLEX_STATE(BackFillMode, gpu::kRsBackFillMode)
COMPLEX_STATE(TwoSidedLighting, gpu::kRsTwoSidedLighting)
COMPLEX_STATE(NormalizeNormals, gpu::kRsNormalizeNormals)
COMPLEX_STATE(ZEnable, gpu::kRsZEnable)
COMPLEX_STATE(StencilEnable, gpu::kRsStencilEnable)
COMPLEX_STATE(StencilFail, gpu::kRsStencilFail)
COMPLEX_STATE(FrontFace, gpu::kRsFrontFace)
COMPLEX_STATE(CullMode, gpu::kRsCullMode)
COMPLEX_STATE(TextureFactor, gpu::kRsTextureFactor)
COMPLEX_STATE(LogicOp, gpu::kRsLogicOp)
COMPLEX_STATE(EdgeAntiAlias, gpu::kRsEdgeAntiAlias)
COMPLEX_STATE(MultiSampleAntiAlias, gpu::kRsMultiSampleAntiAlias)
COMPLEX_STATE(MultiSampleMask, gpu::kRsMultiSampleMask)
COMPLEX_STATE(MultiSampleMode, gpu::kRsMultiSampleMode)
COMPLEX_STATE(MultiSampleRenderTargetMode, gpu::kRsMultiSampleRenderTargetMode)
COMPLEX_STATE(ShadowFunc, gpu::kRsShadowFunc)
COMPLEX_STATE(LineWidth, gpu::kRsLineWidth)
COMPLEX_STATE(SampleAlpha, gpu::kRsSampleAlpha)
COMPLEX_STATE(Dxt1NoiseEnable, gpu::kRsDxt1NoiseEnable)
COMPLEX_STATE(YuvEnable, gpu::kRsYuvEnable)
COMPLEX_STATE(OcclusionCullEnable, gpu::kRsOcclusionCullEnable)
COMPLEX_STATE(StencilCullEnable, gpu::kRsStencilCullEnable)
COMPLEX_STATE(RopZCmpAlwaysRead, gpu::kRsRopZCmpAlwaysRead)
COMPLEX_STATE(RopZRead, gpu::kRsRopZRead)
COMPLEX_STATE(DoNotCullUncompressed, gpu::kRsDoNotCullUncompressed)

HLE_STDCALL(D3DDevice_SetTextureState_TexCoordIndex, 2) {
    DeviceLock lock;  // the vertices the title pushed before this draw with the state they were pushed under
    g_state.tss[a[0] & 3][gpu::kTssTexCoordIndex] = a[1];
    W32(kTextureState + ((a[0] & 3) * kStageStates + gpu::kTssTexCoordIndex) * 4, a[1]);
    return 0;
}
HLE_STDCALL(D3DDevice_SetTextureState_BumpEnv, 3) {
    DeviceLock lock;  // the vertices the title pushed before this draw with the state they were pushed under
    if (a[1] >= gpu::kTssBumpEnvMat00 && a[1] <= gpu::kTssBumpEnvLOffset) g_state.tss[a[0] & 3][a[1]] = a[2];
    return 0;
}
HLE_STDCALL(D3DDevice_SetTextureState_BorderColor, 2) {
    DeviceLock lock;  // the vertices the title pushed before this draw with the state they were pushed under
    g_state.tss[a[0] & 3][gpu::kTssBorderColor] = a[1];
    return 0;
}
HLE_STDCALL(D3DDevice_SetTextureState_ColorKeyColor, 2) {
    DeviceLock lock;  // the vertices the title pushed before this draw with the state they were pushed under
    g_state.tss[a[0] & 3][gpu::kTssColorKeyColor] = a[1];
    return 0;
}
HLE_STDCALL(D3DDevice_SetTextureStageStateNotInline, 3) {
    DeviceLock lock;  // the vertices the title pushed before this draw with the state they were pushed under
    uint32_t stage = a[0] & 3, type = a[1], v = a[2];
    if (type < gpu::kTssCount) {
        g_state.tss[stage][type] = v;
        W32(kTextureState + (stage * kStageStates + type) * 4, v);
    }
    return 0;
}

// the XDK's transform types: view 0, projection 1, texture 2-5, world 6-9; the renderer keeps Direct3D 8's numbers
// (view 2, projection 3, texture 16, world 256). The device copy is what GetTransform reads.
HLE_STDCALL(D3DDevice_SetTransform, 2) {
    DeviceLock lock;  // the vertices the title pushed before this draw with the state they were pushed under
    uint32_t t = a[0];
    if (t >= 10) return 0;
    {   // the first of each kind, for bring-up logs
        static bool seen[10];
        if (!seen[t]) {
            seen[t] = true;
            float m[16];
            std::memcpy(m, HostPtr(a[1]), 64);
            LOGI("d3d: first SetTransform %u: %g %g %g %g / %g %g %g %g / %g %g %g %g / %g %g %g %g", t, m[0], m[1],
                 m[2], m[3], m[4], m[5], m[6], m[7], m[8], m[9], m[10], m[11], m[12], m[13], m[14], m[15]);
        }
    }
    std::memcpy(HostPtr(kDevice + kDevTransforms + t * 64), HostPtr(a[1]), 64);
    TakeTransform(t, HostPtr(a[1]));
    return 0;
}

HLE_STDCALL(D3DDevice_SetMaterial, 1) {
    DeviceLock lock;  // the vertices the title pushed before this draw with the state they were pushed under
    std::memcpy(g_state.material.data(), HostPtr(a[0]), 17 * 4);
    return 0;
}

// the XDK keeps its own light lists, the renderer gets a copy
HLE_WRAP(D3DDevice_SetLight, 2) {
    uint32_t i = a[0], l = a[1];
    if (i < 8 && l) {
        DeviceLock lock;
        std::memcpy(g_state.lights[i].data(), HostPtr(l), 26 * 4);
    }
}
HLE_WRAP(D3DDevice_LightEnable, 2) {
    uint32_t i = a[0], on = a[1];
    if (i < 8) {
        DeviceLock lock;
        g_state.light_enable = on ? g_state.light_enable | 1u << i : g_state.light_enable & ~(1u << i);
    }
}

// resources in use

HLE_STDCALL(D3DDevice_SetTexture, 2) {
    DeviceLock lock;
    uint32_t stage = a[0] & 3, tex = a[1];
    uint32_t old = Dev(kDevTextures + stage * 4);
    AddRef(ctx, tex);
    SetDev(kDevTextures + stage * 4, tex);
    Release(ctx, old);
    g_state.textures[stage] = tex;
    W32(kDirtyFlags, R32(kDirtyFlags) | XDK_DirtyFlags_Texture);
    return 0;
}

// SetPalette(stage, palette): the colours a P8 texture of the stage looks up
HLE_STDCALL(D3DDevice_SetPalette, 2) {
    XDK_REQUIRE("d3d", XDK_KEY(CDevice_Palettes));
    DeviceLock lock;
    uint32_t stage = a[0] & 3, pal = a[1];
    uint32_t old = Dev(kDevPalettes + stage * 4);
    AddRef(ctx, pal);
    SetDev(kDevPalettes + stage * 4, pal);
    Release(ctx, old);
    g_state.palettes[stage] = pal;
    return 0;
}

// SwitchTexture(method, data, format), fastcall: a swizzled texture of the bound one's shape replaces it. It is
// bound through a header of the stage's own holding the bound texture's fields with the new data and format.
HLE_FASTCALL(D3DDevice_SwitchTexture, 1) {
    DeviceLock lock;
    static uint32_t headers[4];
    // texture methods from 0x1B00, 0x40 per stage
    uint32_t stage = (((a[0] & 0x1FFC) - 0x1B00) >> 6) & 3, cur = g_state.textures[stage];
    uint32_t& h = headers[stage];
    if (!h) h = mem::AllocSystem(20);
    if (cur && cur != h) std::memcpy(HostPtr(h), HostPtr(cur), 20);
    W32(h + 4, a[1]);
    W32(h + 12, a[2]);
    g_state.textures[stage] = h;
    return 0;
}

HLE_STDCALL(D3DDevice_SetStreamSource, 3) {
    if (core::t_draw_thread) --core::g_state_gen;  // draw data or a query: not a change of draw state
    DeviceLock lock;
    uint32_t n = a[0] & 15, vb = a[1], stride = a[2];
    uint32_t old = R32(kStreams + n * kStreamSize + XDK_Stream_Buffer);
    AddRef(ctx, vb);
    W32(kStreams + n * kStreamSize + XDK_Stream_Stride, stride);
    W32(kStreams + n * kStreamSize + XDK_Stream_Buffer, vb);
    Release(ctx, old);
    g_state.streams[n] = {vb, stride};
    return 0;
}

HLE_STDCALL(D3DDevice_SetIndices, 2) {
    if (core::t_draw_thread) --core::g_state_gen;  // draw data or a query: not a change of draw state
    XDK_REQUIRE("d3d", XDK_DATA(D3D_IndexData));
    DeviceLock lock;
    uint32_t ib = a[0];
    uint32_t old = Dev(kDevIndexBuffer);
    AddRef(ctx, ib);
    W32(kIndexData, ib ? R32(ib + 4) : 0);
    SetDev(kDevIndexBuffer, ib);
    SetDev(kDevBaseVertex, a[1]);
    Release(ctx, old);
    g_state.index_buffer = ib;
    g_state.index_data = ib ? R32(ib + 4) : 0;
    g_state.base_vertex = a[1];
    return 0;
}

// shaders

HLE_STDCALL(D3DDevice_CreateVertexShader, 4) {
    DeviceLock lock;
    uint32_t decl = a[0], func = a[1], out = a[2];
    auto vs = std::make_shared<gpu::VertexShader>();
    if (decl) {
        for (uint32_t i = 0; i < 1024; i++) {
            uint32_t t = R32(decl + i * 4);
            vs->decl.push_back(t);
            if (t == 0xFFFFFFFF) break;
        }
    }
    if (func) {
        uint32_t hdr = R32(func);
        vs->program_type = hdr & 0xFFFF;
        uint32_t n = hdr >> 16;
        for (uint32_t i = 0; i < n * 4; i++) vs->program.push_back(R32(func + 4 + i * 4));
    }
    gpu::ParseDeclaration(*vs);
    uint32_t rec = mem::AllocSystem(16, 16);
    vs->handle = rec | 1;
    g_vs[vs->handle] = vs;
    W32(out, vs->handle);
    LOG_FIRST(64, "d3d: vertex shader %08X, %zu decl tokens, %zu instructions, type %X", vs->handle, vs->decl.size(),
              vs->program.size() / 4, vs->program_type);
    return 0;
}

HLE_STDCALL(D3DDevice_DeleteVertexShader, 1) {
    DeviceLock lock;
    auto it = g_vs.find(a[0]);
    if (it != g_vs.end()) {
        mem::FreeSystem(a[0] & ~1u);
        g_vs.erase(it);
        for (auto sel = g_vs_selected.begin(); sel != g_vs_selected.end();)
            sel = sel->first.first == a[0] ? g_vs_selected.erase(sel) : std::next(sel);
    }
    return 0;
}

// (handle, data, size in and out): the program as it was given, the size alone without data or room
HLE_STDCALL(D3DDevice_GetVertexShaderFunction, 3) {
    DeviceLock lock;
    auto it = g_vs.find(a[0]);
    uint32_t words = it == g_vs.end() ? 0 : uint32_t(it->second->program.size());
    uint32_t need = words ? 4 + words * 4 : 0, room = R32(a[2]);
    W32(a[2], need);
    if (need > room) return a[1] ? 0x88760867 : 0;  // D3DERR_MOREDATA
    if (!a[1] || !need) return 0;
    W32(a[1], it->second->program_type | words / 4 << 16);
    for (uint32_t i = 0; i < words; i++) W32(a[1] + 4 + i * 4, it->second->program[i]);
    return 0;
}

HLE_STDCALL(D3DDevice_SetVertexShader, 1) {
    DeviceLock lock;
    uint32_t h = a[0];
    g_state.vs_handle = h;
    g_state.vs = nullptr;
    if (h & 1) {
        auto it = g_vs.find(h);
        if (it != g_vs.end()) {
            g_state.vs = it->second;
            // the console's SetVertexShader loads the program at address 0 of the program memory (a later
            // SelectVertexShader of 0 draws with it)
            if (!it->second->program.empty()) WriteProgramMemory(*it->second, 0);
            // constants declared with the shader load when it is selected
            for (auto& [reg, v] : it->second->constants)
                if (reg < 192) g_state.vsc[reg] = v;
        } else {
            LOG_FIRST(8, "d3d: SetVertexShader with unknown handle %08X", h);
        }
    }
    return 0;
}

HLE_FASTCALL(D3DDevice_SetVertexShaderConstant1Fast, 0) {
    DeviceLock lock;  // the vertices the title pushed before this draw with the state they were pushed under
    uint32_t reg = a[0];
    if (reg < 192) std::memcpy(g_state.vsc[reg].data(), HostPtr(a[1]), 16);
    return 0;
}

HLE_FASTCALL(D3DDevice_SetVertexShaderConstant1, 0) {
    DeviceLock lock;  // the vertices the title pushed before this draw with the state they were pushed under
    uint32_t reg = a[0];
    if (reg < 192) std::memcpy(g_state.vsc[reg].data(), HostPtr(a[1]), 16);
    return 0;
}

HLE_FASTCALL(D3DDevice_SetVertexShaderConstant4, 0) {
    DeviceLock lock;  // the vertices the title pushed before this draw with the state they were pushed under
    uint32_t reg = a[0], src = a[1];
    for (uint32_t i = 0; i < 4 && reg + i < 192; i++) std::memcpy(g_state.vsc[reg + i].data(), HostPtr(src + i * 16), 16);
    return 0;
}

HLE_FASTCALL(D3DDevice_SetVertexShaderConstantNotInlineFast, 1) {
    DeviceLock lock;  // the vertices the title pushed before this draw with the state they were pushed under
    uint32_t reg = a[0], src = a[1], dwords = a[2];
    for (uint32_t i = 0; i < dwords / 4 && reg + i < 192; i++) std::memcpy(g_state.vsc[reg + i].data(), HostPtr(src + i * 16), 16);
    return 0;
}

// Vertex program memory (136 instructions on the console). LoadVertexShader(handle, address) copies a shader's
// program there; SelectVertexShader(handle, address) draws with the handle's declaration and the program that
// starts at the address. The Return of the King loads its skinning programs at 12 and selects them per mesh.
namespace d3d {
namespace {

void SelectVertexShader(uint32_t h, uint32_t address) {
    std::shared_ptr<gpu::VertexShader> decl;
    if (h & 1) {
        auto it = g_vs.find(h);
        if (it != g_vs.end()) decl = it->second;
    } else if (!h) {
        decl = g_state.vs;
    }
    if (!decl) {
        LOG_FIRST(8, "d3d: SelectVertexShader with unknown handle %08X", h);
        return;
    }
    // the instructions from the address on, as the program memory holds them now (the program loaded there, the
    // tail of one loaded below it, and past an overwritten part whatever was loaded over it), to the one marked last
    std::vector<uint32_t> run;
    uint32_t type = 0;
    if (address < g_vs_word_type.size() && g_vs_word_type[address]) {
        type = g_vs_word_type[address] - 1;
        for (size_t i = address; i < g_vs_word_type.size(); i++) {
            run.insert(run.end(), g_vs_words.begin() + i * 4, g_vs_words.begin() + i * 4 + 4);
            if (g_vs_words[i * 4 + 3] & 1) break;  // last instruction
        }
    }
    auto key = std::make_pair(decl->handle, address);
    auto sit = g_vs_selected.find(key);
    // made again when what the memory holds there changed: a selection kept from before could hold a program since
    // partly overwritten (The Third Age's Helm's Deep: its characters drawn with the rain's program, flat-coloured and
    // stretched into spikes, GitHub #120)
    if (sit == g_vs_selected.end() || sit->second.run != run || sit->second.vs->program_type != type) {
        auto vs = std::make_shared<gpu::VertexShader>(*decl);
        vs->hash = 0;
        vs->program = run;
        vs->program_type = type;
        if (run.empty()) LOG_FIRST(8, "d3d: SelectVertexShader %08X at %u: nothing loaded there", h, address);
        SelectedProgram& sp = g_vs_selected[key];
        sp.run = std::move(run);
        sp.vs = std::move(vs);
        sit = g_vs_selected.find(key);
    }
    g_state.vs = sit->second.vs;
    g_state.vs_handle = decl->handle;
    for (auto& [reg, v] : decl->constants)
        if (reg < 192) g_state.vsc[reg] = v;
}
}  // namespace
}  // namespace d3d

HLE_STDCALL(D3DDevice_LoadVertexShader, 2) {
    DeviceLock lock;
    auto it = g_vs.find(a[0]);
    if (it == g_vs.end() || it->second->program.empty()) {
        LOG_FIRST(8, "d3d: LoadVertexShader %08X at %u has no program", a[0], a[1]);
        return 0;
    }
    uint32_t address = a[1], n = uint32_t(it->second->program.size() / 4);
    WriteProgramMemory(*it->second, address);
    LOG_FIRST(16, "d3d: LoadVertexShader %08X at %u, %u instructions", a[0], address, n);
    return 0;
}
HLE_STDCALL(D3DDevice_SelectVertexShader, 2) {
    DeviceLock lock;
    SelectVertexShader(a[0], a[1]);
    return 0;
}
HLE_STDCALL(D3DDevice_SetShaderConstantMode, 1) {
    DeviceLock lock;
    g_own_constants = a[0] & 0x10;  // D3DSCM_NORESERVEDCONSTANTS
    UpdateViewportConstants();
    return 0;
}

HLE_STDCALL(D3DDevice_CreatePixelShader, 2) {
    DeviceLock lock;
    auto ps = std::make_shared<gpu::PixelShader>();
    std::memcpy(ps->def, HostPtr(a[0]), sizeof(ps->def));
    uint32_t rec = mem::AllocSystem(16, 16);
    ps->handle = rec;
    g_ps[rec] = ps;
    W32(a[1], rec);
    return 0;
}

HLE_STDCALL(D3DDevice_DeletePixelShader, 1) {
    DeviceLock lock;
    if (g_ps.erase(a[0])) mem::FreeSystem(a[0]);
    return 0;
}

HLE_STDCALL(D3DDevice_SetPixelShader, 1) {
    DeviceLock lock;
    g_state.ps = nullptr;
    if (!a[0]) return 0;
    auto it = g_ps.find(a[0]);
    if (it != g_ps.end()) {
        g_state.ps = it->second;
    } else if (XDK_PixelShader_Definition != xdk::kUnknown) {
        // made by library code the title inlined: the object points at its definition, handles are reused
        static std::unordered_map<uint32_t, std::shared_ptr<gpu::PixelShader>> made;
        const void* def = HostPtr(R32(a[0] + XDK_PixelShader_Definition));
        auto& ps = made[a[0]];
        if (!ps || std::memcmp(ps->def, def, sizeof(ps->def))) {
            ps = std::make_shared<gpu::PixelShader>();
            ps->handle = a[0];
            std::memcpy(ps->def, def, sizeof(ps->def));
        }
        g_state.ps = ps;
    } else {
        LOG_FIRST(8, "d3d: SetPixelShader with unknown handle %08X", a[0]);
        return 0;
    }
    // the definition loads the combiner state like the XDK pushes it
    const uint32_t* d = g_state.ps->def;
    auto put = [&](uint32_t method, uint32_t v) { g_state.simple[method >> 2] = v; };
    for (int i = 0; i < 8; i++) {
        put(gpu::kMPsAlphaInputs + i * 4, d[0 + i]);
        put(gpu::kMPsConstant0 + i * 4, d[10 + i]);
        put(gpu::kMPsConstant1 + i * 4, d[18 + i]);
        put(gpu::kMPsAlphaOutputs + i * 4, d[26 + i]);
        put(gpu::kMPsRgbInputs + i * 4, d[34 + i]);
        put(gpu::kMPsRgbOutputs + i * 4, d[45 + i]);
    }
    put(gpu::kMPsFinalAbcd, d[8]);
    put(gpu::kMPsFinalEfgh, d[9]);
    put(gpu::kMPsCompareMode, d[42]);
    put(gpu::kMPsFinalConstant0, d[43]);
    put(gpu::kMPsFinalConstant1, d[44]);
    put(gpu::kMPsCombinerCount, d[53]);
    put(gpu::kMPsDotMapping, d[55]);
    put(gpu::kMPsInputTexture, d[56]);
    SetComplex(gpu::kRsPsTextureModes, d[54]);
    return 0;
}

HLE_STDCALL(D3DDevice_SetPixelShaderConstant, 3) {
    DeviceLock lock;
    uint32_t reg = a[0], src = a[1], n = a[2];
    for (uint32_t i = 0; i < n && reg + i < 16; i++) std::memcpy(g_state.psc[reg + i].data(), HostPtr(src + i * 16), 16);
    gpu::ApplyPixelConstants(g_state, reg, n);
    return 0;
}

// drawing

// Visibility tests: the pixels drawn between Begin and End(index) that pass the depth and stencil tests, read back a
// frame or more later by index, as the console's GPU reports them. Before a test has finished it reads as nothing
// visible, with D3DERR_TESTINCOMPLETE, so a flare or glow fades in rather than flashing on.
HLE_STDCALL(D3DDevice_BeginVisibilityTest, 0) {
    DeviceLock lock;
    SyncDeferred();
    if (g_backend) g_backend->BeginQuery();
    return 0;
}
HLE_STDCALL(D3DDevice_EndVisibilityTest, 1) {
    DeviceLock lock;
    if (g_backend) g_backend->EndQuery(a[0]);
    return 0;
}
// (index, pixel count out, timestamp out)
HLE_STDCALL(D3DDevice_GetVisibilityTestResult, 3) {
    constexpr uint32_t kTestIncomplete = 0x88760834;  // MAKE_D3DHRESULT(2100)
    uint32_t pixels = 0;
    bool done;
    {
        DeviceLock lock;
        // a backend without queries: everything visible, as before tests were counted
        done = g_backend && g_backend->QueryResult(a[0], pixels);
        // lockstep (online co-op): the count and whether it's ready differ between GPUs: everything visible, at once,
        // on every PC (ROTK, the one game with online co-op, uses no visibility tests)
        if (!g_backend || !g_backend->Queries() || kernel::ls::g_on) {
            pixels = g_screen_pixels;
            done = true;
        }
    }
    if (a[1]) W32(a[1], pixels);
    if (a[2]) {
        W32(a[2], 0);
        W32(a[2] + 4, 0);
    }
    return done ? 0 : kTestIncomplete;
}

// every draw goes to the backend through here: whether the state is the draw before's (gpu::g_draw_same_state, for
// D3D12's repeat path), on this thread; the threaded renderer works that out itself
namespace d3d {
void (*g_guest_draw)(const gpu::State& s) = nullptr;  // d3d8.h
}  // namespace d3d
uint64_t g_last_draw_gen = ~0ull;
// testing (XBE_HIDE_DRAWS="B00625D1,830E9380"): draws whose vertex shader handle or first texture is in the list
// are left out, to find which draw a stray shape on screen is (GitHub #104)
static bool HiddenDraw() {
    static const std::vector<uint32_t> hide = [] {
        std::vector<uint32_t> v;
        if (const char* e = std::getenv("XBE_HIDE_DRAWS"))
            for (const char* p = e; *p;) {
                char* end = nullptr;
                unsigned long x = std::strtoul(p, &end, 16);
                if (end == p) break;
                v.push_back(uint32_t(x));
                p = *end ? end + 1 : end;
            }
        return v;
    }();
    if (hide.empty()) return false;
    uint32_t t0 = g_state.textures[0] ? mem::VirtualFromPhysical(R32(g_state.textures[0] + 4)) : 0;
    for (uint32_t h : hide)
        if (h == g_state.vs_handle || (t0 && h == t0)) return true;
    return false;
}
void BackendDraw(uint32_t prim, uint32_t start, uint32_t count, const uint8_t* indices) {
    if (HiddenDraw()) return;
    if (gpu::g_trace_targets_until.load(std::memory_order_relaxed) && trace::On()) trace::Draw(g_state);
    if (d3d::g_guest_draw) d3d::g_guest_draw(g_state);
    core::t_draw_thread = true;  // both ways: the threaded renderer sends only draw data while the count stands still
    if (RenderThread()) {
        g_backend->Draw(g_state, prim, start, count, indices);
        return;
    }
    gpu::g_draw_same_state = core::g_state_gen == g_last_draw_gen;
    g_backend->Draw(g_state, prim, start, count, indices);
    gpu::g_draw_same_state = false;
    g_last_draw_gen = core::g_state_gen;
}

HLE_STDCALL(D3DDevice_DrawVertices, 3) {
    if (core::t_draw_thread) --core::g_state_gen;  // a draw: its own call is not a change
    DeviceLock lock;
    SyncDeferred();
    if (g_backend) BackendDraw(a[0], a[1], a[2], nullptr);
    return 0;
}

HLE_STDCALL(D3DDevice_DrawIndexedVertices, 3) {
    if (core::t_draw_thread) --core::g_state_gen;  // a draw: its own call is not a change
    DeviceLock lock;
    SyncDeferred();
    const uint8_t* indices = a[2] ? static_cast<const uint8_t*>(HostPtr(a[2])) : nullptr;
    if (g_backend) BackendDraw(a[0], 0, a[1], indices);
    return 0;
}

// DrawVerticesUP(prim, count, vertices, stride): the vertices are copied to a ring the render thread reads, stream 0
// points there through a vertex buffer header for the draw. A half of the ring is written again once the draws
// that read it are done.
namespace {
constexpr uint32_t kUpRing = 4u << 20, kUpHalf = kUpRing / 2;
uint32_t g_up_ring = 0, g_up_pos = 0, g_up_header = 0, g_up_fence[2] = {};

uint32_t UpVertices(const void* src, uint32_t bytes) {
    if (!g_up_ring) {
        g_up_ring = mem::AllocContiguous(kUpRing, 0, 0xFFFFFFFF, 0x1000);
        g_up_header = mem::AllocSystem(20);
        std::memset(HostPtr(g_up_header), 0, 20);
        W32(g_up_header, 1);  // a vertex buffer, one reference
    }
    bytes = std::min(bytes, kUpHalf);
    uint32_t room = (bytes + 63) & ~63u;
    uint32_t pos = g_up_pos + room > kUpRing ? 0 : g_up_pos;
    uint32_t from = g_up_pos ? (g_up_pos - 1) / kUpHalf : 1, to = (pos + room - 1) / kUpHalf;
    if (to != from) {
        g_up_fence[from] = g_backend->Fence();
        g_backend->WaitFence(g_up_fence[to]);
    }
    std::memcpy(HostPtr(g_up_ring + pos), src, bytes);
    g_up_pos = pos + room;
    W32(g_up_header + 4, mem::PhysicalFromVirtual(g_up_ring + pos));
    return g_up_header;
}

void DrawUp(uint32_t prim, uint32_t count, const void* vertices, uint32_t stride) {
    if (!g_backend || !count || !stride) return;
    if (uint64_t(count) * stride > kUpHalf) {  // more than the ring holds: not drawn, rather than from stale bytes
        LOG_FIRST(4, "d3d: DrawVerticesUP of %u bytes skipped (more than %u)", count * stride, kUpHalf);
        return;
    }
    SyncDeferred();
    if (!diag::CaptureDir().empty() || gpu::g_snapshot_frames.load() > 0) {  // testing, and the snapshot: vertices drawn from memory, which frame captures don't show
        const float* f = static_cast<const float*>(vertices);
        uint32_t nf = std::min<uint32_t>(stride / 4, 10);
        std::string s;
        char buf[32];
        for (uint32_t v = 0; v < std::min<uint32_t>(count, 4); v++) {
            s += " [";
            for (uint32_t i = 0; i < nf; i++) {
                std::snprintf(buf, sizeof(buf), " %g", f[v * stride / 4 + i]);
                s += buf;
            }
            s += " ]";
        }
        if (static std::atomic<int> n1{0}; (g_state.vs_handle & 1) && VtxLog(n1, 32)) LOGR("d3d: up prim %u count %u stride %u handle %X%s", prim, count, stride, g_state.vs_handle, s.c_str());
        else if (static std::atomic<int> n2{0}; VtxLog(n2, 16)) LOGR("d3d: up prim %u count %u stride %u fvf %X%s", prim, count, stride, g_state.vs_handle, s.c_str());
    }
    auto stream = g_state.streams[0];
    g_state.streams[0] = {UpVertices(vertices, count * stride), stride};
    BackendDraw(prim, 0, count, nullptr);
    g_state.streams[0] = stream;
}

// bytes per vertex of the bound format: stream 0 of the FVF or of the shader's declaration
uint32_t VertexBytes() {
    if (g_state.vs_handle & 1) return g_state.vs ? g_state.vs->stream_stride[0] : 0;
    gpu::VertexShader fvf;
    gpu::FvfInputs(g_state.vs_handle, fvf);
    return fvf.stream_stride[0];
}

uint32_t g_push_begin = 0;
}  // namespace

// Begin/End immediate mode. Titles inline Begin and the vertex data calls, so their commands are read from the scratch buffer.
namespace d3d {
namespace {
uint32_t g_im_prim = 0, g_im_mask = 0;  // open primitive, slots it wrote
// the same primitive drawn from the vertex arrays the streams describe, as titles built with LTCG push it themselves
// (The Fellowship of the Ring): indices (ARRAY_ELEMENT16/32, 0x1800/0x1808), ranges (DRAW_ARRAYS, 0x1810) or
// vertices inline (INLINE_ARRAY, 0x1818)
std::vector<uint16_t> g_arr_indices;
std::vector<std::pair<uint32_t, uint32_t>> g_arr_ranges;  // start, count
std::vector<uint32_t> g_arr_inline;
uint32_t g_vsc_load = 0;  // SET_TRANSFORM_CONSTANT_LOAD (0x1EA4): the constant the next 0x0B80 values fill, in dwords
float g_im_attr[64];                    // 16 slots of x y z w
std::vector<float> g_im_vertices;       // every slot per vertex

// one immediate mode vertex as text: each register it wrote, four floats
static std::string ImVertex(uint32_t v) {
    std::string s;
    char buf[96];
    for (uint32_t r = 0; r < 16; r++)
        if (g_im_mask >> r & 1) {
            const float* f = &g_im_vertices[v * 64 + r * 4];
            std::snprintf(buf, sizeof(buf), "r%u %g %g %g %g ", r, f[0], f[1], f[2], f[3]);
            s += buf;
        }
    return s;
}

// draws the open primitive: the slots it wrote are FLOAT4 inputs of the bound program, or of the fixed pipeline
void EndPrimitive() {
    struct Made {
        std::shared_ptr<gpu::VertexShader> from, vs;
    };
    // the render thread tells shaders apart by pointer: one object per program and slot set, the program kept alive
    static std::map<std::pair<gpu::VertexShader*, uint32_t>, Made> made;
    static std::vector<float> packed;
    uint32_t prim = g_im_prim, count = uint32_t(g_im_vertices.size() / 64), handle = g_state.vs_handle;
    g_im_prim = 0;
    if (!prim || !count) return;
    if (!(handle & 1) && (handle & 0xE) == 4) LOG_FIRST(1, "d3d: pretransformed immediate mode vertices are not supported");
    auto bound = g_state.vs, from = handle & 1 ? bound : nullptr;
    Made& m = made[{from.get(), g_im_mask}];
    if (!m.vs) {
        m.from = from;
        m.vs = std::make_shared<gpu::VertexShader>();
        if (from) {
            m.vs->program = from->program;
            m.vs->program_type = from->program_type;
        }
        for (uint32_t s = 0; s < 16; s++)
            if (g_im_mask >> s & 1) {
                m.vs->inputs[s] = {0, m.vs->stream_stride[0], 0x42};
                m.vs->stream_stride[0] += 16;
            }
    }
    packed.clear();
    for (uint32_t v = 0; v < count; v++)
        for (uint32_t s = 0; s < 16; s++)
            if (g_im_mask >> s & 1) packed.insert(packed.end(), &g_im_vertices[v * 64 + s * 4], &g_im_vertices[v * 64 + s * 4] + 4);
    if (!diag::CaptureDir().empty() || gpu::g_snapshot_frames.load() > 0) {  // testing, and the snapshot: the immediate mode vertices
        if (static std::atomic<int> n3{0}; VtxLog(n3, 48)) LOGR("d3d: immediate prim %u count %u handle %X mask %X | v0 %s | v1 %s | v2 %s", prim, count, handle,
                  g_im_mask, ImVertex(0).c_str(), ImVertex(1 < count ? 1 : 0).c_str(), ImVertex(2 < count ? 2 : 0).c_str());
    }
    g_state.vs = m.vs;
    g_state.vs_handle = handle | 1;
    DrawUp(prim, count, packed.data(), m.vs->stream_stride[0]);
    g_state.vs = bound;
    g_state.vs_handle = handle;
}

// reads the commands pushed since the last call: vertex data between a begin and an end is drawn, the rest is skipped
void EndArrays() {
    uint32_t prim = g_im_prim;
    g_im_prim = 0;
    if (!g_backend || !prim) return;
    SyncDeferred();
    if (!g_arr_indices.empty()) {
        // the backend draws 16-bit indices as an index buffer of the draw's own
        BackendDraw(prim, 0, uint32_t(g_arr_indices.size()), reinterpret_cast<const uint8_t*>(g_arr_indices.data()));
    }
    for (auto [start, count] : g_arr_ranges) BackendDraw(prim, start, count, nullptr);
    if (!g_arr_inline.empty()) {
        // inline vertices carry every input the shader reads, packed in register order, whatever stream it names
        uint32_t bytes = uint32_t(g_arr_inline.size()) * 4;
        if (g_state.vs_handle & 1 && g_state.vs) {
            static std::map<gpu::VertexShader*, std::shared_ptr<gpu::VertexShader>> packed_of;
            auto& packed = packed_of[g_state.vs.get()];
            if (!packed) {
                packed = std::make_shared<gpu::VertexShader>(*g_state.vs);
                packed->stream_stride = {};
                uint32_t at = 0;
                for (auto& in : packed->inputs) {
                    if (in.stream < 0) continue;
                    uint32_t t = in.type & 0xFF, n = (t >> 4) & 0xF, k = t & 0xF;
                    uint32_t size = t == 0x16 ? 4 : k == 2 ? n * 4 : k == 1 || k == 5 ? n * 2 : k == 0 ? 4 : n;
                    in = {0, at, in.type};
                    at += size;
                }
                packed->stream_stride[0] = at;
            }
            uint32_t stride = packed->stream_stride[0];
            if (stride && bytes % stride == 0) {
                auto bound = g_state.vs;
                g_state.vs = packed;
                DrawUp(prim, bytes / stride, g_arr_inline.data(), stride);
                g_state.vs = bound;
            } else {
                LOG_FIRST(8, "d3d: pushed inline vertices dropped, %u bytes of vertices of %u (shader %08X)", bytes, stride,
                          g_state.vs_handle);
            }
        } else {
            uint32_t stride = VertexBytes();
            if (stride && bytes % stride == 0) DrawUp(prim, bytes / stride, g_arr_inline.data(), stride);
            else LOG_FIRST(8, "d3d: pushed inline vertices dropped, %u bytes of vertices of %u", bytes, stride);
        }
    }
    g_arr_indices.clear();
    g_arr_ranges.clear();
    g_arr_inline.clear();
}

void Walk(uint32_t end) {
    if (!g_walk || end < g_walk || end > g_scratch_push + g_scratch_size || g_walking) return;
    struct Walking {
        Walking() { g_walking = true; }
        ~Walking() { g_walking = false; }
    } walking;
    for (uint32_t p = g_walk; p + 4 <= end;) {
        // count in bits 18 to 28, bit 30 keeps the method for every value
        uint32_t head = R32(p), method = head & 0x1FFC, n = (head >> 18) & 0x7FF;
        p += 4;
        if ((head & 0xA0030003) || n * 4 > end - p) break;  // anything but a method header
        // a method that sets state: not the draw data, its begin and end, or where constants load
        if (method != 0x1818 && method != 0x1800 && method != 0x1808 && method != 0x1810 && method != 0x17FC &&
            method != 0x1EA4)
            ++core::g_state_gen;
        // runs moved in one copy, as the loop below would one value at a time (the walk was a fifth of the CPU time
        // in The Fellowship of the Ring, mostly inline vertices pushed value by value)
        const uint8_t* src = kernel::g_base + p;
        if ((head & 0x40000000) && method == 0x1818) {  // vertices inline
            if (g_im_prim) {
                size_t o = g_arr_inline.size();
                g_arr_inline.resize(o + n);
                std::memcpy(g_arr_inline.data() + o, src, size_t(n) * 4);
            }
            p += n * 4;
            continue;
        }
        if ((head & 0x40000000) && method == 0x1800) {  // two 16-bit indices a value, the low one first
            if (g_im_prim) {
                size_t o = g_arr_indices.size();
                g_arr_indices.resize(o + size_t(n) * 2);
                std::memcpy(g_arr_indices.data() + o, src, size_t(n) * 4);
            }
            p += n * 4;
            continue;
        }
        if (method >= 0x0B80 && method < 0x0C00 && ((head & 0x40000000) || method + n * 4 <= 0x0C00)) {  // constants
            constexpr uint32_t kSlots = sizeof(g_state.vsc) / 4;
            if (g_vsc_load < kSlots) {
                uint32_t k = std::min(n, kSlots - g_vsc_load);
                std::memcpy(reinterpret_cast<uint8_t*>(g_state.vsc.data()) + size_t(g_vsc_load) * 4, src, size_t(k) * 4);
            }
            g_vsc_load += n;
            p += n * 4;
            continue;
        }
        for (uint32_t i = 0; i < n; i++, p += 4) {
            uint32_t m = head & 0x40000000 ? method : method + i * 4, v = R32(p);
            float f, *a = g_im_attr;
            bool last = true;  // the slot's last component
            std::memcpy(&f, &v, 4);
            if (m == 0x17FC) {  // begin/end, 0 ends
                if (v) {
                    g_im_prim = v;
                    g_im_mask = 0;
                    g_im_vertices.clear();
                    g_arr_indices.clear();
                    g_arr_ranges.clear();
                    g_arr_inline.clear();
                } else if (!g_arr_indices.empty() || !g_arr_ranges.empty() || !g_arr_inline.empty()) {
                    EndArrays();
                } else {
                    EndPrimitive();
                }
                continue;
            } else if (m == 0x1800) {  // two 16-bit indices
                if (g_im_prim) {
                    g_arr_indices.push_back(uint16_t(v));
                    g_arr_indices.push_back(uint16_t(v >> 16));
                }
                continue;
            } else if (m == 0x1808) {  // one 32-bit index
                if (g_im_prim) g_arr_indices.push_back(uint16_t(v));
                continue;
            } else if (m == 0x1810) {  // count - 1 in bits 24 to 31, the first vertex below
                if (g_im_prim) g_arr_ranges.push_back({v & 0xFFFFFF, (v >> 24) + 1});
                continue;
            } else if (m == 0x1818) {  // vertices inline, as the streams lay them out
                if (g_im_prim) g_arr_inline.push_back(v);
                continue;
            } else if (m == 0x1EA4) {  // the constant the next values load
                g_vsc_load = v * 4;
                continue;
            } else if (m >= 0x0B80 && m < 0x0C00) {  // constant values, four a constant, the load moving on
                if (g_vsc_load / 4 < 192) std::memcpy(&g_state.vsc[g_vsc_load / 4][g_vsc_load % 4], &v, 4);
                g_vsc_load++;
                continue;
            } else if (m >= 0x1880 && m < 0x1900) {  // 2 floats, z = 0 and w = 1
                a += (m - 0x1880) / 8 * 4;
                last = (m - 0x1880) / 4 & 1;
                a[last] = f;
                a[2] = 0;
                a[3] = 1;
            } else if (m >= 0x1940 && m < 0x1980) {  // 4 bytes
                a += (m - 0x1940) / 4 * 4;
                for (int c = 0; c < 4; c++) a[c] = (v >> c * 8 & 0xFF) / 255.0f;
            } else if (m >= 0x1A00 && m < 0x1B00) {  // 4 floats
                a += (m - 0x1A00) / 16 * 4;
                last = ((m - 0x1A00) / 4 & 3) == 3;
                a[(m - 0x1A00) / 4 & 3] = f;
            } else if (m >= 0x1500 && m < 0x150C) {  // position, 3 floats and w = 1
                last = m == 0x1508;
                a[(m - 0x1500) / 4] = f;
                a[3] = 1;
            } else if (m >= 0x1518 && m < 0x1528) {  // position, 4 floats
                last = m == 0x1524;
                a[(m - 0x1518) / 4] = f;
            } else {
                // XBE_PUSH_LOG: each hardware method a title pushes that the walk does not run, once
                static const bool log = std::getenv("XBE_PUSH_LOG") != nullptr;
                static std::bitset<0x800> told;
                if (log && !told[m >> 2]) {
                    told[m >> 2] = true;
                    LOGI("d3d: pushed method %04X (%08X) not run", m, v);
                }
                continue;
            }
            if (!g_im_prim) continue;
            g_im_mask |= 1u << (a - g_im_attr) / 4;
            if (a == g_im_attr && last) g_im_vertices.insert(g_im_vertices.end(), g_im_attr, g_im_attr + 64);
        }
    }
    g_walk = end;
}
}  // namespace
}  // namespace d3d

HLE_STDCALL(D3DDevice_DrawVerticesUP, 4) {
    if (core::t_draw_thread) --core::g_state_gen;  // a draw: its own call is not a change
    DeviceLock lock;
    DrawUp(a[0], a[1], HostPtr(a[2]), a[3]);
    return 0;
}

// DrawIndexedVerticesUP(prim, index count, 16-bit indices, vertices, stride): the vertices the indices reach are
// copied to the UP ring like DrawVerticesUP's, then drawn indexed (XDK 4928, The Two Towers)
HLE_STDCALL(D3DDevice_DrawIndexedVerticesUP, 5) {
    if (core::t_draw_thread) --core::g_state_gen;  // a draw: its own call is not a change
    DeviceLock lock;
    uint32_t count = a[1], stride = a[4];
    if (!g_backend || !count || !stride || !a[2] || !a[3]) return 0;
    const uint16_t* idx = static_cast<const uint16_t*>(HostPtr(a[2]));
    uint32_t top = 0;
    for (uint32_t i = 0; i < count; i++) top = std::max<uint32_t>(top, idx[i]);
    if (uint64_t(top + 1) * stride > kUpHalf) {
        LOG_FIRST(4, "d3d: DrawIndexedVerticesUP of %u bytes skipped (more than %u)", (top + 1) * stride, kUpHalf);
        return 0;
    }
    SyncDeferred();
    auto stream = g_state.streams[0];
    g_state.streams[0] = {UpVertices(HostPtr(a[3]), (top + 1) * stride), stride};
    BackendDraw(a[0], 0, count, reinterpret_cast<const uint8_t*>(idx));
    g_state.streams[0] = stream;
    return 0;
}

// BeginPush(dwords) hands out room for raw hardware commands, EndPush(end) runs what the title wrote there:
// a primitive between two begin/end writes with its vertices inline, any other method as a simple state.
HLE_STDCALL(D3DDevice_BeginPush, 1) {
    DeviceLock lock;
    g_push_begin = ScratchPush(a[0] * 4);
    return g_push_begin;
}

HLE_STDCALL(D3DDevice_EndPush, 1) {
    DeviceLock lock;
    constexpr uint32_t kBeginEnd = 0x17FC, kInlineArray = 0x1818, kArrayFormat = 0x1760;  // 16 formats, 4 bytes apart
    static std::vector<uint32_t> vertices;
    uint32_t prim = 0;
    // vertex array formats the title pushed itself (count bits 4 to 7, type bits 0 to 3: the D3DVSDT code); its
    // inline vertices carry the enabled ones packed in register order (The Return of the King's particles)
    std::array<uint32_t, 16> formats{};
    bool own_formats = false;
    auto draw_own = [&](uint32_t prim, const std::vector<uint32_t>& v) {
        auto vs = std::make_shared<gpu::VertexShader>();
        if ((g_state.vs_handle & 1) && g_state.vs) {
            vs->program = g_state.vs->program;
            vs->program_type = g_state.vs->program_type;
        }
        uint32_t stride = 0;
        for (uint32_t r = 0; r < 16; r++) {
            uint32_t f = formats[r], type = f & 0xF, count = (f >> 4) & 0xF;
            if (!count) continue;  // disabled
            uint32_t bytes = type == 2 ? count * 4 : type == 1 || type == 5 ? count * 2 : type == 6 ? 4 : count;
            vs->inputs[r] = {0, stride, f & 0xFF};
            stride += bytes;
        }
        vs->stream_stride[0] = stride;
        uint32_t total = uint32_t(v.size()) * 4;
        if (!stride || total % stride) {
            LOG_FIRST(8, "d3d: EndPush primitive %u dropped, %u bytes of vertices of %u (own formats)", prim, total, stride);
            return;
        }
        auto bound = g_state.vs;
        uint32_t handle = g_state.vs_handle;
        g_state.vs = vs;
        g_state.vs_handle = handle | 1;
        DrawUp(prim, total / stride, v.data(), stride);
        g_state.vs = bound;
        g_state.vs_handle = handle;
    };
    for (uint32_t p = g_push_begin, end = a[0]; g_push_begin && p + 4 <= end;) {
        // count in bits 18 to 28, bit 30 keeps the method for every value
        uint32_t head = R32(p), method = head & 0x1FFC, n = (head >> 18) & 0x7FF;
        p += 4;
        if ((head & 0xA0030003) || n * 4 > end - p) {  // anything but a method header
            LOG_FIRST(8, "d3d: EndPush stops at command %08X, %u bytes before the end", head, end - p);
            break;
        }
        for (uint32_t i = 0; i < n; i++, p += 4) {
            uint32_t m = head & 0x40000000 ? method : method + i * 4, v = R32(p);
            if (m == kInlineArray) {
                if (prim) vertices.push_back(v);
            } else if (m >= kArrayFormat && m < kArrayFormat + 16 * 4) {
                formats[(m - kArrayFormat) / 4] = v;
                own_formats = true;
                if (m >> 2 < g_state.simple.size()) g_state.simple[m >> 2] = v;
            } else if (m != kBeginEnd) {
                if (m >> 2 < g_state.simple.size()) g_state.simple[m >> 2] = v;
            } else if (v) {
                prim = v;
                vertices.clear();
            } else if (prim && own_formats) {
                draw_own(prim, vertices);
                prim = 0;
            } else if (prim) {
                uint32_t stride = VertexBytes(), bytes = uint32_t(vertices.size()) * 4;
                if (stride && bytes % stride == 0) DrawUp(prim, bytes / stride, vertices.data(), stride);
                else LOG_FIRST(8, "d3d: EndPush primitive %u dropped, %u bytes of vertices of %u", prim, bytes, stride);
                prim = 0;
            }
        }
    }
    g_push_begin = 0;
    ScratchPush();
    return a[0];
}

// frame buffer compression tiles are the console's memory controller's business
HLE_STDCALL(D3DDevice_SetTile, 2) { return 0; }

// the library's Begin pushes the start of the primitive, here it is opened
HLE_STDCALL(D3DDevice_Begin, 1) {
    XDK_REQUIRE("d3d", XDK_KEY(CDevice_Flags));
    DeviceLock lock;
    Walk(Dev(kDevPush));
    g_im_prim = a[0];
    g_im_mask = 0;
    g_im_vertices.clear();
    SetDev(XDK_CDevice_Flags, Dev(XDK_CDevice_Flags) | 0x800);
    return 0;
}
// the library's End pushes the end of the primitive, here it is drawn
HLE_STDCALL(D3DDevice_End, 0) {
    XDK_REQUIRE("d3d", XDK_KEY(CDevice_Flags));
    DeviceLock lock;
    Walk(Dev(kDevPush));
    EndPrimitive();
    SetDev(XDK_CDevice_Flags, Dev(XDK_CDevice_Flags) & ~0x1800u);
    return 0;
}

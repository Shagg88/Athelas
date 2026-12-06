// API-neutral pieces of the renderer, shared by its backends: the pass shaders' HLSL, movie placement, matrix helpers
// and the draw constants filled from State alone
#include "gpu/common.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <chrono>
#include <cstring>
#include <ctime>
#include <fstream>
#include <string>
#include <vector>

#include "app/app.h"
#include "core/diag.h"
#include "core/log.h"
#include "gpu/backend.h"
#include "kernel/kernel.h"

namespace gpu {

// A small draw whose every float2 input lies in 0..1: sprites, HUD pieces, text, full screen passes. The console's
// pixel centres sample such a quad from its first texel to half a texel short of its far edge; upscaled, the far
// edge's last half texel is drawn too, and wrapped it blends in the opposite edge (thin dark lines on HUD sprites).
// Clamped, it takes the edge texel instead, which a wrapped texture used once over 0..1 has there anyway.
uint32_t ClampStages(const State& s, const Assembled& a) {
    if (!UnitTexcoords(a)) return 0;
    uint32_t mask = 0;
    bool program = (s.vs_handle & 1) && s.vs && !s.vs->program.empty();
    if (!program) {
        for (int i = 0; i < 4; i++) {
            const auto& t = s.tss[size_t(i)];
            // D3DTSS_TEXCOORDINDEX's high word: generated coordinates; D3DTTFF: a texture matrix at work. Neither
            // applies to pre-transformed vertices (XYZRHW), whose coordinates always pass straight through.
            if (a.pretransformed || (!((t[kTssTexCoordIndex] >> 16) & 7) && !(t[kTssTextureTransformFlags] & 7)))
                mask |= 1u << i;
        }
        return mask;
    }
    // a vertex program: the input register each oT is a plain copy of (mov oTn, vR; nothing else writes that oT),
    // 0xFF for none; kept for the program last asked about (sprites come in runs)
    thread_local uint64_t last = 0;
    thread_local uint8_t copy_of[4] = {0xFF, 0xFF, 0xFF, 0xFF};
    const std::vector<uint32_t>& prog = s.vs->program;
    uint64_t key = Hash(prog.data(), prog.size() * sizeof(uint32_t)) | 1;  // by contents: never 0, the start value
    if (last != key) {
        last = key;
        uint8_t writes[4] = {};
        for (int i = 0; i < 4; i++) copy_of[i] = 0xFF;
        for (size_t n = 0; n + 4 <= prog.size(); n += 4) {
            const uint32_t* t = &prog[n];
            auto f = [&](int sub, int bit, int len) { return (t[sub] >> bit) & ((1u << len) - 1); };
            uint32_t mac = f(1, 21, 4), ilu = f(1, 25, 3), omask = f(3, 12, 4), o = f(3, 3, 8) & 0xF;
            bool use_ilu = f(3, 2, 1) == 1;
            // an output register written: the same test shaders.cpp's translation makes
            if (omask && f(3, 11, 1) && ((use_ilu && ilu) || (!use_ilu && mac && mac != 13)) && o >= 9 && o <= 12) {
                int st = int(o) - 9;
                writes[st]++;
                // mov from an input register, read as xyzw, not negated, x and y both written
                bool plain = !use_ilu && mac == 1 && f(2, 26, 2) == 2 && f(1, 8, 1) == 0 && f(1, 0, 8) == 0x1B &&
                             (omask & 0xC) == 0xC;
                copy_of[st] = plain && writes[st] == 1 ? uint8_t(f(1, 9, 4)) : 0xFF;
            }
            if (f(3, 0, 1)) break;  // last instruction
        }
    }
    for (int i = 0; i < 4; i++) {
        uint8_t r = copy_of[i];
        if (r < 16 && (a.regs >> r & 1) && a.elements[r].format == 16) mask |= 1u << i;  // DXGI_FORMAT_R32G32_FLOAT
    }
    return mask;
}

bool UnitTexcoords(const Assembled& a) {
    constexpr float kLo = -1e-4f;
    constexpr float kHi = 1.0001f;
    constexpr uint32_t kSmallDrawVertices = 4096;  // most vertices a small draw has
    if (!a.vertices.empty() || !a.vertex_count || a.vertex_count > kSmallDrawVertices) return false;
    bool any = false;
    // from register 1: register 0 is the position, which 2D sprites send as x, y in pixels (FLOAT2), not a texture
    // coordinate (upstream XboxXBE-Recomp b69b4bb: lens flare sprites clamp at their edges)
    for (int r = 1; r < 16; r++) {
        const VertexElement& e = a.elements[size_t(r)];
        if (!(a.regs >> r & 1) || e.format != 16) continue;  // DXGI_FORMAT_R32G32_FLOAT
        const VertexBuffer& vb = a.buffers[e.buffer];
        if (!vb.src || !vb.stride || uint64_t(a.vertex_count) * vb.stride > vb.bytes) return false;
        for (uint32_t v = 0; v < a.vertex_count; v++) {
            float uv[2];
            std::memcpy(uv, vb.src + size_t(v) * vb.stride + e.offset, sizeof(uv));
            if (!(uv[0] >= kLo && uv[0] <= kHi && uv[1] >= kLo && uv[1] <= kHi)) return false;
        }
        any = true;
    }
    return any;
}

// ---- SMAA's shaders (both renderers): the reference SMAA.hlsl ("high", luma edges) with its edges, weights and
// blend passes; t0..t2 their inputs, b1 rt metrics, s0 linear, s1 point

#include "gpu/smaa_core.inc"

const std::string& SmaaSource() {
    static const std::string s = [] {
        std::string h = R"(
#define SMAA_CUSTOM_SL 1
#define SMAA_PRESET_HIGH 1
SamplerState LinearSampler : register(s0);
SamplerState PointSampler : register(s1);
cbuffer B : register(b1) { float4 rtm; float4 pad; };
#define SMAA_RT_METRICS rtm
#define SMAATexture2D(tex) Texture2D tex
#define SMAATexturePass2D(tex) tex
#define SMAASampleLevelZero(tex, coord) tex.SampleLevel(LinearSampler, coord, 0)
#define SMAASampleLevelZeroPoint(tex, coord) tex.SampleLevel(PointSampler, coord, 0)
#define SMAASampleLevelZeroOffset(tex, coord, offset) tex.SampleLevel(LinearSampler, coord, 0, offset)
#define SMAASample(tex, coord) tex.Sample(LinearSampler, coord)
#define SMAASamplePoint(tex, coord) tex.Sample(PointSampler, coord)
#define SMAASampleOffset(tex, coord, offset) tex.Sample(LinearSampler, coord, offset)
#define SMAA_FLATTEN [flatten]
#define SMAA_BRANCH [branch]
#define SMAAGather(tex, coord) tex.Gather(LinearSampler, coord, 0)
)";
        for (const char* c : kSmaaCore) h += c;
        h += R"(
Texture2D t0 : register(t0);
Texture2D t1 : register(t1);
Texture2D t2 : register(t2);
struct O { float4 p : SV_Position; float2 uv : TEXCOORD0; };
O vs(uint id : SV_VertexID) {
    O o;
    o.uv = float2((id << 1) & 2, id & 2);
    o.p = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1);
    return o;
}
float4 edges(O i) : SV_Target {
    float4 off[3];
    SMAAEdgeDetectionVS(i.uv, off);
    return float4(SMAALumaEdgeDetectionPS(i.uv, off, t0), 0, 0);
}
float4 weights(O i) : SV_Target {
    float2 pix;
    float4 off[3];
    SMAABlendingWeightCalculationVS(i.uv, pix, off);
    return SMAABlendingWeightCalculationPS(i.uv, pix, off, t0, t1, t2, float4(0, 0, 0, 0));
}
float4 blend(O i) : SV_Target {
    float4 off;
    SMAANeighborhoodBlendingVS(i.uv, off);
    return SMAANeighborhoodBlendingPS(i.uv, off, t0, t1);
}
)";
        return h;
    }();
    return s;
}

// ---- F3 frame captures (both backends)

// \ captures a frame in every run (the snapshot, app main.cpp: Shagg, 5 Dec); XBE_CAPTURE_DIR / capture.on only add
// the timed captures (AutoCaptureDue) and the testing-only extras (d3d8.cpp)
bool CaptureOn() { return true; }

// A new capture's folder: <log folder>\captures\<time> (or XBE_CAPTURE_DIR's). Without XBE_CAPTURE_DIR, only the
// newest 8 are kept, so a player pressing \ now and then never fills the disk (each can be tens of MB)
namespace {
std::mutex g_frames_m;
float g_frames[4096];
uint32_t g_frames_n = 0;
std::chrono::steady_clock::time_point g_frames_last;
}  // namespace

void NoteFrame() {
    auto now = std::chrono::steady_clock::now();
    std::lock_guard<std::mutex> l(g_frames_m);
    if (g_frames_last.time_since_epoch().count())
        g_frames[g_frames_n++ % 4096] = std::chrono::duration<float, std::milli>(now - g_frames_last).count();
    g_frames_last = now;
}

std::vector<float> RecentFrameTimes() {
    std::lock_guard<std::mutex> l(g_frames_m);
    uint32_t kept = std::min<uint32_t>(g_frames_n, 4096);
    std::vector<float> out;
    out.reserve(kept);
    for (uint32_t i = g_frames_n - kept; i < g_frames_n; i++) out.push_back(g_frames[i % 4096]);
    return out;
}

std::filesystem::path NewCaptureDir() {
    {   // the snapshot's own folder (\ pressed), made as the key was pressed: its log, settings and dump are there
        std::lock_guard<std::mutex> l(g_snapshot_m);
        if (!g_snapshot_dir.empty()) {
            std::filesystem::path d = g_snapshot_dir;
            g_snapshot_dir.clear();
            return d;
        }
    }
    // the local time to the millisecond, so the names sort by time
    auto now = std::chrono::system_clock::now();
    std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    int ms = int(std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000);
    char stamp[48];
    snprintf(stamp, sizeof(stamp), "%04d-%02d-%02d %02d%02d%02d_%03d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour,
             tm.tm_min, tm.tm_sec, ms);
    std::error_code ec;
    // beside the log folder: logs\..\captures by default, or next to a launcher's log
    std::filesystem::path base = app::Args().log.empty() ? app::ExeDir() : app::LogFolder();
    bool testing = !diag::CaptureDir().empty();
    std::filesystem::path root = std::filesystem::weakly_canonical(base / (testing ? diag::CaptureDir() : "captures"), ec);
    if (!testing) {
        std::vector<std::filesystem::path> old;
        for (auto it = std::filesystem::directory_iterator(root, ec); !ec && it != std::filesystem::directory_iterator(); it.increment(ec))
            if (it->is_directory(ec)) old.push_back(it->path());
        std::sort(old.begin(), old.end());   // the names sort by time
        while (old.size() >= 8) {
            std::filesystem::remove_all(old.front(), ec);
            old.erase(old.begin());
        }
    }
    std::filesystem::path dir = root / stamp;
    std::filesystem::create_directories(dir, ec);
    return dir;
}

// testing, with XBE_CAPTURE_DIR: frame captures without a key, at most 300 a run, to catch a screen that only lasts
// a moment. XBE_CAPTURE_EVERY: seconds between captures (decimals allowed; 0 = every frame);
// XBE_CAPTURE_START / XBE_CAPTURE_END: the window, in seconds after the first frame (default: the whole run)
bool AutoCaptureDue() {
    static const char* every_s = std::getenv("XBE_CAPTURE_EVERY");
    if (!every_s) return false;
    static const double every = std::atof(every_s);
    static const double start = std::getenv("XBE_CAPTURE_START") ? std::atof(std::getenv("XBE_CAPTURE_START")) : 0.0;
    static const double end = std::getenv("XBE_CAPTURE_END") ? std::atof(std::getenv("XBE_CAPTURE_END")) : 1e30;
    static const auto t0 = std::chrono::steady_clock::now();
    static double next = start;
    static int taken = 0;
    double now = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    if (now < next || now > end || taken >= 300) return false;
    next = now + every;
    taken++;
    return true;
}

// BMP file and info header: byte offsets of the fields CapSave writes
constexpr int kBmpHeaderBytes = 54;
constexpr int kBmpFileSize = 2;
constexpr int kBmpPixelOffset = 10;
constexpr int kBmpInfoSize = 14;
constexpr int kBmpWidth = 18;
constexpr int kBmpHeight = 22;  // negative: rows top down
constexpr int kBmpPlanes = 26;
constexpr int kBmpBitCount = 28;
constexpr int kBmpImageSize = 34;
constexpr uint32_t kBmpInfoBytes = 40;

// px: w x h BGRA rows, top first
void WriteCaptureBmp(const std::filesystem::path& file, uint32_t w, uint32_t h, const std::vector<uint8_t>& px) {
    std::ofstream f(file, std::ios::binary);
    if (!f) return;
    uint8_t hd[kBmpHeaderBytes] = {'B', 'M'};  // BITMAPFILEHEADER and BITMAPINFOHEADER, top down 32 bit
    auto put = [&](int o, uint32_t v) { std::memcpy(hd + o, &v, 4); };
    put(kBmpFileSize, kBmpHeaderBytes + uint32_t(px.size()));
    put(kBmpPixelOffset, kBmpHeaderBytes);
    put(kBmpInfoSize, kBmpInfoBytes);
    put(kBmpWidth, w);
    put(kBmpHeight, uint32_t(-int32_t(h)));
    hd[kBmpPlanes] = 1;
    hd[kBmpBitCount] = 32;
    put(kBmpImageSize, uint32_t(px.size()));
    f.write(reinterpret_cast<const char*>(hd), kBmpHeaderBytes);
    f.write(reinterpret_cast<const char*>(px.data()), std::streamsize(px.size()));
}

void ShotAtFrame() {
    static const std::vector<uint64_t> frames = [] {
        std::vector<uint64_t> v;
        if (const char* e = std::getenv("XBE_SHOT_FRAMES"))
            for (const char* p = e; *p;) {
                char* end = nullptr;
                unsigned long long f = std::strtoull(p, &end, 10);
                if (end == p) break;
                v.push_back(f);
                p = *end ? end + 1 : end;
            }
        if (!v.empty()) LOGR("test: screenshots at presented frames (XBE_SHOT_FRAMES), %zu of them", v.size());
        return v;
    }();
    if (frames.empty()) return;
    static uint64_t n = 0;
    n++;
    for (uint64_t f : frames)
        if (f == n) {
            g_screenshot = true;
            LOGR("test: screenshot at presented frame %llu", static_cast<unsigned long long>(n));
        }
}

const char* kBlitHlsl = R"(
cbuffer B : register(b1) { float4 uvrect; float4 opts; float4 sharp; float4 hdr; float4 look; float4 look2; float4 shade; float4 light; };
Texture2D img : register(t0);
Texture2D lut : register(t1);
SamplerState ls : register(s0);
SamplerState ps : register(s1);
struct O { float4 p : SV_Position; float2 uv : TEXCOORD0; };
O vs(uint id : SV_VertexID) {
    O o;
    float2 t = float2((id << 1) & 2, id & 2);
    o.p = float4(t * float2(2, -2) + float2(-1, 1), 0, 1);
    o.uv = uvrect.xy + t * uvrect.zw;
    return o;
}
float4 psmain(O i) : SV_Target {
    float4 c = 0;
    int n = max((int)opts.z, 1);
    float2 px = fwidth(i.uv);
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) c += img.SampleLevel(ls, i.uv + px * ((float2(x, y) + 0.5) / n - 0.5), 0);
    c /= n * n;
    // sharpening (sharp.x 0..1), contrast adaptive as AMD's CAS: the cross of source texels around this one sets how
    // much each neighbour is taken away, less where the contrast is already high, so edges get no haloes
    if (sharp.x > 0) {
        float2 t = sharp.yz;
        float3 a = img.SampleLevel(ls, i.uv + float2(0, -t.y), 0).rgb, b = img.SampleLevel(ls, i.uv + float2(-t.x, 0), 0).rgb;
        float3 d = img.SampleLevel(ls, i.uv + float2(t.x, 0), 0).rgb, e = img.SampleLevel(ls, i.uv + float2(0, t.y), 0).rgb;
        float3 mn = min(min(min(a, b), min(d, e)), c.rgb), mx = max(max(max(a, b), max(d, e)), c.rgb);
        float3 amp = sqrt(saturate(min(mn, 2.0 - mx) / max(mx, 1e-4)));
        float3 w = amp * (-1.0 / lerp(8.0, 5.0, sharp.x));
        c.rgb = saturate((c.rgb + (a + b + d + e) * w) / (1.0 + 4.0 * w));
    }
    c.rgb *= opts.w;
    if (opts.x > 0) c.rgb = float3(lut.Sample(ps, float2(c.r, 0.5)).r, lut.Sample(ps, float2(c.g, 0.5)).g, lut.Sample(ps, float2(c.b, 0.5)).b);
    // colour look (look2.y > 0, its strength), as ROTK Fix grades: a gamma, contrast about a low pivot (look.y) with a
    // soft shoulder, saturation look.z with vibrance look.w lifting dull colours most, a tint fading in over the
    // shadows (shade) and one over the lights (light)
    if (look2.y > 0) {
        float3 in0 = saturate(c.rgb);
        float3 x = look.y + (pow(in0, look2.x) - look.y) * look.x;
        x = max(x, 0);
        // 0.9 + 0.1 * tanh((x - 0.9) / 0.1), tanh spelled out: Wine's and Proton's HLSL compiler lacks it
        x = lerp(x, 0.9 + 0.1 * (1 - 2 / (exp(min((x - 0.9) / 0.05, 60)) + 1)), step(0.9, x));
        float l = dot(x, float3(0.2126, 0.7152, 0.0722));
        float mx = max(x.r, max(x.g, x.b)), mn = min(x.r, min(x.g, x.b));
        float sat = look.z * (1 + look.w * (1 - (mx - mn) / (mx + 1e-4)));
        float ws = (1 - l) * min(l * 6, 1);
        float3 v = l + (x - l) * sat + ws * shade.rgb + l * light.rgb;
        c.rgb = lerp(in0, saturate(v), look2.y);
    }
    // HDR (hdr.x): the SDR picture to linear light on an scRGB screen, normal scenes at paper white (hdr.y, in scRGB's
    // 80 nit units) and the brightest tops (fire, sky, glows) raised smoothly to the screen's peak (hdr.z times paper
    // white); the bright part is judged by the strongest channel, so saturated flames rise as well as white
    if (hdr.x > 0) {
        float3 lin = pow(saturate(c.rgb), 2.2);
        float mx = max(lin.r, max(lin.g, lin.b));
        float s = saturate((mx - 0.6) / 0.4);
        lin *= 1 + (hdr.z - 1) * s * s * s;
        c.rgb = lin * hdr.y;
    }
    return float4(c.rgb, opts.y > 0 ? c.a : 1);
}
)";

// a clear of some colour channels only (D3DCLEAR_TARGET_R/G/B/A): drawn, with the other channels masked off
const char* kClearHlsl = R"(
cbuffer B : register(b1) { float4 col; };
float4 vs(uint id : SV_VertexID) : SV_Position {
    float2 t = float2((id << 1) & 2, id & 2);
    return float4(t * float2(2, -2) + float2(-1, 1), 0, 1);
}
float4 psmain() : SV_Target { return col; }
)";

// XBE_UP_SHOW_MOTION=1: the upscaler's motion vectors shown in place of the frame (grey still; red/green the
// horizontal/vertical motion, blue its size), to check them where no upscaler runs
const char* kMotionShowHlsl = R"(
Texture2D<float4> img : register(t0);
struct O { float4 p : SV_Position; float2 uv : TEXCOORD0; };
O vs(uint id : SV_VertexID) {
    O o;
    o.uv = float2((id << 1) & 2, id & 2);
    o.p = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1);
    return o;
}
float4 psmain(O i) : SV_Target {
    if (i.uv.x < 0.5) discard;  // the picture on the left, its motion on the right
    uint w, h;
    img.GetDimensions(w, h);
    float2 m = img.Load(int3(min(i.uv * float2(w, h), float2(w - 1, h - 1)), 0)).xy;
    return float4(saturate(0.5 + m.x * 40), saturate(0.5 + m.y * 40), saturate(length(m) * 100), 1);
}
)";

const char* kDepthHlsl = R"(
Texture2D<float> img : register(t0);
SamplerState ps : register(s1);
struct O { float4 p : SV_Position; float2 uv : TEXCOORD0; };
O vs(uint id : SV_VertexID) {
    O o;
    o.uv = float2((id << 1) & 2, id & 2);
    o.p = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1);
    return o;
}
float psmain(O i) : SV_Depth { return img.SampleLevel(ps, i.uv, 0); }
)";

// anti-aliasing: a target's pixels carried into its multisampled twin (every sample the pixel's), colour or depth,
// and a multisampled depth buffer resolved into the plain one (its first sample)
const char* kMsUpHlsl = R"(
Texture2D<float4> img : register(t0);
float4 vs(uint id : SV_VertexID) : SV_Position {
    float2 t = float2((id << 1) & 2, id & 2);
    return float4(t * float2(2, -2) + float2(-1, 1), 0, 1);
}
float4 psmain(float4 p : SV_Position) : SV_Target { return img.Load(int3(p.xy, 0)); }
)";
const char* kMsUpDepthHlsl = R"(
Texture2D<float> img : register(t0);
float4 vs(uint id : SV_VertexID) : SV_Position {
    float2 t = float2((id << 1) & 2, id & 2);
    return float4(t * float2(2, -2) + float2(-1, 1), 0, 1);
}
float psmain(float4 p : SV_Position) : SV_Depth { return img.Load(int3(p.xy, 0)); }
)";
const char* kMsDepthResolveHlsl = R"(
Texture2DMS<float> img : register(t0);
float4 vs(uint id : SV_VertexID) : SV_Position {
    float2 t = float2((id << 1) & 2, id & 2);
    return float4(t * float2(2, -2) + float2(-1, 1), 0, 1);
}
float psmain(float4 p : SV_Position) : SV_Depth { return img.Load(int2(p.xy), 0); }
)";

float Bits(uint32_t v) {
    float f;
    std::memcpy(&f, &v, 4);
    return f;
}

void Color(uint32_t argb, float* o) {
    o[0] = ((argb >> 16) & 255) / 255.0f;
    o[1] = ((argb >> 8) & 255) / 255.0f;
    o[2] = (argb & 255) / 255.0f;
    o[3] = (argb >> 24) / 255.0f;
}

// bytes per row of a 32 bit surface in guest memory, rounded to 64
uint32_t GuestPitch(uint32_t width) { return (width * 4 + 63) & ~63u; }

// the widest a movie is ever shown: 21:9. On a wider screen (32:9) a film gets black bars at the sides rather than
// being zoomed or stretched across it (Shagg)
constexpr float kMovieMaxAspect = 21.0f / 9.0f;

// kMovieFit's shape: the screen's (app::FrameAspect), from 16:9 up to g_movie_fit_max (a game whose films are wider
// than 16:9 raises it to their own shape), never past kMovieMaxAspect
float MovieFitAspect() {
    float widest = std::min(std::max(g_movie_fit_max.load(), 16.0f / 9.0f), kMovieMaxAspect);
    return std::clamp(app::FrameAspect(), 16.0f / 9.0f, widest);
}

// where movie_display puts a movie: the part of its frame shown (uv: left, top, width, height) and that part's shape
// on screen; stretch: the whole screen instead. Zoom (3) fills the screen's width with a 4:3 movie, its top and
// bottom cut off; the films (kMovieFit, kMovieWide) zoom as Fit shows them.
MoviePlace PlaceMovie(uint32_t display, uint32_t shape) {
    MoviePlace p;
    if (display == 3 && shape != kMovie43) display = 0;
    if (display == 0 && shape == kMovieFit) {
        // fit: the middle of the 4:3 frame, where the films are (their bars are outside it): 16:9, or up to the
        // films' own shape on wider screens, which then get bars at the sides rather than lose the film's top
        p.aspect = MovieFitAspect();
        p.uv[3] = (4.0f / 3.0f) / p.aspect;
        p.uv[1] = MovieFitTop(p.uv[3]);
        float z = std::clamp(g_movie_fit_zoom.load(), 1.0f, 2.0f);
        if (z > 1.0f) {  // zoomed further: the window's middle, same shape
            float c = p.uv[1] + p.uv[3] / 2;
            p.uv[2] = 1.0f / z;
            p.uv[0] = 0.5f - p.uv[2] / 2;
            p.uv[3] /= z;
            p.uv[1] = c - p.uv[3] / 2;
        }
    } else if (display == 0 && shape == kMovieWide) {
        p.aspect = 16.0f / 9.0f;  // a widescreen film squeezed into the 4:3 frame: the whole frame, unsqueezed
    } else if (display == 3) {
        p.aspect = std::clamp(app::FrameAspect(), 4.0f / 3.0f, kMovieMaxAspect);  // the screen's shape, the frame's middle
        p.uv[3] = (4.0f / 3.0f) / p.aspect;
        p.uv[1] = 0.5f - p.uv[3] / 2;
    } else if (display == 1) {
        p.stretch = true;
    }
    return p;
}

uint32_t SimpleState(const State& s, uint32_t method) {
    return s.simple[method >> 2];
}


// D3DRS_FOGTABLEMODE values
constexpr uint32_t kFogTableNone = 0;
constexpr float kFogTableLinear = 3.0f;

// table mode none under a vertex program: oFog is the blend factor, passed on as linear fog from 1 to 0
void FillFogConstants(const State& s, bool vertex_program, DrawConstants& c) {
    if (!s.rs[kRsFogEnable]) return;
    if (vertex_program && s.rs[kRsFogTableMode] == kFogTableNone) {
        c.fog[0] = 1.0f;
        c.fog[1] = 0.0f;
        c.fog[2] = 0.0f;
        c.fog[3] = kFogTableLinear;
        return;
    }
    float k = g_fog_scale;
    c.fog[0] = Bits(s.rs[kRsFogStart]) * k;
    c.fog[1] = Bits(s.rs[kRsFogEnd]) * k;
    c.fog[2] = Bits(s.rs[kRsFogDensity]) / k;
    c.fog[3] = float(s.rs[kRsFogTableMode]);
}

void FillCombinerConstants(const State& s, DrawConstants& c) {
    for (int i = 0; i < 8; i++) {
        Color(SimpleState(s, kMPsConstant0 + i * 4), c.pc[i * 2]);
        Color(SimpleState(s, kMPsConstant1 + i * 4), c.pc[i * 2 + 1]);
    }
    Color(SimpleState(s, kMPsFinalConstant0), c.pc[16]);
    Color(SimpleState(s, kMPsFinalConstant1), c.pc[17]);
    Color(s.rs[kRsTextureFactor], c.tfactor);
}

void MatMul(const float* x, const float* y, float* o) {
    for (int r = 0; r < 4; r++) {
        for (int col = 0; col < 4; col++) {
            o[r * 4 + col] = x[r * 4] * y[col] + x[r * 4 + 1] * y[4 + col] + x[r * 4 + 2] * y[8 + col] +
                             x[r * 4 + 3] * y[12 + col];
        }
    }
}

// HLSL mul(row vector, matrix) with column major packing wants the transpose
void Transpose(const float* m, float* o) {
    for (int r = 0; r < 4; r++) {
        for (int col = 0; col < 4; col++) o[col * 4 + r] = m[r * 4 + col];
    }
}

void InverseTranspose3x3(const float* wv, float* n) {
    float det = wv[0] * (wv[5] * wv[10] - wv[6] * wv[9]) - wv[1] * (wv[4] * wv[10] - wv[6] * wv[8]) +
                wv[2] * (wv[4] * wv[9] - wv[5] * wv[8]);
    float id = det != 0 ? 1.0f / det : 0.0f;
    for (int r = 0; r < 3; r++) {
        for (int col = 0; col < 3; col++) {
            int r1 = (r + 1) % 3;
            int r2 = (r + 2) % 3;
            int c1 = (col + 1) % 3;
            int c2 = (col + 2) % 3;
            n[r * 4 + col] = (wv[r1 * 4 + c1] * wv[r2 * 4 + c2] - wv[r1 * 4 + c2] * wv[r2 * 4 + c1]) * id;
        }
    }
}

// D3DTRANSFORMSTATETYPE indices into s.transforms
constexpr size_t kTsView = 2;
constexpr size_t kTsProjection = 3;
constexpr size_t kTsTexture0 = 16;
constexpr size_t kTsWorld = 256;

void FillTransformConstants(const State& s, GuestExtent size, DrawConstants& c, float place_a, float place_b) {
    uint32_t gw = size.w;
    uint32_t gh = size.h;
    // world, view, projection, then the viewport inside the target
    float wv[16];
    float wvp[16];
    // an all-zero world or view never means anything a draw could use (on the console it draws nothing either way):
    // the identity. The Third Age draws its movies with only the projection set and the other two cleared
    // (jobs 036-038: wvp all zeros, film black with its sound playing).
    static const float kIdentity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    auto usable = [](const float* m) {
        for (int i = 0; i < 16; i++)
            if (m[i] != 0.0f) return m;
        LOG_FIRST(1, "gpu: an all-zero world or view transform drawn as the identity");
        return kIdentity;
    };
    // D3DRS_VERTEXBLEND (world 1 to 3 weighted in) isn't drawn: only world 0. Logged when a game asks for it (#127:
    // whether The Third Age's figures do, when Morgul Dispel draws one as spikes)
    if (s.rs[kRsVertexBlend])
        LOG_FIRST(4, "gpu: a fixed function draw with vertex blending %u (world 1-3 not applied)", s.rs[kRsVertexBlend]);
    MatMul(usable(s.transforms[kTsWorld].data()), usable(s.transforms[kTsView].data()), wv);
    MatMul(wv, s.transforms[kTsProjection].data(), wvp);
    // moved sideways by the game (g_ortho_place): clip x' = a * x + b * w
    if (place_a != 1.0f || place_b != 0.0f)
        for (int r = 0; r < 4; r++) wvp[r * 4] = place_a * wvp[r * 4] + place_b * wvp[r * 4 + 3];
    const auto& v = s.viewport;
    float sx = float(v.w) / gw;
    float sy = float(v.h) / gh;
    float ox = (2.0f * v.x + v.w) / gw - 1;
    float oy = 1 - (2.0f * v.y + v.h) / gh;
    float vpm[16] = {sx, 0, 0, 0, 0, sy, 0, 0, 0, 0, v.max_z - v.min_z, 0, ox, oy, v.min_z, 1};
    float full[16];
    MatMul(wvp, vpm, full);
    Transpose(full, c.wvp);
    Transpose(wv, c.wv);
    // normals take the inverse transpose of the upper 3x3
    float n[16] = {};
    InverseTranspose3x3(wv, n);
    Transpose(n, c.wvn);
    for (int t = 0; t < 4; t++) Transpose(s.transforms[kTsTexture0 + size_t(t)].data(), c.tm[t]);
}

// D3DLIGHT8 as floats: Type, Diffuse[4], Specular[4], Ambient[4], Position[3], Direction[3], Range, Falloff,
// Attenuation0 to 2, Theta, Phi
constexpr int kLightFloats = 26;
constexpr int kLightDiffuse = 1;
constexpr int kLightSpecular = 5;
constexpr int kLightAmbient = 9;
constexpr int kLightPosition = 13;
constexpr int kLightDirection = 16;
constexpr int kLightRange = 19;
constexpr int kLightFalloff = 20;
constexpr int kLightAttenuation0 = 21;
constexpr int kLightAttenuation1 = 22;
constexpr int kLightAttenuation2 = 23;
constexpr int kLightTheta = 24;
constexpr int kLightPhi = 25;

static void LightToView(const std::array<uint32_t, kLightFloats>& l, const float* vm, float (&o)[7][4]) {
    float f[kLightFloats];
    std::memcpy(f, l.data(), sizeof(f));
    for (int j = 0; j < 4; j++) {
        o[0][j] = f[kLightDiffuse + j];
        o[1][j] = f[kLightSpecular + j];
        o[2][j] = f[kLightAmbient + j];
    }
    const float* pos = f + kLightPosition;
    const float* dir = f + kLightDirection;
    for (int j = 0; j < 3; j++) {
        o[3][j] = pos[0] * vm[j] + pos[1] * vm[4 + j] + pos[2] * vm[8 + j] + vm[12 + j];
        o[4][j] = dir[0] * vm[j] + dir[1] * vm[4 + j] + dir[2] * vm[8 + j];
    }
    o[3][3] = f[kLightRange];
    o[4][3] = f[kLightFalloff];
    o[5][0] = f[kLightAttenuation0];
    o[5][1] = f[kLightAttenuation1];
    o[5][2] = f[kLightAttenuation2];
    o[6][0] = std::cos(f[kLightTheta] * 0.5f);
    o[6][1] = std::cos(f[kLightPhi] * 0.5f);
}

void FillLightConstants(const State& s, const FixedKey& fk, DrawConstants& c) {
    std::memcpy(c.mat, s.material.data(), sizeof(float) * 16);
    c.mat[4][0] = s.material[16];
    Color(s.rs[kRsAmbient], c.amb);
    // lights to view space
    const float* vm = s.transforms[kTsView].data();
    for (int i = 0; i < 8; i++) {
        if (!((fk.types >> (i * 2)) & 3)) continue;
        LightToView(s.lights[size_t(i)], vm, c.lt[i]);
    }
}

// ---- the draw's shaders, chosen the same way by every backend

TexKind TextureKind(const TextureDesc& d) {
    if (d.cube) return kTexCube;
    if (d.depth > 1) return kTex3D;
    return kTex2D;
}

ShaderChoice ClassifyShaders(const State& s, const Assembled& a, uint32_t count) {
    ShaderChoice sh;
    // a shader made from a declaration alone (no program) is the fixed function pipeline on those inputs
    sh.prog = (s.vs_handle & 1) && s.vs && !s.vs->program.empty();
    // up to a quad with no depth test: it may be a pass over the whole target, see QuadHlsl
    sh.quad = count <= kQuadVertices && !s.rs[kRsZEnable];
    sh.fixed_transform = !sh.prog && !a.pretransformed;
    if (!sh.prog) sh.fk = MakeFixedKey(s);
    return sh;
}

// the program's hash is cached in the guest shader object
uint64_t MemSig(uint32_t data, uint32_t total) {
    const uint8_t* p = static_cast<const uint8_t*>(kernel::HostPtr(data));
    uint64_t sig = Hash(&total, sizeof(total));
    if (total <= kSigWholeMax) return Hash(p, total, sig);
    for (uint32_t i = 0; i < kSigSamples; i++)
        sig = Hash(p + uint64_t(total - kSigSampleBytes) * i / (kSigSamples - 1), kSigSampleBytes, sig);
    return sig;
}

namespace {
bool ReadSeedString(FILE* f, std::string& out) {
    uint32_t n = 0;
    if (std::fread(&n, 4, 1, f) != 1 || n > (16u << 20)) return false;
    out.resize(n);
    return n == 0 || std::fread(out.data(), 1, n, f) == n;
}
}  // namespace

std::vector<SeedShader> ReadShaderSeed(const std::filesystem::path& file) {
    std::vector<SeedShader> v;
    FILE* f = _wfopen(file.c_str(), L"rb");
    if (!f) return v;
    char magic[4];
    if (std::fread(magic, 4, 1, f) == 1 && !std::memcmp(magic, "ASS1", 4)) {
        SeedShader s;
        while (ReadSeedString(f, s.entry) && ReadSeedString(f, s.profile) && ReadSeedString(f, s.src)) v.push_back(s);
    }
    std::fclose(f);
    return v;
}

uint64_t PackHash(const TextureDesc& d, const uint8_t* p, const uint32_t* colours) {
    uint64_t seed = uint64_t(d.format) | uint64_t(d.width) << 8 | uint64_t(d.height) << 24 | uint64_t(d.levels) << 40;
    uint64_t h = Hash(p, TotalSize(d), seed);
    if (colours) h = Hash(colours, 256 * sizeof(uint32_t), h);
    return h;
}

void PackDump(pack::Format pf, const TextureDesc& d, uint64_t h, const std::vector<std::vector<uint8_t>>& levels,
              std::unordered_set<uint64_t>& dumped) {
    if (levels.empty() || !dumped.insert(h).second) return;
    // level 0 as a PNG, written on the pack thread
    std::vector<uint8_t> rgba;
    std::filesystem::path file = app::TextureDir() / "dump" / pack::PngName(d.width, d.height, h);
    std::error_code ec;
    if (std::filesystem::exists(file, ec)) return;
    if (pack::ToRgba(pf, d.width, d.height, levels[0], rgba))
        pack::WritePngLater(file, d.width, d.height, std::move(rgba));
    else
        LOG_FIRST(4, "texture pack: %s is in a format a PNG does not take", file.filename().string().c_str());
}

bool PackMake(pack::Format pf, const TextureDesc& d, uint64_t h, const uint8_t* p, const uint32_t* colours,
              pack::Image& img) {
    bool got = pack::g_builtin_contents &&
               pack::g_builtin_contents({d.format, d.width, d.height, d.levels, p, TotalSize(d), colours}, img);
    if (!got && pack::g_builtin) got = pack::g_builtin(h, d.width, d.height, img);
    if (!got && pack::g_upscale && !d.linear && pack::g_upscale(h)) {
        // a picture the game asks to be redrawn larger: level 0 decoded, upscaled 4x, its levels made anew
        std::vector<uint8_t> px, rgba;
        uint32_t pitch;
        DecodeLevel(d, 0, 0, p, colours, px, pitch);
        uint32_t rb = pack::RowBytes(pf, d.width), rows = pack::Rows(pf, d.height);
        std::vector<uint8_t> packed(size_t(rb) * rows);
        for (uint32_t y = 0; y < rows && size_t(y + 1) * pitch <= px.size(); y++)
            std::memcpy(&packed[size_t(y) * rb], &px[size_t(y) * pitch], std::min(rb, pitch));
        if (pack::ToRgba(pf, d.width, d.height, packed, rgba)) {
            img = {};
            img.width = d.width * 4;
            img.height = d.height * 4;
            img.format = pack::Format::RGBA8;
            pack::Upscale(rgba, d.width, d.height, 4, img.levels.emplace_back());
            pack::MakeLevels(img);
            got = true;
            LOGR("texture: %ux%u picture %016llx redrawn at 4x", d.width, d.height, (unsigned long long)h);
        }
    }
    return got;
}

void ArtShotSave(const std::string& path, const std::vector<uint8_t>& px, uint32_t w, uint32_t h) {
    auto lum = [&](uint32_t x, uint32_t y) {
        const uint8_t* p = &px[(size_t(y) * w + x) * 4];
        return (int(p[0]) + 2 * int(p[1]) + int(p[2])) / 4;  // BGRA
    };
    auto row_dark = [&](uint32_t y) {
        int sum = 0;
        for (uint32_t x = 0; x < w; x += 4) sum += lum(x, y);
        return sum / int((w + 3) / 4) < 12;
    };
    auto col_dark = [&](uint32_t x, uint32_t y0, uint32_t y1) {
        int sum = 0;
        for (uint32_t y = y0; y < y1; y += 4) sum += lum(x, y);
        return sum / int(std::max(1u, (y1 - y0 + 3) / 4)) < 12;
    };
    uint32_t y0 = 0, y1 = h, x0 = 0, x1 = w;
    while (y0 < h && row_dark(y0)) y0++;
    while (y1 > y0 && row_dark(y1 - 1)) y1--;
    while (x0 < w && col_dark(x0, y0, y1)) x0++;
    while (x1 > x0 && col_dark(x1 - 1, y0, y1)) x1--;
    uint32_t cw = x1 > x0 ? x1 - x0 : 0, ch = y1 > y0 ? y1 - y0 : 0;
    if (cw < w / 2 || ch < h / 3) return;  // nearly black: a later frame
    long long total = 0;
    for (uint32_t y = y0; y < y1; y += 2)
        for (uint32_t x = x0; x < x1; x += 2) total += lum(x, y);
    if (total / std::max(1LL, (long long)((cw + 1) / 2) * ((ch + 1) / 2)) < 40) return;  // too dark to be a picture
    std::vector<uint8_t> out(size_t(cw) * ch * 4);
    for (uint32_t y = 0; y < ch; y++)
        for (uint32_t x = 0; x < cw; x++) {
            const uint8_t* s = &px[(size_t(y + y0) * w + x + x0) * 4];
            uint8_t* d = &out[(size_t(y) * cw + x) * 4];
            d[0] = s[2]; d[1] = s[1]; d[2] = s[0]; d[3] = 255;
        }
    {
        std::lock_guard lock(g_art_shot_lock);
        if (g_art_shot != path) return;  // asked for another meanwhile
        g_art_shot.clear();
    }
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(path).parent_path(), ec);
    pack::WritePngLater(path, cw, ch, std::move(out));
    LOGR("art: %s (%ux%u)", path.c_str(), cw, ch);
}

double MovieClock() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

void EnsureProgramHash(const State& s) {
    if (!s.vs->hash) s.vs->hash = Hash(s.vs->program.data(), s.vs->program.size() * 4) | 1;
}

// vertex shader cache key salts
constexpr uint64_t kDeclarationSalt = 0x10000;    // fixed function seed, above the 16 bit register mask
constexpr uint64_t kSpriteSalt = 0x5B7E0000;        // the SpriteHlsl variant, for point sprites
constexpr uint64_t kPretransformedSalt = 0x5A5A;  // screen space fixed function vertices, apart from untransformed
constexpr uint64_t kQuadSalt = 0xC3C30000;        // the QuadHlsl variant, apart from the plain shader

uint64_t VertexKey(const State& s, const Assembled& a, const ShaderChoice& sh) {
    uint64_t seed = sh.prog ? s.vs->hash ^ a.regs : Hash(&s.vs_handle, 4, a.regs | kDeclarationSalt);
    uint64_t vkey = Hash(&a.decode, 8, seed);
    if (!sh.prog && a.pretransformed) vkey ^= kPretransformedSalt;
    if (sh.quad) vkey ^= kQuadSalt;
    if (!sh.prog) vkey = Hash(&sh.fk, sizeof(sh.fk), vkey);
    if (a.topology == Topology::Sprites) vkey ^= kSpriteSalt;
    return vkey;
}

std::string VertexHlsl(const State& s, const Assembled& a, const ShaderChoice& sh) {
    std::string src = sh.prog ? VertexProgramHlsl(s.vs->program, a.regs, a.decode)
                              : FixedVertexHlsl(a.regs, a.pretransformed, a.decode, sh.fk);
    if (a.topology == Topology::Sprites) src = SpriteHlsl(std::move(src), sh.prog);
    return src;
}

}  // namespace gpu

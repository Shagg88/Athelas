#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "gpu/state.h"

// HLSL for the title's shaders and for its fixed function state, per the XDK's definitions of both
namespace gpu {

enum TexKind : uint8_t { kTexNone, kTex2D, kTex3D, kTexCube };

struct TexInfo {
    uint8_t kind = kTexNone;
    uint8_t rect = 0;    // linear texture, coordinates in texels
    uint8_t shadow = 0;  // depth texture: 1 D24, 2 D16
    uint8_t flags = 0;   // kTexWide; bits 0 and 1 are a backend extension's
};
enum : uint8_t {
    kTexWide = 4,  // an upscaled target shrunk by the pass: each tap averaged over console texels
    kTexSharp = 8, // a HUD or menu picture: sharpened at its own texel size (spread: texel step, strength)
    kTexSmooth = 16, // a HUD or menu picture the game reads unfiltered, drawn larger: a bicubic (Catmull-Rom) upscale
                     // through a linear sampler (spread: texel step)
    kTexCrisp = 32,  // with kTexSmooth, an alpha-only picture (a font): the upscaled edge kept a pixel wide
    kTexExact = 64,  // a target read where the game's coordinates say, without the half texel back (Extension::Sampled)
    kTexOpaque = 128, // a target read as a picture without alpha (X8R8G8B8, X1R5G5B5): alpha reads as 1, as on the console
};

struct PixelKey {
    uint32_t programmable = 0;
    // combiners, straight from D3DPIXELSHADERDEF
    uint32_t count = 0, rgb_in[8] = {}, rgb_out[8] = {}, a_in[8] = {}, a_out[8] = {}, final_abcd = 0, final_efg = 0;
    uint32_t tex_modes = 0, dot_mapping = 0, input_texture = 0, compare_mode = 0;
    // fixed function stages: colorop, arg1, arg2, arg0, alphaop, arg1, arg2, arg0, result
    uint32_t ff[4][9] = {};
    TexInfo tex[4];
    uint32_t alphakill = 0;  // bit per stage
    uint32_t flat = 0, two_sided = 0;
    uint32_t proj = 0;       // fixed function: bit per stage sampled at coordinates divided by w
    uint32_t quad = 0;       // a screen quad: QuadHlsl
    uint32_t alphatest = 0;  // alpha test on: only then may the shader discard (a discard turns off early depth tests)
    // the console's colour key (D3DTSS_COLORKEYOP, 2 bits a stage: 1 alpha, 2 rgba, 3 kill) and the colour each stage
    // keys out (D3DTSS_COLORKEYCOLOR, RGB): The Third Age keys magenta out of its button pictures (GitHub #100)
    uint32_t colorkey = 0, key_color[4] = {}, colorkey_mode = 0;  // mode: 4 bits a stage, see cktex
    bool operator==(const PixelKey& o) const;
};

uint64_t Hash(const void* p, size_t n, uint64_t h = 1469598103934665603ull);

PixelKey MakePixelKey(const State& s, const TexInfo tex[4]);

// vertex program microcode to HLSL, regs is the bit mask of v registers the draw supplies
// decode: VertexDecode per register, 4 bits each, for elements the input assembler hands over raw
std::string VertexProgramHlsl(const std::vector<uint32_t>& program, uint16_t regs, uint64_t decode = 0);
// fixed function vertex state a shader is built for
struct FixedKey {
    uint32_t light = 0;    // bit 0 lighting, 1 specular, 2 local viewer, 3 normalize, then D3DMCS 2 bits each from bit 8:
                           // diffuse, specular, ambient, emissive (material when the vertex lacks that colour)
    uint32_t types = 0;    // D3DLIGHTTYPE per light, 2 bits each, 0 off
    uint32_t tex[4] = {};  // per stage: coordinate set, texgen at bit 4, D3DTTFF count at bit 8, projected bit 11, set size at bit 12
};
FixedKey MakeFixedKey(const State& s);
std::string FixedVertexHlsl(uint16_t regs, bool pretransformed, uint64_t decode = 0, const FixedKey& f = {});
std::string PixelHlsl(const PixelKey& k);
// a screen quad's vertex or pixel shader: texture coordinates as the quad was drawn, before its far edges were pulled out
std::string QuadHlsl(std::string s);
// a shader for a draw into a frame an upscaler (FSR, DLSS) takes: the vertex shader also works out where the vertex was a
// frame earlier (the previous frame's constants, cbuffer b2) and jitters the position; the pixel shader writes the
// motion, from the pixel to its place a frame earlier in UV units, to a second target. Separate shaders from the
// ordinary ones (their keys are salted), so those, and the shader seeds, stay as they are.
enum MotionKind { kMotionNone = 0, kMotionProgram = 1, kMotionFixed = 2, kMotionFlat = 3 };  // flat: screen space, still
std::string MotionHlsl(std::string s, MotionKind vertex);   // a vertex shader's source
std::string MotionPixelHlsl(std::string s);                 // a pixel shader's source
// a vertex shader's source for point sprites (Topology::Sprites): drawn per point as an instance of 6 vertices, each
// moved out from the point by half its size to a corner of a square; texture stage 3 gets the corner's coordinates
// (0,0 top left to 1,1), as the console's rasterizer gives point sprites (xemu: psh.c pT3 = gl_PointCoord).
// The size: a vertex program's oPts with point scaling on, else D3DRS_POINTSIZE (xemu: vsh.c); fixed function with
// scaling: D3D's size * height * sqrt(1 / (A + B d + C d^2)), d the eye distance. Clamped to min and max.
std::string SpriteHlsl(std::string s, bool program);

// HLSL a backend extension adds; the defaults write the console path
struct ShaderHooks {
    virtual ~ShaderHooks() = default;
    // the cbuffer line for DrawConstants::ext
    virtual std::string Constants() const;
    // float4 shadow(Texture2D<float> t, SamplerComparisonState s, float2 uv, float z, int fmt, float2 px, float2 size)
    virtual std::string Shadow() const;
    // what spreadtap scales a render target's colour by
    virtual std::string ReadScale(const TexInfo&) const { return "1"; }
    // a cube sampled along dir at stage i, empty for a plain sample
    virtual std::string Cube(const TexInfo&, int, const std::string&) const { return {}; }
    // after stage i's fetch
    virtual std::string Fetched(const TexInfo&, int) const { return {}; }
    // outc to the target, after the alpha test
    virtual std::string Output() const;
};
inline const ShaderHooks* g_shader_hooks = nullptr;

// the constant buffer layout both stages share, register b1
struct DrawConstants {
    float surf[4];      // target width, height, 1 / depth scale, 0
    float fog[4];       // start, end, density, mode
    float fog_color[4];
    float misc[4];      // alpha ref, alpha func, shadow func, specular
    float pc[18][4];    // combiner c0 c1 per stage, then final c0 c1
    float tfactor[4];
    float texsize[4][4];
    float bump[4][4];   // 00 01 10 11
    float bumpl[4][4];  // scale offset
    float wvp[16];      // fixed function
    float ext[4];       // a backend extension's, declared by ShaderHooks::Constants
    float spread[4][4]; // kTexWide: tap step in uv, taps per axis; kTexSharp: texel in uv, strength
    // fixed function, lit in view space
    float wv[16];
    float wvn[16];       // normals: inverse transpose of wv
    float tm[4][16];     // texture transforms
    float mat[5][4];     // material diffuse, ambient, specular, emissive, power
    float amb[4];        // D3DRS_AMBIENT
    float widen[4];      // x: a vertex program's 3D (perspective) positions widened by it, 0 off (g_program_widen)
                         // y, z: a vertex program's 2D positions moved sideways, x' = y * x + z; y 0 off (g_ortho_place)
    float orbit[2][4];   // free camera test (g_orbit_*): on, yaw, pitch, pivot; p11, p22, a, b
    float lt[8][7][4];   // per light: diffuse, specular, ambient, position range, direction falloff, attenuation, cos theta/2 phi/2
    // points (SpriteHlsl; only its shaders declare these): size, min, max (pixels), scale enable; A, B, C, sprite
    float sprite[2][4];
};

// DrawConstants::sprite from the point render states (floats held as their bits); max 0 or below min: 64 (D3D's)
inline void FillSpriteConstants(const State& s, DrawConstants& c) {
    auto f = [&](uint32_t r) { float v; std::memcpy(&v, &s.rs[r], 4); return v; };
    float mn = std::max(f(kRsPointSizeMin), 0.0f), mx = f(kRsPointSizeMax);
    if (!(mx > mn)) mx = 64.0f;
    c.sprite[0][0] = f(kRsPointSize);
    c.sprite[0][1] = mn;
    c.sprite[0][2] = mx;
    c.sprite[0][3] = s.rs[kRsPointScaleEnable] ? 1.0f : 0.0f;
    c.sprite[1][0] = f(kRsPointScaleA);
    c.sprite[1][1] = f(kRsPointScaleB);
    c.sprite[1][2] = f(kRsPointScaleC);
    c.sprite[1][3] = s.rs[kRsPointSpriteEnable] ? 1.0f : 0.0f;  // texture stage 3 gets the square's coordinates
    if (!(c.sprite[0][0] > 0.0f)) c.sprite[0][0] = 1.0f;       // size 0: one pixel (xemu)
}

}  // namespace gpu

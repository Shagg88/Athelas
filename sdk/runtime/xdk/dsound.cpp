// DirectSound (XDK 5849) on a host software mixer. Buffers and streams are read from guest memory as they play.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "cpu/det_math.h"
#include "audio/audio.h"
#include "audio/reverb.h"
#include "kernel/lockstep.h"
#include "xbe/xbe.h"
#include "xdk/hle.h"
#include "xdk/layout.h"

using namespace kernel;

namespace kernel {
extern const xbe::Image* g_image;
}
namespace dispatch {
X86Func* Find(uint32_t guest);
}

// configs written before the SDK knew the name
#ifndef SYM_IDirectSound_SynchPlayback
#define SYM_IDirectSound_SynchPlayback FFFFFF00
#define HAS_IDirectSound_SynchPlayback 0
#endif
#ifndef SYM_IDirectSound_DownloadEffectsImage
#define SYM_IDirectSound_DownloadEffectsImage FFFFFF01
#define HAS_IDirectSound_DownloadEffectsImage 0
#endif
#ifndef SYM_IDirectSound_GetEffectData
#define SYM_IDirectSound_GetEffectData FFFFFF02
#define HAS_IDirectSound_GetEffectData 0
#endif
#ifndef SYM_IDirectSound_CommitEffectData
#define SYM_IDirectSound_CommitEffectData FFFFFF03
#define HAS_IDirectSound_CommitEffectData 0
#endif
#ifndef SYM_IDirectSound_GetOutputLevels
#define SYM_IDirectSound_GetOutputLevels FFFFFF04
#define HAS_IDirectSound_GetOutputLevels 0
#endif
#ifndef SYM_IDirectSoundBuffer_SetPlayRegion
#define SYM_IDirectSoundBuffer_SetPlayRegion FFFFFF05
#define HAS_IDirectSoundBuffer_SetPlayRegion 0
#endif
#ifndef SYM_IDirectSoundBuffer_SetAllParameters
#define SYM_IDirectSoundBuffer_SetAllParameters FFFFFF06
#define HAS_IDirectSoundBuffer_SetAllParameters 0
#endif
#ifndef SYM_IDirectSoundBuffer_SetFormat
#define SYM_IDirectSoundBuffer_SetFormat FFFFFF07
#define HAS_IDirectSoundBuffer_SetFormat 0
#endif
#ifndef SYM_IDirectSoundBuffer_SetOutputBuffer
#define SYM_IDirectSoundBuffer_SetOutputBuffer FFFFFF08
#define HAS_IDirectSoundBuffer_SetOutputBuffer 0
#endif
#ifndef SYM_IDirectSoundBuffer_SetRolloffCurve
#define SYM_IDirectSoundBuffer_SetRolloffCurve FFFFFF09
#define HAS_IDirectSoundBuffer_SetRolloffCurve 0
#endif
#ifndef SYM_IDirectSoundBuffer_StopEx
#define SYM_IDirectSoundBuffer_StopEx FFFFFF0A
#define HAS_IDirectSoundBuffer_StopEx 0
#endif
#ifndef SYM_DirectSoundUseLightHRTF
#define SYM_DirectSoundUseLightHRTF FFFFFF0B
#define HAS_DirectSoundUseLightHRTF 0
#endif
// XDK 4928 (The Two Towers) names, absent from 5849 configs
#ifndef SYM_IDirectSound_SetAllParameters
#define SYM_IDirectSound_SetAllParameters FFFFFE51
#define HAS_IDirectSound_SetAllParameters 0
#endif
#ifndef SYM_IDirectSoundBuffer_AddRef
#define SYM_IDirectSoundBuffer_AddRef FFFFFE52
#define HAS_IDirectSoundBuffer_AddRef 0
#endif
#ifndef SYM_IDirectSoundBuffer_PlayEx
#define SYM_IDirectSoundBuffer_PlayEx FFFFFE40
#define HAS_IDirectSoundBuffer_PlayEx 0
#endif
#ifndef SYM_IDirectSoundBuffer_PauseEx
#define SYM_IDirectSoundBuffer_PauseEx FFFFFE41
#define HAS_IDirectSoundBuffer_PauseEx 0
#endif
#ifndef SYM_IDirectSoundBuffer_SetPitch
#define SYM_IDirectSoundBuffer_SetPitch FFFFFE42
#define HAS_IDirectSoundBuffer_SetPitch 0
#endif
#ifndef SYM_IDirectSoundBuffer_SetLFO
#define SYM_IDirectSoundBuffer_SetLFO FFFFFE43
#define HAS_IDirectSoundBuffer_SetLFO 0
#endif
#ifndef SYM_IDirectSoundBuffer_SetEG
#define SYM_IDirectSoundBuffer_SetEG FFFFFE44
#define HAS_IDirectSoundBuffer_SetEG 0
#endif
#ifndef SYM_IDirectSoundBuffer_SetConeAngles
#define SYM_IDirectSoundBuffer_SetConeAngles FFFFFE45
#define HAS_IDirectSoundBuffer_SetConeAngles 0
#endif
#ifndef SYM_IDirectSoundBuffer_SetConeOrientation
#define SYM_IDirectSoundBuffer_SetConeOrientation FFFFFE46
#define HAS_IDirectSoundBuffer_SetConeOrientation 0
#endif
#ifndef SYM_IDirectSoundBuffer_SetConeOutsideVolume
#define SYM_IDirectSoundBuffer_SetConeOutsideVolume FFFFFE47
#define HAS_IDirectSoundBuffer_SetConeOutsideVolume 0
#endif
#ifndef SYM_IDirectSoundBuffer_SetMode
#define SYM_IDirectSoundBuffer_SetMode FFFFFE48
#define HAS_IDirectSoundBuffer_SetMode 0
#endif
#ifndef SYM_IDirectSoundBuffer_SetDistanceFactor
#define SYM_IDirectSoundBuffer_SetDistanceFactor FFFFFE49
#define HAS_IDirectSoundBuffer_SetDistanceFactor 0
#endif
#ifndef SYM_IDirectSoundBuffer_SetDopplerFactor
#define SYM_IDirectSoundBuffer_SetDopplerFactor FFFFFE4A
#define HAS_IDirectSoundBuffer_SetDopplerFactor 0
#endif
#ifndef SYM_IDirectSoundBuffer_SetRolloffFactor
#define SYM_IDirectSoundBuffer_SetRolloffFactor FFFFFE4B
#define HAS_IDirectSoundBuffer_SetRolloffFactor 0
#endif
#ifndef SYM_CDirectSoundStream_SetPitch
#define SYM_CDirectSoundStream_SetPitch FFFFFE4C
#define HAS_CDirectSoundStream_SetPitch 0
#endif
#ifndef SYM_CDirectSoundStream_SetLFO
#define SYM_CDirectSoundStream_SetLFO FFFFFE4D
#define HAS_CDirectSoundStream_SetLFO 0
#endif
#ifndef SYM_CDirectSoundStream_SetEG
#define SYM_CDirectSoundStream_SetEG FFFFFE4E
#define HAS_CDirectSoundStream_SetEG 0
#endif
#ifndef SYM_CDirectSoundStream_SetOutputBuffer
#define SYM_CDirectSoundStream_SetOutputBuffer FFFFFE4F
#define HAS_CDirectSoundStream_SetOutputBuffer 0
#endif
#ifndef SYM_IDirectSound_CreateSoundStream
#define SYM_IDirectSound_CreateSoundStream FFFFFE50
#define HAS_IDirectSound_CreateSoundStream 0
#endif
#ifndef SYM_IDirectSoundStream_SetEG
#define SYM_IDirectSoundStream_SetEG FFFFFF0C
#define HAS_IDirectSoundStream_SetEG 0
#endif

namespace {

constexpr uint32_t kStreamVtable = SYM(DSound_StreamVtable);  // CDirectSoundStream XMediaObject vtable
constexpr uint32_t kStreamVtable2 = SYM(DSound_StreamVtable2);
constexpr uint32_t kPacketPending = 0x8000000A, kFlushed = 0x80004004;  // E_PENDING, E_ABORT

struct Packet {
    uint32_t data, size, completed_ptr, status_ptr, context;
    uint32_t used = 0;
};

struct Voice {
    uint32_t obj = 0;
    bool stream = false;
    float stat_src = 0, stat_out = 0;  // DSOUND_STATS: this voice's loudest sample before and after its volume
    uint32_t output = 0;  // IDirectSoundBuffer_SetOutputBuffer: the buffer this voice plays into (dsound::g_output_buffers)
    uint8_t input_bin = 0;  // a mix-in buffer (DSBUFFERDESC dwInputMixBin): the effect-send bin it plays (dsound::g_mixin_buffers)
    int refs = 1;
    // format
    uint16_t tag = 1, channels = 1, bits = 16, align = 2;
    uint32_t rate = 48000;
    // buffer
    // play region in bytes from data, loop region in bytes from the play region
    uint32_t data = 0, bytes = 0, loop_start = 0, loop_len = 0, play_start = 0, play_len = 0;
    uint32_t owned = 0;  // memory the library made for the buffer
    bool playing = false, looping = false, paused = false;
    bool sync = false;  // held until IDirectSound_SynchPlayback
    bool active = false, ending = false;  // stream: took a packet since it went quiet, quiet again once they run out
    double pos = 0;  // frames
    uint32_t freq = 0;
    // stream
    uint32_t max_packets = 1, callback = 0, context = 0;
    std::deque<Packet> packets;
    // levels
    float volume = 1, headroom = 1;
    uint8_t nbins = 0, bin[8] = {};
    int32_t bin_mb[32] = {};  // by mix bin
    std::vector<float> curve;  // rolloff
    bool is3d = false, has_pos = false;  // has_pos: given 3D parameters (DSOUND_STATS)
    uint32_t mode = 0;  // DS3DMODE: 1 head relative, 2 disabled
    float p[3] = {}, min_dist = 1, max_dist = 1e9f;
    // ADPCM block cache
    int64_t block = -1;
    int16_t decoded[65 * 8];
};

struct Done {
    uint32_t voice, callback, context, packet_context, status;
};

std::recursive_mutex g_lock;
std::map<uint32_t, Voice> g_voices;
float g_listener[3] = {}, g_front[3] = {0, 0, 1}, g_top[3] = {0, 1, 0};
// the I3DL2 mix bin: every voice's send, through the room reverb the console's DSP ran. DSOUND_REVERB=0 leaves it out.
constexpr uint32_t kI3dl2Bin = 10;
audio::Reverb g_reverb(audio::kRate);
std::atomic<float> g_meter_peak[2] = {0.0f, 0.0f}, g_meter_rms[2] = {0.0f, 0.0f};  // Render: the mix's levels
bool g_reverb_set = false;  // no room until the title sets its listener
std::vector<float> g_send;
bool ReverbOn() {
    static const bool on = [] { const char* e = std::getenv("DSOUND_REVERB"); return !e || e[0] != '0'; }();
    return on;
}
// Completed packets' callbacks, run as the XDK runs them: in DirectSoundDoWork on the title's thread, so they never
// overlap the title's own stream code. A stream flushed or released runs its own at once, before it is gone.
std::deque<Done> g_done;
std::condition_variable_any g_done_cv;
thread_local std::vector<Done> t_flushed;  // run by the STREAM call that flushed them, once g_lock is let go
std::atomic<int64_t> g_pumped{0};          // the last DirectSoundDoWork, steady ms
bool g_started = false;
std::atomic<int> g_starts{0};  // buffer plays, for DSOUND_STATS
std::map<std::string, std::pair<int, int>> g_calls;  // DSOUND_STATS: buffer method calls, found and unknown object
void CountCall(const char* name, bool found) {
    static const bool on = std::getenv("DSOUND_STATS") != nullptr;
    if (!on) return;
    auto& c = g_calls[name];
    (found ? c.first : c.second)++;
}
uint32_t g_ds = 0;

float Db(int32_t hundredths) { return hundredths <= -10000 ? 0.0f : std::pow(10.0f, hundredths / 2000.0f); }

uint32_t FramesOf(const Voice& v, uint32_t bytes) {
    if (v.tag == 0x69) return bytes / (36u * v.channels) * 64;  // WAVE_FORMAT_XBOX_ADPCM
    return bytes / std::max<uint32_t>(v.align, 1);
}
uint32_t BytesOf(const Voice& v, uint32_t frames) {
    if (v.tag == 0x69) return frames / 64 * 36 * v.channels;
    return frames * v.align;
}

const int kIndex[16] = {-1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8};
const int kStep[89] = {7,     8,     9,     10,    11,    12,    13,    14,    16,    17,    19,    21,    23,    25,    28,
                       31,    34,    37,    41,    45,    50,    55,    60,    66,    73,    80,    88,    97,    107,   118,
                       130,   143,   157,   173,   190,   209,   230,   253,   279,   307,   337,   371,   408,   449,   494,
                       544,   598,   658,   724,   796,   876,   963,   1060,  1166,  1282,  1411,  1552,  1707,  1878,  2066,
                       2272,  2499,  2749,  3024,  3327,  3660,  4026,  4428,  4871,  5358,  5894,  6484,  7132,  7845,  8630,
                       9493,  10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};

// one 36 byte per channel IMA block, the voice plays 64 of its 65 frames
void DecodeBlock(const uint8_t* b, int ch, int16_t* out) {
    for (int c = 0; c < ch; c++) {
        int pred = int16_t(b[c * 4] | b[c * 4 + 1] << 8), idx = std::min<int>(b[c * 4 + 2], 88);
        out[c] = int16_t(pred);
        const uint8_t* d = b + ch * 4;
        for (int k = 0; k < 8; k++)
            for (int j = 0; j < 8; j++) {
                int n = (d[(k * ch + c) * 4 + j / 2] >> ((j & 1) * 4)) & 15;
                int step = kStep[idx], diff = step >> 3;
                if (n & 1) diff += step >> 2;
                if (n & 2) diff += step >> 1;
                if (n & 4) diff += step;
                pred = std::clamp(n & 8 ? pred - diff : pred + diff, -32768, 32767);
                idx = std::clamp(idx + kIndex[n], 0, 88);
                out[(1 + k * 8 + j) * ch + c] = int16_t(pred);
            }
    }
}

// sample of channel c at frame f of memory starting at data
float Sample(Voice& v, uint32_t data, uint32_t f, int c) {
    c = std::min<int>(c, v.channels - 1);
    const uint8_t* p = static_cast<const uint8_t*>(HostPtr(data));
    if (v.tag == 0x69) {
        int64_t at = int64_t(data) + int64_t(f / 64) * 36 * v.channels;
        if (at != v.block) {
            DecodeBlock(static_cast<const uint8_t*>(HostPtr(uint32_t(at))), std::min<int>(v.channels, 8), v.decoded);
            v.block = at;
        }
        return v.decoded[(f % 64) * v.channels + c] / 32768.0f;
    }
    if (v.bits == 8) return (p[f * v.align + c] - 128) / 128.0f;
    int16_t s;
    std::memcpy(&s, p + f * v.align + c * 2, 2);
    return s / 32768.0f;
}

void Complete(Voice& v, Packet& pk, uint32_t status) {
    if (pk.completed_ptr) W32(pk.completed_ptr, status == 0 ? pk.size : pk.used);
    if (pk.status_ptr) W32(pk.status_ptr, status);
    if (v.callback) {
        g_done.push_back({v.obj, v.callback, v.context, pk.context, status});
        g_done_cv.notify_one();
    } else if (pk.context) {
        if (ObjectRef e = FromHandle(pk.context)) SetEvent(*e);
    }
}

}  // namespace
namespace dsound {
// set by a game: a voice given an output buffer (IDirectSoundBuffer_SetOutputBuffer) is heard at that buffer's
// volume and mix bins, as the console's mixer routed it (Fellowship's DirectMusic notes, #90); off, it keeps its own
bool g_output_buffers = false;
// set by a game: a voice's effect-send bins (11 and up) are heard through the mix-in buffers made to read them, at
// their volumes and mix bins, as the console's mixer did (#92: Fellowship's Bag End crickets go to bins 27 and 28,
// read by two of the ten mix-in buffers the game makes at 0x8BB20); off, such a voice plays at the front as before
bool g_mixin_buffers = false;
}  // namespace dsound
namespace {
uint32_t g_mixin[32] = {};  // the mix-in buffer reading each bin (dsound::g_mixin_buffers)
// a mix-in buffer's level on host left and right: its volume into its own mix bins (front left and right if none)
bool MixinLevels(uint32_t b, float out[2]);
}  // namespace
namespace {
void LevelsOwn(Voice& v, float g[2][2]);
Voice* Find(uint32_t obj);
// 5.1 (audio::Channels() 6): the mixer asks LevelsOwn for each voice channel's level on the centre, sub and rear
// speakers here (0 C, 1 LFE, 2 rear left, 3 rear right); null in stereo and for every other caller, which keeps the
// stereo fold (centre to both sides, rear pairs to their side)
thread_local float (*t_ext)[4] = nullptr;
void Levels(Voice& v, float g[2][2]) {
    LevelsOwn(v, g);
    if (!dsound::g_output_buffers || !v.output) return;
    Voice* d = Find(v.output);
    if (!d || d == &v) return;
    float dg[2][2];
    float (*ext)[4] = t_ext;
    t_ext = nullptr;  // the output buffer's own sends only scale this voice
    LevelsOwn(*d, dg);
    t_ext = ext;
    // the voice keeps its own pan and 3D placement; each side is scaled by the output buffer's level on that side
    for (int c = 0; c < 2; c++) {
        g[c][0] *= std::max(dg[0][0], dg[1][0]);
        g[c][1] *= std::max(dg[0][1], dg[1][1]);
    }
    if (ext) {
        float m = std::max({dg[0][0], dg[0][1], dg[1][0], dg[1][1]});
        for (int c = 0; c < 2; c++)
            for (int k = 0; k < 4; k++) ext[c][k] *= m;
    }
}
// a routed voice's reverb send follows its output buffer's level too (the louder side of that buffer)
float OutputScale(Voice& v) {
    if (!dsound::g_output_buffers || !v.output) return 1.0f;
    Voice* d = Find(v.output);
    if (!d || d == &v) return 1.0f;
    float dg[2][2];
    LevelsOwn(*d, dg);
    return std::max({dg[0][0], dg[0][1], dg[1][0], dg[1][1]});
}
// gain of voice channel c on host left and right. A hardware voice holds two channels and owns a run of slots,
// which alternate left and right.
void LevelsOwn(Voice& v, float g[2][2]) {
    static const uint8_t kFront[2] = {0, 1};
    const uint8_t* bin = v.nbins ? v.bin : kFront;
    uint32_t n = v.nbins ? v.nbins : 2, voices = (std::max<uint32_t>(v.channels, 1) - 1) / 2 + 1;
    uint32_t per = std::max<uint32_t>(n / voices, 2), step = v.channels == 1 ? 1 : 2;
    bool speakers = false;
    for (uint32_t s = 0; s < n; s++) speakers |= bin[s] < 10 && bin[s] != 3;
    // a voice with any send a mix-in plays: its other sends are not taken to the front either (as with speaker bins)
    float probe[2];
    for (uint32_t s = 0; s < n && !speakers; s++) speakers |= bin[s] > kI3dl2Bin && MixinLevels(bin[s], probe);
    float (*ext)[4] = t_ext;
    if (ext)
        for (int c = 0; c < 2; c++)
            for (int k = 0; k < 4; k++) ext[c][k] = 0;
    for (uint32_t c = 0; c < 2; c++) {
        g[c][0] = g[c][1] = 0;
        for (uint32_t s = c; c < v.channels && s < per && s < n; s += step) {
            uint32_t b = bin[s];
            float m[2];
            if (b > kI3dl2Bin && MixinLevels(b, m)) {  // an effect send that a mix-in buffer plays
                float x = Db(v.bin_mb[b]) * v.volume * v.headroom;
                g[c][0] = std::max(g[c][0], x * m[0]);
                g[c][1] = std::max(g[c][1], x * m[1]);
                continue;
            }
            // 5.1: the centre, the sub and the rear pairs (4 5, and the headphone crosstalk pair behind, 8 9) to their own
            // speakers
            if (ext && speakers && (b == 2 || b == 3 || b == 4 || b == 5 || b == 8 || b == 9)) {
                int k = b == 2 ? 0 : b == 3 ? 1 : (b & 1) ? 3 : 2;
                ext[c][k] = std::max(ext[c][k], Db(v.bin_mb[b]) * v.volume * v.headroom);
                continue;
            }
            if (speakers && (b == 3 || b > 9)) continue;  // sub and effect sends
            float x = Db(v.bin_mb[b]) * v.volume * v.headroom * (b == 2 ? 0.707f : 1.0f);
            // even bins are left, odd right, 2 is the centre
            if (!speakers || b == 2 || !(b & 1)) g[c][0] = std::max(g[c][0], x);
            if (!speakers || b == 2 || (b & 1)) g[c][1] = std::max(g[c][1], x);
        }
    }
    if (!v.is3d || v.mode == 2) return;
    bool rel = v.mode == 1;  // the position is already in listener space
    float d[3] = {v.p[0], v.p[1], v.p[2]};
    for (int i = 0; i < 3 && !rel; i++) d[i] -= g_listener[i];
    float dist = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    float att = 1;
    if (dist > v.min_dist && v.curve.empty()) {
        att = v.min_dist / std::min(dist, v.max_dist);
    } else if (dist > v.min_dist && v.max_dist > v.min_dist) {
        // points spread evenly from min to max distance, 1.0 at min
        float at = (std::min(dist, v.max_dist) - v.min_dist) / (v.max_dist - v.min_dist) * v.curve.size();
        size_t i = std::min(size_t(at), v.curve.size() - 1);
        float from = i ? v.curve[i - 1] : 1.0f;
        att = from + (v.curve[i] - from) * (at - i);
    }
    float right[3] = {g_top[1] * g_front[2] - g_top[2] * g_front[1], g_top[2] * g_front[0] - g_top[0] * g_front[2],
                      g_top[0] * g_front[1] - g_top[1] * g_front[0]};
    float side = rel ? d[0] : d[0] * right[0] + d[1] * right[1] + d[2] * right[2];
    float pan = dist > 1e-3f ? side / dist : 0.0f;
    for (int c = 0; c < 2; c++) {
        g[c][0] *= att * std::min(1.0f, 1.0f - pan);
        g[c][1] *= att * std::min(1.0f, 1.0f + pan);
    }
    if (!ext) return;
    // 5.1: a sound behind the listener moves from the front pair to the rear pair (all the way when straight behind),
    // as the console's 3D mixer placed it on a surround system
    float ahead = rel ? d[2] : d[0] * g_front[0] + d[1] * g_front[1] + d[2] * g_front[2];
    float behind = dist > 1e-3f ? std::clamp(-ahead / dist, 0.0f, 1.0f) : 0.0f;
    float front = std::cos(behind * 1.5707963f), rear = std::sin(behind * 1.5707963f);
    for (int c = 0; c < 2; c++) {
        ext[c][0] *= att;
        ext[c][1] *= att;
        ext[c][2] = ext[c][2] * att + g[c][0] * rear;
        ext[c][3] = ext[c][3] * att + g[c][1] * rear;
        g[c][0] *= front;
        g[c][1] *= front;
    }
}

bool MixinLevels(uint32_t b, float out[2]) {
    // the mix-in's own output buffer can route back to this bin (OutputScale -> LevelsOwn -> here): followed once
    static thread_local int depth = 0;
    if (!dsound::g_mixin_buffers || b > 31 || !g_mixin[b] || depth > 0) return false;
    Voice* m = Find(g_mixin[b]);
    if (!m || m->input_bin != b) return false;
    out[0] = out[1] = 0;
    if (!m->playing || m->paused) return true;  // stopped (0x8B4B0 stops the pair): what is sent to its bin is not heard
    uint32_t n = m->nbins ? m->nbins : 2;
    for (uint32_t s = 0; s < n; s++) {
        uint32_t mb = m->nbins ? m->bin[s] : s;
        if (mb == 3 || mb > 9) continue;  // a mix-in into the sub or another send: not followed
        float x = Db(m->bin_mb[mb]) * m->volume * m->headroom * (mb == 2 ? 0.707f : 1.0f);
        if (mb == 2 || !(mb & 1)) out[0] = std::max(out[0], x);
        if (mb == 2 || (mb & 1)) out[1] = std::max(out[1], x);
    }
    // a mix-in that plays into an output buffer follows that buffer's level too (dsound::g_output_buffers)
    depth++;
    float os = OutputScale(*m);
    depth--;
    out[0] *= os;
    out[1] *= os;
    return true;
}

// the voice's level into the I3DL2 bin, 0 when it sends none
float SendLevel(const Voice& v) {
    for (uint32_t s = 0; s < v.nbins; s++)
        if (v.bin[s] == kI3dl2Bin) return Db(v.bin_mb[kI3dl2Bin]) * v.volume * v.headroom;
    return 0;
}

// a stream goes quiet: the synch hold ends, a started one loses its pause as well
void Deactivate(Voice& v) {
    v.sync = false;
    if (v.active) v.active = v.paused = v.ending = false;
}

// DSOUND_DUMP=<folder> (diagnostics, #90): the mix (mix.wav) and each stereo stream's own sound before its volume
// (stream-<object>.wav) as 48 kHz 16-bit WAV files, the first 4 minutes of each
namespace {
struct Wav {
    FILE* f = nullptr;
    uint32_t frames = 0;
    void Open(const std::string& path) {
        f = std::fopen(path.c_str(), "wb");
        if (!f) return;
        uint8_t h[44] = {'R','I','F','F',0,0,0,0,'W','A','V','E','f','m','t',' ',16,0,0,0,1,0,2,0};
        uint32_t rate = audio::kRate, bps = audio::kRate * 4;
        std::memcpy(h + 24, &rate, 4); std::memcpy(h + 28, &bps, 4);
        h[32] = 4; h[34] = 16;
        std::memcpy(h + 36, "data", 4);
        std::fwrite(h, 1, 44, f);
    }
    void Add(float l, float r) {
        if (!f || frames >= 240 * audio::kRate) return;
        int16_t s[2] = {int16_t(std::clamp(l, -1.0f, 1.0f) * 32767), int16_t(std::clamp(r, -1.0f, 1.0f) * 32767)};
        std::fwrite(s, 2, 2, f);
        if (++frames % audio::kRate == 0) Finish();  // sizes right after every second, so a killed game leaves a good file
    }
    void Finish() {
        if (!f) return;
        uint32_t data = frames * 4, riff = data + 36;
        long at = std::ftell(f);
        std::fseek(f, 4, SEEK_SET); std::fwrite(&riff, 4, 1, f);
        std::fseek(f, 40, SEEK_SET); std::fwrite(&data, 4, 1, f);
        std::fseek(f, at, SEEK_SET); std::fflush(f);
    }
};
const char* DumpDir() { static const char* d = std::getenv("DSOUND_DUMP"); return d && *d ? d : nullptr; }
std::map<uint32_t, Wav> g_dumps;  // mixer thread only
struct Group {
    Wav wav;
    std::vector<float> buf;  // this block's sound, frames x 2
    void Mix(uint32_t i, float l, float r) {
        if (buf.size() < (i + 1) * 2) buf.resize((i + 1) * 2, 0.0f);
        buf[i * 2] += l;
        buf[i * 2 + 1] += r;
    }
};
std::map<uint32_t, Group> g_groups;  // mixer thread only
Group* DumpGroup(uint32_t out) {
    auto it = g_groups.find(out);
    if (it == g_groups.end()) {
        it = g_groups.emplace(out, Group{}).first;
        char name[64];
        std::snprintf(name, sizeof name, "/group-%08X.wav", out);
        it->second.wav.Open(std::string(DumpDir()) + name);
    }
    return &it->second;
}
Wav* DumpFor(uint32_t obj) {
    auto it = g_dumps.find(obj);
    if (it == g_dumps.end()) {
        it = g_dumps.emplace(obj, Wav{}).first;
        char name[64];
        std::snprintf(name, sizeof name, obj ? "/stream-%08X.wav" : "/mix.wav", obj);
        it->second.Open(std::string(DumpDir()) + name);
    }
    return &it->second;
}
}  // namespace

// the mix: front left and right into out (frames x 2); with ext (5.1), the centre, sub and rear pair into it (frames x 4)
void RenderMix(float* out, float* ext, uint32_t frames) {
    static const bool stats_on = std::getenv("DSOUND_STATS") != nullptr;
    const bool dump = DumpDir() != nullptr;
    std::memset(out, 0, frames * 2 * sizeof(float));
    if (ext) std::memset(ext, 0, frames * 4 * sizeof(float));
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    bool reverb = g_reverb_set && ReverbOn();
    if (reverb) g_send.assign(frames, 0.0f);
    for (auto& [obj, v] : g_voices) {
        if (v.paused || v.sync || (!v.stream && !v.playing)) continue;
        if (v.input_bin) continue;  // a mix-in has no data: it plays what is sent to its bin (MixinLevels), while playing
        float g[2][2], ge[2][4] = {};
        t_ext = ext ? ge : nullptr;
        Levels(v, g);
        t_ext = nullptr;
        float send = reverb ? SendLevel(v) * OutputScale(v) : 0.0f;
        uint32_t base = v.data + v.play_start;
        double step = double(v.freq ? v.freq : v.rate) / audio::kRate;
        // a buffer's loop or play range (fixed while the lock is held); mono voices read each frame once
        uint32_t start = v.looping ? FramesOf(v, v.loop_start) : 0;
        uint32_t end = v.stream ? 0 : FramesOf(v, v.looping ? v.loop_start + v.loop_len : v.play_len);
        const bool mono = v.channels == 1;
        for (uint32_t i = 0; i < frames; i++) {
            uint32_t f = uint32_t(v.pos);
            float a, b, a1, b1;  // this frame and the next, interpolated between
            if (v.stream) {
                while (!v.packets.empty() && f >= FramesOf(v, v.packets.front().size)) {
                    Packet pk = v.packets.front();
                    v.packets.pop_front();
                    pk.used = pk.size;
                    Complete(v, pk, 0);
                    v.pos -= FramesOf(v, pk.size);
                    f = uint32_t(v.pos);
                }
                if (v.packets.empty()) {
                    v.pos = 0;
                    if (v.ending) Deactivate(v);
                    break;
                }
                Packet& pk = v.packets.front();
                a = Sample(v, pk.data, f, 0);
                b = mono ? a : Sample(v, pk.data, f, 1);
                if (f + 1 < FramesOf(v, pk.size)) {
                    a1 = Sample(v, pk.data, f + 1, 0);
                    b1 = mono ? a1 : Sample(v, pk.data, f + 1, 1);
                } else if (v.packets.size() > 1) {
                    a1 = Sample(v, v.packets[1].data, 0, 0);
                    b1 = mono ? a1 : Sample(v, v.packets[1].data, 0, 1);
                } else {
                    a1 = a;
                    b1 = b;
                }
            } else {
                if (f >= end) {
                    if (!v.looping || end <= start) {
                        v.playing = false;
                        v.pos = 0;
                        break;
                    }
                    v.pos = start + std::fmod(v.pos - start, double(end - start));
                    f = uint32_t(v.pos);
                }
                if (!v.data) break;
                a = Sample(v, base, f, 0);
                b = mono ? a : Sample(v, base, f, 1);
                uint32_t next = f + 1 < end ? f + 1 : v.looping ? start : f;
                a1 = Sample(v, base, next, 0);
                b1 = mono ? a1 : Sample(v, base, next, 1);
            }
            float t = float(v.pos - f);
            a += (a1 - a) * t;
            b += (b1 - b) * t;
            if (dump && v.stream && v.channels == 2) DumpFor(obj)->Add(a, b);
            // and every voice's sound as heard, by the output buffer it plays into (group-<buffer>.wav, 00000000 the
            // voices played straight to the speakers; #92: which group the crickets are in)
            if (dump && !v.stream) DumpGroup(v.output)->Mix(i, a * g[0][0] + b * g[1][0], a * g[0][1] + b * g[1][1]);
            if (stats_on) {
                v.stat_src = std::max(v.stat_src, std::max(std::fabs(a), std::fabs(b)));
                v.stat_out = std::max(v.stat_out, std::max(std::fabs(a * g[0][0] + b * g[1][0]), std::fabs(a * g[0][1] + b * g[1][1])));
            }
            out[i * 2] += a * g[0][0] + b * g[1][0];
            out[i * 2 + 1] += a * g[0][1] + b * g[1][1];
            if (ext)
                for (int k = 0; k < 4; k++) ext[i * 4 + k] += a * ge[0][k] + b * ge[1][k];
            if (send > 0) g_send[i] += (v.channels > 1 ? 0.5f * (a + b) : a) * send;
            v.pos += step;
        }
    }
    static const bool stats = std::getenv("DSOUND_STATS") != nullptr;  // send and wet levels, every 2 s below
    static double send_e = 0, wet_e = 0, dry_e = 0;
    static int senders = 0, send_mb_min = 0, send_mb_max = -10000;
    if (stats) {
        for (uint32_t i = 0; i < frames * 2; i++) dry_e += double(out[i]) * out[i];
        if (reverb) for (uint32_t i = 0; i < frames; i++) send_e += double(g_send[i]) * g_send[i];
        for (auto& [obj, v] : g_voices) {
            bool on = v.stream ? !v.packets.empty() : v.playing;
            if (!on) continue;
            for (uint32_t k = 0; k < v.nbins; k++)
                if (v.bin[k] == kI3dl2Bin) {
                    senders++;
                    send_mb_min = std::min(send_mb_min, v.bin_mb[kI3dl2Bin]);
                    send_mb_max = std::max(send_mb_max, v.bin_mb[kI3dl2Bin]);
                }
        }
    }
    std::vector<float> before;
    if (stats) before.assign(out, out + frames * 2);
    if (reverb && !(g_reverb.Silent() && std::all_of(g_send.begin(), g_send.end(), [](float x) { return x == 0; })))
        g_reverb.Process(g_send.data(), out, frames);
    if (!before.empty())
        for (uint32_t i = 0; i < frames * 2; i++) wet_e += double(out[i] - before[i]) * (out[i] - before[i]);
    // the output meters IDirectSound_GetOutputLevels reads (Fellowship moves its characters' lips by them, #79):
    // each channel's peak since the last read that reset it, and its RMS over this block (about 10 ms)
    {
        float pk[2] = {0, 0};
        double ms[2] = {0, 0};
        for (uint32_t i = 0; i < frames; i++)
            for (int c = 0; c < 2; c++) {
                float x = std::fabs(out[i * 2 + c]);
                pk[c] = std::max(pk[c], x);
                ms[c] += double(x) * x;
            }
        for (int c = 0; c < 2; c++) {
            float was = g_meter_peak[c].load(std::memory_order_relaxed);
            while (pk[c] > was && !g_meter_peak[c].compare_exchange_weak(was, pk[c], std::memory_order_relaxed)) {}
            g_meter_rms[c].store(frames ? float(std::sqrt(ms[c] / frames)) : 0.0f, std::memory_order_relaxed);
        }
    }
    if (dump) {
        for (auto& [o, gr] : g_groups) {  // each group, the whole block (silence where none of it played)
            gr.buf.resize(size_t(frames) * 2, 0.0f);
            for (uint32_t i = 0; i < frames; i++) gr.wav.Add(gr.buf[i * 2], gr.buf[i * 2 + 1]);
            std::fill(gr.buf.begin(), gr.buf.end(), 0.0f);
        }
        Wav* m = DumpFor(0);
        for (uint32_t i = 0; i < frames; i++) m->Add(out[i * 2], out[i * 2 + 1]);
    }
    // DSOUND_STATS=1: every 2 s, what the mixer is playing (diagnostics)
    static uint64_t mixed = 0;
    static float peak = 0;
    for (uint32_t i = 0; i < frames * 2; i++) peak = std::max(peak, std::fabs(out[i]));
    mixed += frames;
    if (stats && mixed >= 2 * audio::kRate) {
        mixed = 0;
        int n = 0, play = 0, pause = 0, sync = 0, d3 = 0, quiet = 0, streams = 0, sactive = 0;
        for (auto& [obj, v] : g_voices) {
            n++;
            if (v.stream) { streams++; sactive += !v.packets.empty(); }
            bool on = v.stream ? !v.packets.empty() : v.playing;
            if (!on) continue;
            play += !v.stream;
            pause += v.paused;
            sync += v.sync;
            float g[2][2];
            Levels(v, g);
            float m = std::max({g[0][0], g[0][1], g[1][0], g[1][1]});
            if (m < 0.01f) quiet++;
            // each sounding voice: what it is, its volume and how loud it really came out (#90)
            LOGI("dsound:   %s %08X %uch %u Hz tag %u%s vol %.3f gain %.3f, source peak %.2f, out peak %.3f%s, into %08X",
                 v.stream ? "stream" : "buffer", obj, v.channels, v.rate, v.tag, v.looping ? " loop" : "",
                 v.volume, m, v.stat_src, v.stat_out, v.paused ? " paused" : "", v.output);
            if (v.nbins || v.is3d || v.has_pos) {  // its mix bins and 3D state (#92)
                std::string bins;
                for (uint32_t k = 0; k < v.nbins; k++) bins += " " + std::to_string(v.bin[k]) + ":" + std::to_string(v.bin_mb[v.bin[k]]);
                LOGI("dsound:     bins%s; 3d %d mode %u pos %.1f %.1f %.1f dist %.1f-%.1f", bins.empty() ? " (front)" : bins.c_str(),
                     int(v.is3d), v.mode, v.p[0], v.p[1], v.p[2], v.min_dist, v.max_dist);
            }
            if (v.is3d && v.mode != 2) {
                d3++;
                float d[3] = {v.p[0], v.p[1], v.p[2]};
                for (int i = 0; i < 3 && v.mode != 1; i++) d[i] -= g_listener[i];
                if (d3 <= 4)
                    LOGI("dsound: 3d %08X mode %u dist %.1f min %.1f max %.1f curve %zu gain %.3f vol %.3f", obj,
                         v.mode, std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]), v.min_dist, v.max_dist,
                         v.curve.size(), m, v.volume);
            }
        }
        auto db = [](double e) { return e > 0 ? 10 * std::log10(e / (2.0 * audio::kRate)) : -999.0; };
        LOGI("dsound: dry %.1f dB, send %.1f dB, wet %.1f dB, %d voice-blocks sending (%d to %d mB)", db(dry_e),
             db(send_e), db(wet_e), senders, send_mb_min, send_mb_max);
        dry_e = send_e = wet_e = 0;
        senders = 0;
        send_mb_min = 0;
        send_mb_max = -10000;
        LOGI("dsound: %d voices, %d buffers playing (%d paused, %d held), streams %d/%d fed, %d 3d, %d near silent, "
             "peak %.2f, %d plays", n, play, pause, sync, sactive, streams, d3, quiet, peak, g_starts.exchange(0));
        peak = 0;
        for (auto& [obj, v] : g_voices) v.stat_src = v.stat_out = 0;
        std::string calls;
        for (auto& [k, c] : g_calls) calls += " " + k + "=" + std::to_string(c.first) + (c.second ? "/" + std::to_string(c.second) + "?" : "");
        g_calls.clear();
        LOGI("dsound: calls%s", calls.c_str());
    }
    // above 0.8 the mix is bent smoothly towards 1 instead of clipped: a busy scene of full scale voices
    // otherwise distorts
    auto bend = [](float* p, uint32_t n) {
        for (uint32_t i = 0; i < n; i++) {
            float x = std::fabs(p[i]);
            if (x > 0.8f) p[i] = std::copysign(0.8f + 0.2f * std::tanh((x - 0.8f) / 0.2f), p[i]);
        }
    };
    bend(out, frames * 2);
    if (ext) bend(ext, frames * 4);
}

// the sound device's block: stereo as mixed, or 5.1 (front pair, centre, sub, rear pair: audio::Channels())
void Render(float* dst, uint32_t frames) {
    if (audio::Channels() != 6) {
        RenderMix(dst, nullptr, frames);
        return;
    }
    static std::vector<float> front, ext;  // the mixer thread's only
    front.resize(size_t(frames) * 2);
    ext.resize(size_t(frames) * 4);
    RenderMix(front.data(), ext.data(), frames);
    for (uint32_t i = 0; i < frames; i++) {
        float* o = dst + size_t(i) * 6;
        o[0] = front[i * 2];
        o[1] = front[i * 2 + 1];
        for (int k = 0; k < 4; k++) o[2 + k] = ext[i * 4 + k];
    }
}

int64_t NowMs() {
    using namespace std::chrono;
    if (kernel::ls::g_on) return kernel::ls::Now() / 1000000;  // lockstep: virtual time
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

void Run(X86Context& ctx, const std::vector<Done>& done) {
    for (const Done& d : done) CallGuest(ctx, d.callback, {d.context, d.packet_context, d.status});
}

void Start() {
    if (g_started) return;
    g_started = true;
    if (kernel::ls::g_on) {
        // lockstep: the mix (packets completing, their events and callbacks) is done every 10 ms of virtual time by a
        // participant; the sound device only plays what was mixed, from a queue (a late device hears silence, and
        // nothing it does reaches the game)
        static std::mutex q_lock;
        static std::deque<float> q;
        // (stereo, the same on both PCs; on a 5.1 device it plays on the front pair)
        audio::StartOutput([](float* out, uint32_t frames) {
            const uint32_t ch = audio::Channels();
            std::lock_guard<std::mutex> l(q_lock);
            for (uint32_t i = 0; i < frames; i++)
                for (uint32_t c = 0; c < ch; c++) {
                    float x = 0.0f;
                    if (c < 2 && !q.empty()) {
                        x = q.front();
                        q.pop_front();
                    }
                    out[i * ch + c] = x;
                }
        });
        StartHostThread("audio mixer", [](X86Context&) {
            constexpr uint32_t kFrames = audio::kRate / 100;
            std::vector<float> b(kFrames * 2);
            int64_t next = kernel::ls::Now();
            for (;;) {
                next += 10000000;
                kernel::ls::Block([] { return false; }, next);
                RenderMix(b.data(), nullptr, kFrames);
                std::lock_guard<std::mutex> l(q_lock);
                q.insert(q.end(), b.begin(), b.end());
                while (q.size() > audio::kRate / 2 * 2) q.pop_front();  // at most half a second behind
            }
        });
    } else {
        audio::StartOutput(Render);
    }
    // for a title that never calls DirectSoundDoWork: its callbacks come from here instead
    StartHostThread("dsound", [](X86Context& ctx) {
        constexpr int64_t kPumpMs = 250;
        for (;;) {
            std::vector<Done> done;
            if (kernel::ls::InTurn()) kernel::ls::Block([] { return false; }, kernel::ls::Now() + 50000000);
            {
                std::unique_lock<std::recursive_mutex> lock(g_lock);
                if (!kernel::ls::InTurn()) g_done_cv.wait_for(lock, std::chrono::milliseconds(50));
                if (NowMs() - g_pumped < kPumpMs) continue;
                done.assign(g_done.begin(), g_done.end());
                g_done.clear();
            }
            Run(ctx, done);
        }
    });
}

// WAVEFORMATEX
void ReadFormat(Voice& v, uint32_t wfx) {
    if (!wfx) return;
    v.tag = R16(wfx);
    v.channels = std::max<uint16_t>(R16(wfx + 2), 1);
    v.rate = R32(wfx + 4);
    v.align = std::max<uint16_t>(R16(wfx + 12), 1);
    v.bits = R16(wfx + 14);
    if (v.tag != 1 && v.tag != 0x69) LOG_FIRST(8, "dsound: format tag %X not supported", v.tag);
}

// DSMIXBINS: the voice's bins and their volumes
void SetBins(Voice& v, uint32_t mixbins) {
    v.nbins = 0;  // none listed: front left and right
    if (!mixbins) return;
    uint32_t n = std::min<uint32_t>(R32(mixbins), 8), pairs = R32(mixbins + 4);
    for (uint32_t i = 0; i < n; i++) {
        v.bin[i] = R32(pairs + i * 8) & 31;
        v.bin_mb[v.bin[i]] = int32_t(R32(pairs + i * 8 + 4));
    }
    v.nbins = uint8_t(n);
}
// volumes only, the bins stay
void SetBinVolumes(Voice& v, uint32_t mixbins) {
    if (!mixbins) return;
    uint32_t n = std::min<uint32_t>(R32(mixbins), 32), pairs = R32(mixbins + 4);
    for (uint32_t i = 0; i < n; i++) v.bin_mb[R32(pairs + i * 8) & 31] = int32_t(R32(pairs + i * 8 + 4));
}
// 600 mB unless 3D or a mix in or effect in buffer
float DefaultHeadroom(uint32_t flags) { return flags & 0x382010 ? 1.0f : Db(-600); }

Voice* Find(uint32_t obj) {
    auto it = g_voices.find(obj);
    return it == g_voices.end() ? nullptr : &it->second;
}

uint32_t NewBuffer(uint32_t desc, uint32_t out) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    Start();
    uint32_t obj = mem::AllocSystem(0x40);
    std::memset(HostPtr(obj), 0, 0x40);
    Voice& v = g_voices[obj];
    v.obj = obj;
    uint32_t flags = R32(desc + 4), bytes = R32(desc + 8);  // DSBUFFERDESC: size, flags, bytes, format, mix bins
    ReadFormat(v, R32(desc + 12));
    SetBins(v, R32(desc + 16));
    v.is3d = flags & 0x10;  // DSBCAPS_CTRL3D
    v.headroom = DefaultHeadroom(flags);
    // DSBUFFERDESC's sixth word, dwInputMixBin: a buffer without data that plays an effect-send bin (a mix-in)
    uint32_t in = R32(desc) >= 0x18 && !bytes ? R32(desc + 20) : 0;
    if (dsound::g_mixin_buffers && in > kI3dl2Bin && in < 32) {
        v.input_bin = uint8_t(in);
        g_mixin[in] = obj;
        static const bool stats = std::getenv("DSOUND_STATS") != nullptr;
        if (stats) LOGI("dsound: mix-in buffer %08X plays bin %u", obj, in);
    }
    if (bytes) {
        v.data = v.owned = mem::AllocContiguous(bytes, 0, 0xFFFFFFFF, 4);
        v.bytes = v.play_len = v.loop_len = bytes;
    }
    W32(out, obj);
    return 0;
}

float F32(uint32_t v) {
    float f;
    std::memcpy(&f, &v, 4);
    return f;
}

}  // namespace

// device

// DSOUND objects are the host's; .XTLID names linked exports that would still run console code on them
static void AuditExports() {
    static const uint32_t handled[] = {
        SYM(DirectSoundCreate), SYM(IDirectSound_Release), SYM(DirectSoundUseFullHRTF), SYM(DirectSoundUseLightHRTF),
        SYM(IDirectSound_GetSpeakerConfig),
        SYM(IDirectSound_SetEffectData), SYM(IDirectSound_EnableHeadphones), SYM(IDirectSound_SetMixBinHeadroom),
        SYM(IDirectSound_CommitDeferredSettings), SYM(IDirectSound_SetDopplerFactor), SYM(IDirectSound_SetRolloffFactor),
        SYM(IDirectSound_SetDistanceFactor), SYM(IDirectSound_SetVelocity), SYM(IDirectSound_SetI3DL2Listener),
        SYM(IDirectSound_SetPosition), SYM(IDirectSound_SetOrientation), SYM(IDirectSound_SynchPlayback), SYM(DirectSoundDoWork),
        SYM(IDirectSound_DownloadEffectsImage), SYM(IDirectSound_GetEffectData), SYM(IDirectSound_CommitEffectData),
        SYM(IDirectSound_GetOutputLevels), SYM(IDirectSoundBuffer_SetPlayRegion), SYM(IDirectSoundBuffer_SetAllParameters),
        SYM(IDirectSoundBuffer_SetFormat), SYM(IDirectSoundBuffer_SetOutputBuffer), SYM(IDirectSoundBuffer_SetRolloffCurve),
        SYM(IDirectSoundBuffer_StopEx),
        SYM(XAudioDownloadEffectsImage), SYM(DirectSoundCreateBuffer), SYM(IDirectSound_CreateSoundBuffer),
        SYM(IDirectSoundBuffer_Release), SYM(IDirectSoundBuffer_Unlock), SYM(IDirectSoundBuffer_SetBufferData),
        SYM(IDirectSoundBuffer_Play), SYM(IDirectSoundBuffer_Stop), SYM(IDirectSoundBuffer_SetLoopRegion),
        SYM(IDirectSoundBuffer_GetStatus), SYM(IDirectSoundBuffer_GetCurrentPosition), SYM(IDirectSoundBuffer_SetCurrentPosition),
        SYM(IDirectSoundBuffer_Lock), SYM(IDirectSoundBuffer_SetVolume), SYM(IDirectSoundBuffer_SetFrequency),
        SYM(IDirectSoundBuffer_SetFilter), SYM(IDirectSoundBuffer_SetHeadroom), SYM(IDirectSoundBuffer_SetMixBinVolumes),
        SYM(IDirectSoundBuffer_SetMixBins), SYM(IDirectSoundBuffer_SetMaxDistance), SYM(IDirectSoundBuffer_SetMinDistance),
        SYM(IDirectSoundBuffer_SetPosition), SYM(IDirectSoundBuffer_SetVelocity), SYM(IDirectSoundBuffer_SetI3DL2Source),
        SYM(DirectSoundCreateStream), SYM(CDirectSoundStream_AddRef), SYM(CDirectSoundStream_SetFormat),
        SYM(CDirectSoundStream_Release), SYM(CDirectSoundStream_GetInfo), SYM(CDirectSoundStream_GetStatus),
        SYM(CDirectSoundStream_Process), SYM(CDirectSoundStream_Discontinuity), SYM(CDirectSoundStream_Flush),
        SYM(CDirectSoundStream_FlushEx), SYM(CDirectSoundStream_Pause), SYM(CDirectSoundStream_SetVolume),
        SYM(CDirectSoundStream_SetFrequency), SYM(CDirectSoundStream_SetFilter), SYM(CDirectSoundStream_SetHeadroom),
        SYM(CDirectSoundStream_SetMixBinVolumes), SYM(CDirectSoundStream_SetMixBins), SYM(CDirectSoundStream_SetMaxDistance),
        SYM(CDirectSoundStream_SetMinDistance), SYM(CDirectSoundStream_SetPosition), SYM(CDirectSoundStream_SetVelocity),
        SYM(CDirectSoundStream_SetI3DL2Source), SYM(IDirectSoundStream_SetEG)};
    std::string left;
    // the library's own section: the WMA decoder shares the export ids and touches no DSOUND object
    uint32_t lo = 0, hi = 0;
    for (auto& s : g_image->sections)
        if (SYM(DirectSoundCreate) - s.va < s.vsize) lo = s.va, hi = s.va + s.vsize;
    for (auto& s : g_image->sections)
        for (uint32_t o = 0; s.name == ".XTLID" && o + 8 <= std::min(s.vsize, s.rsize); o += 8) {
            uint32_t id = g_image->U32(s.raw + o), va = g_image->U32(s.raw + o + 4);
            auto done = [&](uint32_t f) { return std::find(std::begin(handled), std::end(handled), f) != std::end(handled); };
            // a jmp to a host version is covered by it
            if (id >> 16 != 0xB || va < lo || va >= hi || !dispatch::Find(va) || done(va) ||  // 0xB: DSOUND's library id
                (G<uint8_t>(va) == 0xE9 && done(va + 5 + R32(va + 1))))
                continue;
            char b[24];
            std::snprintf(b, sizeof b, " %05X at %08X", id, va);
            left += b;
        }
    if (!left.empty()) LOGW("dsound: exports running their original code:%s", left.c_str());
}

HLE_STDCALL(DirectSoundCreate, 3) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    Start();
    if (!g_ds) {
        AuditExports();
        g_ds = mem::AllocSystem(0x40);
        std::memset(HostPtr(g_ds), 0, 0x40);
    }
    W32(a[1], g_ds);
    return 0;
}
HLE_STDCALL(IDirectSound_Release, 1) { return 0; }
HLE_STDCALL(DirectSoundUseFullHRTF, 0) { return 0; }
HLE_STDCALL(DirectSoundUseLightHRTF, 0) { return 0; }
HLE_STDCALL(IDirectSound_GetSpeakerConfig, 2) {
    // DSSPEAKER_STEREO, or with 5.1 speakers ([audio] speakers) DSSPEAKER_SURROUND | DSSPEAKER_ENABLE_AC3, as the
    // dashboard's settings (XC_AUDIO_FLAGS) say
    W32(a[1], audio::Channels() == 6 ? 0x00010002u : 0u);
    return 0;
}
// (this, effect index, offset, data, size, flags): the game's own DSP effects' parameters. Not played (the port has no
// DSP); DSOUND_STATS logs each, the first 8 words of what is written (#92: Bag End's crickets go only to effect sends)
HLE_STDCALL(IDirectSound_SetEffectData, 6) {
    static const bool stats = std::getenv("DSOUND_STATS") != nullptr;
    static std::atomic<int> n{0};
    if (stats && n.fetch_add(1) < 400) {
        std::string w;
        for (uint32_t i = 0; a[3] && i < std::min<uint32_t>(a[4] / 4, 8); i++) {
            char b[16];
            std::snprintf(b, sizeof b, " %08X", R32(a[3] + i * 4));
            w += b;
        }
        LOGI("dsound: effect data: effect %u offset %u, %u bytes, flags %u:%s", a[1], a[2], a[4], a[5], w.c_str());
    }
    return 0;
}
HLE_STDCALL(IDirectSound_EnableHeadphones, 2) { return 0; }
HLE_STDCALL(IDirectSound_SetMixBinHeadroom, 3) { return 0; }
HLE_STDCALL(IDirectSound_CommitDeferredSettings, 1) { return 0; }
HLE_STDCALL(IDirectSound_SetDopplerFactor, 3) { return 0; }
HLE_STDCALL(IDirectSound_SetRolloffFactor, 3) { return 0; }
HLE_STDCALL(IDirectSound_SetDistanceFactor, 3) { return 0; }
HLE_STDCALL(IDirectSound_SetVelocity, 5) { return 0; }
// (this, DSI3DL2LISTENER, apply): the room the I3DL2 bin's reverb plays; null leaves it as it is
HLE_STDCALL(IDirectSound_SetI3DL2Listener, 3) {
    uint32_t q = a[1];
    if (!q) return 0;
    audio::I3dl2 p;
    p.room = int32_t(R32(q));
    p.room_hf = int32_t(R32(q + 4));
    p.room_rolloff = F32(R32(q + 8));
    p.decay_time = F32(R32(q + 0xC));
    p.decay_hf_ratio = F32(R32(q + 0x10));
    p.reflections = int32_t(R32(q + 0x14));
    p.reflections_delay = F32(R32(q + 0x18));
    p.reverb = int32_t(R32(q + 0x1C));
    p.reverb_delay = F32(R32(q + 0x20));
    p.diffusion = F32(R32(q + 0x24));
    p.density = F32(R32(q + 0x28));
    p.hf_reference = F32(R32(q + 0x2C));
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    const audio::I3dl2& o = g_reverb.Params();
    if (!g_reverb_set || std::memcmp(&o, &p, sizeof(p)))
        LOGR("dsound: room %d hf %d, decay %.2f s hf %.2f, reflections %d at %.3f s, reverb %d at %.3f s, diffusion "
             "%.0f density %.0f, %.0f Hz%s", p.room, p.room_hf, p.decay_time, p.decay_hf_ratio, p.reflections,
             p.reflections_delay, p.reverb, p.reverb_delay, p.diffusion, p.density, p.hf_reference,
             ReverbOn() ? "" : " (reverb off: DSOUND_REVERB=0)");
    g_reverb.Set(p);
    g_reverb_set = true;
    return 0;
}
HLE_STDCALL(IDirectSound_SetPosition, 5) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    for (int i = 0; i < 3; i++) g_listener[i] = F32(a[1 + i]);
    return 0;
}
// (this, DS3DLISTENER*, apply): the listener all at once: size, position, velocity, front, top (3 floats each), then
// the distance, rolloff and doppler factors (The Fellowship of the Ring, XDK 4831, sets it only this way)
HLE_STDCALL(IDirectSound_SetAllParameters, 3) {
    uint32_t q = a[1];
    if (!q) return 0;
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    auto f = [&](uint32_t off) { return F32(R32(q + off)); };
    for (int i = 0; i < 3; i++) {
        g_listener[i] = f(4 + uint32_t(i) * 4);
        g_front[i] = f(28 + uint32_t(i) * 4);
        g_top[i] = f(40 + uint32_t(i) * 4);
    }
    return 0;
}
HLE_STDCALL(IDirectSound_SetOrientation, 8) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    for (int i = 0; i < 3; i++) {
        g_front[i] = F32(a[1 + i]);
        g_top[i] = F32(a[4 + i]);
    }
    return 0;
}
HLE_STDCALL(DirectSoundDoWork, 0) {
    g_pumped = NowMs();
    std::vector<Done> done;
    {
        std::lock_guard<std::recursive_mutex> lock(g_lock);
        done.assign(g_done.begin(), g_done.end());
        g_done.clear();
    }
    Run(ctx, done);
    return 0;
}
// starts together every voice played or unpaused with the synch playback flag
HLE_STDCALL(IDirectSound_SynchPlayback, 1) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    for (auto& [obj, v] : g_voices) v.sync = false;
    return 0;
}

// Effects run on the console's DSP and are not reproduced.
// the descriptor keeps the image's effect list so the title finds its indices, every segment points at zeroed memory
static uint32_t EffectsDesc(const std::vector<uint8_t>& img, const char* name) {
    XDK_REQUIRE("dsound", XDK_KEY(EffectsImage_Skip0), XDK_KEY(EffectsImage_Skip1), XDK_KEY(EffectsImage_Desc));
    auto u32 = [&](size_t o) { uint32_t v = 0; if (o + 4 <= img.size()) std::memcpy(&v, &img[o], 4); return v; };
    size_t t = XDK_EffectsImage_Desc + size_t(u32(XDK_EffectsImage_Skip0) + u32(XDK_EffectsImage_Skip1)) * 4;
    uint32_t count = std::min<uint32_t>(u32(t), 64);
    LOGI("dsound: effects image %s, %u effects", name, count);
    uint32_t desc = mem::AllocSystem(8 + std::max(count, 1u) * 32);
    W32(desc, count);
    W32(desc + 4, u32(t + 4));
    for (uint32_t i = 0; i < count; i++) {
        size_t m = t + 8 + i * 32;
        uint32_t d = desc + 8 + i * 32;
        for (int k = 0; k < 4; k++) {
            uint32_t size = u32(m + k * 8 + 4);
            uint32_t seg = mem::AllocSystem(std::max(size, 0x40u));
            std::memset(HostPtr(seg), 0, std::max(size, 0x40u));
            W32(d + k * 8, seg);
            W32(d + k * 8 + 4, size);
        }
    }
    return desc;
}

HLE_STDCALL(XAudioDownloadEffectsImage, 4) {
    std::string name = ReadCString(a[0]);
    std::vector<uint8_t> img;
    if (a[2] & 1) {
        for (auto& sec : g_image->sections)
            if (sec.name == name) img.assign(static_cast<uint8_t*>(HostPtr(sec.va)), static_cast<uint8_t*>(HostPtr(sec.va)) + sec.vsize);
    } else {
        ReadGameFile(name, img);
    }
    uint32_t desc = EffectsDesc(img, name.c_str());
    if (a[3]) W32(a[3], desc);
    return 0;
}

// (this, image, size, location, descriptor out): the title loaded the image itself
HLE_STDCALL(IDirectSound_DownloadEffectsImage, 5) {
    std::vector<uint8_t> img(static_cast<uint8_t*>(HostPtr(a[1])), static_cast<uint8_t*>(HostPtr(a[1])) + a[2]);
    uint32_t desc = EffectsDesc(img, "from memory");
    if (a[4]) W32(a[4], desc);
    return 0;
}
// (this, effect, offset, data, size): SetEffectData keeps nothing, so effect memory reads as zero
HLE_STDCALL(IDirectSound_GetEffectData, 5) {
    if (a[3]) std::memset(HostPtr(a[3]), 0, a[4]);
    return 0;
}
HLE_STDCALL(IDirectSound_CommitEffectData, 1) { return 0; }
// (this, DSOUTPUTLEVELS out, reset peaks): the mix's meters, 16 dwords - analog left / right peak, then RMS; digital
// front left, centre, front right, back left, back right, LFE peaks, then the same six RMS. Full scale is 0x7FFFFF
// (the chip's 24-bit samples). They were always 0 before 1.8.4: Fellowship's lips, moved by them, never did (#79).
// The port mixes in stereo: the centre is the two sides' mean, the back the sides again, the LFE nothing.
// Fellowship reads them once a frame, as the console did at 30 frames a second. Above 30 (fps = "60") fresh levels every
// frame made the lips move twice as fast (#91), so new levels come on a fixed 30-a-second grid (8 ms early allowed for
// frame jitter, so a 30 fps game gets new levels every read); a read between grid points gets the last ones again and
// resets nothing. The grid restarts after a stall (a pause, a load) rather than catching up.
HLE_STDCALL(IDirectSound_GetOutputLevels, 3) {
    if (!a[1]) return 0;
    auto lv = [](float x) { return uint32_t(std::clamp(x, 0.0f, 1.0f) * 8388607.0f); };
    static std::mutex lock;
    static std::chrono::steady_clock::time_point next{};
    static float held_pk[2] = {0, 0}, held_rms[2] = {0, 0};
    float pk[2], rms[2];
    {
        std::lock_guard<std::mutex> g(lock);
        const auto now = std::chrono::steady_clock::now();
        static uint32_t reads = 0, fresh = 0;
        static std::chrono::steady_clock::time_point counted = now;
        constexpr auto kPeriod = std::chrono::microseconds(33333);
        reads++;
        if (now >= next - std::chrono::milliseconds(8)) {
            next = (now - next > kPeriod) ? now + kPeriod : next + kPeriod;
            fresh++;
            for (int c = 0; c < 2; c++) {
                held_pk[c] = a[2] ? g_meter_peak[c].exchange(0.0f) : g_meter_peak[c].load();
                held_rms[c] = g_meter_rms[c].load();
            }
        }
        if (now - counted >= std::chrono::seconds(5)) {  // XBE_LOG_ALL: how often the levels were new (#91)
            LOGI("dsound: output levels read %u times in %.1f s, %u of them new", reads,
                 std::chrono::duration<double>(now - counted).count(), fresh);
            reads = fresh = 0;
            counted = now;
        }
        for (int c = 0; c < 2; c++) pk[c] = held_pk[c], rms[c] = held_rms[c];
    }
    const uint32_t v[16] = {lv(pk[0]),  lv(pk[1]),  lv(rms[0]), lv(rms[1]),
                            lv(pk[0]),  lv(0.5f * (pk[0] + pk[1])),   lv(pk[1]),  lv(pk[0]), lv(pk[1]), 0,
                            lv(rms[0]), lv(0.5f * (rms[0] + rms[1])), lv(rms[1]), lv(rms[0]), lv(rms[1]), 0};
    for (int i = 0; i < 16; i++) W32(a[1] + 4 * i, v[i]);
    LOG_FIRST(1, "dsound: output levels read (peak %.2f / %.2f)", pk[0], pk[1]);
    return 0;
}

// buffers

HLE_STDCALL(DirectSoundCreateBuffer, 2) { return NewBuffer(a[0], a[1]); }
HLE_STDCALL(IDirectSound_CreateSoundBuffer, 4) { return NewBuffer(a[1], a[2]); }

#define BUFFER(name, nargs)                                 \
    static uint32_t buf_##name(Voice& v, const Args& a);    \
    HLE_STDCALL(IDirectSoundBuffer_##name, nargs) {         \
        std::lock_guard<std::recursive_mutex> lock(g_lock); \
        Voice* v = Find(a[0]);                              \
        CountCall(#name, v != nullptr);                     \
        return v ? buf_##name(*v, a) : 0x80004005u;         \
    }                                                       \
    static uint32_t buf_##name([[maybe_unused]] Voice& v, [[maybe_unused]] const Args& a)

// (this): the buffer is the host's, so its count is too (The Fellowship of the Ring, XDK 4831, calls it)
BUFFER(AddRef, 1) { return uint32_t(++v.refs); }
BUFFER(Release, 1) {
    if (--v.refs > 0) return uint32_t(v.refs);
    if (v.owned) mem::FreeContiguous(v.owned);
    uint32_t obj = v.obj;
    uint8_t in = v.input_bin;
    g_voices.erase(obj);
    // a released mix-in: its bin goes to another mix-in still reading it, if there is one
    if (in && g_mixin[in] == obj) {
        g_mixin[in] = 0;
        for (auto& [o, w] : g_voices) if (w.input_bin == in) g_mixin[in] = o;
    }
    for (auto& [o, w] : g_voices) if (w.output == obj) w.output = 0;  // the address may be reused
    mem::FreeSystem(obj);
    return 0;
}
BUFFER(Unlock, 5) { return 0; }
BUFFER(SetBufferData, 3) {
    if (a[1] == v.data && a[2] == v.bytes) return 0;
    // the library frees its own memory, and makes it again for a size with no data
    if (v.owned && v.owned != a[1]) {
        mem::FreeContiguous(v.owned);
        v.owned = 0;
    }
    v.data = a[1];
    if (!a[1] && a[2]) v.data = v.owned = mem::AllocContiguous(a[2], 0, 0xFFFFFFFF, 4);
    v.bytes = v.play_len = v.loop_len = a[2];
    v.play_start = v.loop_start = 0;
    v.pos = 0;
    v.block = -1;
    return 0;
}
BUFFER(Play, 4) {
    g_starts++;
    v.playing = true;
    v.paused = false;
    v.looping = a[3] & 1;
    if (a[3] & 2) v.pos = 0;
    v.sync = a[3] & 4;
    return 0;
}
BUFFER(Stop, 1) {
    v.playing = false;
    v.paused = false;
    return 0;
}
// (this, time low, time high, flags): stops now, the release envelope is not reproduced
BUFFER(StopEx, 4) {
    v.playing = false;
    v.paused = false;
    return 0;
}
// (this, start, length) in bytes, 0 length plays to the end. The loop becomes the whole region.
BUFFER(SetPlayRegion, 3) {
    if (a[1] > v.bytes || a[2] > v.bytes - a[1]) return 0x88780032u;  // DSERR_INVALIDCALL
    v.play_start = a[1];
    v.play_len = v.loop_len = a[2] ? a[2] : v.bytes - a[1];
    v.loop_start = 0;
    v.pos = 0;
    v.block = -1;
    return 0;
}
BUFFER(SetLoopRegion, 3) {
    if (a[1] > v.play_len || a[2] > v.play_len - a[1]) return 0x88780032u;
    v.loop_start = a[1];
    v.loop_len = a[2] ? a[2] : v.play_len - a[1];
    return 0;
}
BUFFER(GetStatus, 2) {
    W32(a[1], (v.playing ? 1u : 0u) | (v.playing && v.looping ? 4u : 0u));  // DSBSTATUS_PLAYING, DSBSTATUS_LOOPING
    return 0;
}
BUFFER(GetCurrentPosition, 3) {
    uint32_t p = BytesOf(v, uint32_t(v.pos));
    if (a[1]) W32(a[1], p);
    if (a[2]) W32(a[2], v.play_len ? (p + BytesOf(v, 64 * 4)) % v.play_len : 0);
    return 0;
}
BUFFER(SetCurrentPosition, 2) {
    v.pos = FramesOf(v, a[1]);
    return 0;
}
BUFFER(Lock, 8) {
    uint32_t off = a[1], n = a[2];
    if (a[7] & 1) n = v.bytes;  // DSBLOCK_ENTIREBUFFER
    if (!v.bytes) return 0x80004005u;  // E_FAIL
    off %= v.bytes;
    uint32_t first = std::min(n, v.bytes - off);
    W32(a[3], v.data + off);
    W32(a[4], first);
    if (a[5]) W32(a[5], n > first ? v.data : 0);
    if (a[6]) W32(a[6], n > first ? n - first : 0);
    return 0;
}
BUFFER(SetVolume, 2) {
    static const bool stats = std::getenv("DSOUND_STATS") != nullptr;  // each change of a buffer that others play into
    if (stats && Db(int32_t(a[1])) != v.volume) {
        bool target = false;
        for (auto& [o, w] : g_voices) if (w.output == v.obj) { target = true; break; }
        if (target) LOGI("dsound: output buffer %08X volume %d mB", v.obj, int32_t(a[1]));
        if (v.input_bin) LOGI("dsound: mix-in buffer %08X (bin %u) volume %d mB", v.obj, v.input_bin, int32_t(a[1]));
    }
    v.volume = Db(int32_t(a[1]));
    return 0;
}
BUFFER(SetFrequency, 2) {
    v.freq = a[1];
    return 0;
}
BUFFER(SetFilter, 2) { return 0; }
BUFFER(SetHeadroom, 2) {
    v.headroom = Db(-int32_t(a[1]));
    return 0;
}
BUFFER(SetMixBinVolumes, 2) {
    SetBinVolumes(v, a[1]);
    return 0;
}
BUFFER(SetMixBins, 2) {
    SetBins(v, a[1]);
    return 0;
}
BUFFER(SetMaxDistance, 3) {
    v.max_dist = F32(a[1]);
    return 0;
}
BUFFER(SetMinDistance, 3) {
    v.min_dist = F32(a[1]);
    return 0;
}
BUFFER(SetPosition, 5) {
    for (int i = 0; i < 3; i++) v.p[i] = F32(a[1 + i]);
    return 0;
}
BUFFER(SetVelocity, 5) { return 0; }
BUFFER(SetI3DL2Source, 3) { return 0; }
// (this, DS3DBUFFER, apply): position at +4, distances at +0x34 and +0x38, mode at +0x3C
BUFFER(SetAllParameters, 3) {
    for (int i = 0; i < 3; i++) v.p[i] = F32(R32(a[1] + 4 + i * 4));
    v.min_dist = F32(R32(a[1] + 0x34));
    v.max_dist = F32(R32(a[1] + 0x38));
    v.mode = R32(a[1] + 0x3C);
    v.has_pos = true;
    return 0;
}
// (this, points, count, apply)
BUFFER(SetRolloffCurve, 4) {
    v.curve.clear();
    for (uint32_t i = 0; a[1] && i < std::min<uint32_t>(a[2], 64); i++) v.curve.push_back(F32(R32(a[1] + i * 4)));
    return 0;
}
BUFFER(SetOutputBuffer, 2) {  // heard through that buffer with dsound::g_output_buffers, else its own mix bins
    static const bool stats = std::getenv("DSOUND_STATS") != nullptr;
    if (stats && v.output != a[1]) {
        Voice* d = Find(a[1]);
        LOGI("dsound: %08X plays into %08X (%s, vol %.3f headroom %.3f, %u bins)", v.obj, a[1], d ? (d->stream ? "stream" : "buffer") : "unknown",
             d ? d->volume : 0.0f, d ? d->headroom : 0.0f, d ? d->nbins : 0u);
    }
    v.output = a[1];
    return 0;
}
BUFFER(SetFormat, 2) {
    ReadFormat(v, a[1]);
    v.freq = 0;
    v.block = -1;
    return 0;
}

// streams, the object carries the XDK's own vtable

// (desc, stream out): shared by DirectSoundCreateStream and IDirectSound_CreateSoundStream; 4928 titles may
// link only the method
static uint32_t NewStream(uint32_t desc, uint32_t out) {
    XDK_REQUIRE("dsound", XDK_KEY(CDirectSoundStream_Vtable), XDK_KEY(CDirectSoundStream_Vtable2),
                XDK_DATA(DSound_StreamVtable), XDK_DATA(DSound_StreamVtable2));
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    Start();
    uint32_t obj = mem::AllocSystem(0x80);
    std::memset(HostPtr(obj), 0, 0x80);
    W32(obj + XDK_CDirectSoundStream_Vtable, kStreamVtable);
    W32(obj + XDK_CDirectSoundStream_Vtable2, kStreamVtable2);
    Voice& v = g_voices[obj];
    v.obj = obj;
    v.stream = true;
    uint32_t flags = R32(desc);
    v.max_packets = std::max<uint32_t>(R32(desc + 4), 1);
    ReadFormat(v, R32(desc + 8));
    v.callback = R32(desc + 12);
    v.context = R32(desc + 16);
    SetBins(v, R32(desc + 20));
    v.is3d = flags & 0x10;  // DSBCAPS_CTRL3D
    v.headroom = DefaultHeadroom(flags);
    W32(out, obj);
    return 0;
}
HLE_STDCALL(DirectSoundCreateStream, 2) { return NewStream(a[0], a[1]); }

#define STREAM(name, nargs)                                     \
    static uint32_t str_##name(Voice& v, const Args& a);        \
    HLE_STDCALL(CDirectSoundStream_##name, nargs) {             \
        uint32_t r;                                             \
        std::vector<Done> flushed;                              \
        {                                                       \
            std::lock_guard<std::recursive_mutex> lock(g_lock); \
            Voice* v = Find(a[0]);                              \
            r = v ? str_##name(*v, a) : 0x80004005u;            \
            flushed.swap(t_flushed);                            \
        }                                                       \
        Run(ctx, flushed);                                      \
        return r;                                               \
    }                                                           \
    static uint32_t str_##name([[maybe_unused]] Voice& v, [[maybe_unused]] const Args& a)

// the stream's callbacks still queued and those of its flushed packets, in order, go to the calling thread
static void FlushStream(Voice& v) {
    for (auto& pk : v.packets) Complete(v, pk, kFlushed);
    v.packets.clear();
    v.pos = 0;
    for (auto it = g_done.begin(); it != g_done.end();) {
        if (it->voice != v.obj) {
            ++it;
            continue;
        }
        t_flushed.push_back(*it);
        it = g_done.erase(it);
    }
    Deactivate(v);
}

STREAM(AddRef, 1) { return uint32_t(++v.refs); }
STREAM(SetFormat, 2) {
    FlushStream(v);
    ReadFormat(v, a[1]);
    v.freq = 0;  // the XDK sets the pitch back to the new format's own rate
    v.block = -1;
    return 0;
}
STREAM(Release, 1) {
    if (--v.refs > 0) return uint32_t(v.refs);
    FlushStream(v);
    uint32_t obj = v.obj;
    g_voices.erase(obj);
    for (auto& [o, w] : g_voices) if (w.output == obj) w.output = 0;  // the address may be reused
    mem::FreeSystem(obj);
    return 0;
}
STREAM(GetInfo, 2) {
    uint32_t info = a[1];
    W32(info, 0x3);  // fixed sample size, fixed packet alignment
    W32(info + 4, v.tag == 0x69 ? 36u * v.channels : v.align);
    W32(info + 8, 0);
    W32(info + 12, 0);
    return 0;
}
STREAM(GetStatus, 2) {
    W32(a[1], v.packets.size() < v.max_packets ? 1u : 0u);  // XMEDIASTATUS_ACCEPT_INPUT
    return 0;
}
STREAM(Process, 3) {
    uint32_t in = a[1];
    if (!in) return 0;
    Packet pk{R32(in), R32(in + 4), R32(in + 8), R32(in + 12), R32(in + 16)};
    if (pk.completed_ptr) W32(pk.completed_ptr, 0);
    if (pk.status_ptr) W32(pk.status_ptr, kPacketPending);
    v.packets.push_back(pk);
    v.active = true;
    v.ending = false;
    return 0;
}
STREAM(Discontinuity, 1) {
    if (!v.packets.empty()) v.ending = true;
    else if (v.active) FlushStream(v);
    return 0;
}
STREAM(Flush, 1) {
    FlushStream(v);
    return 0;
}
STREAM(FlushEx, 4) {
    if (a[3] && !v.active) return 0;
    FlushStream(v);
    return 0;
}
STREAM(Pause, 2) {
    v.paused = a[1] == 1;
    v.sync = a[1] == 2;
    return 0;
}
STREAM(SetVolume, 2) {
    static const bool stats = std::getenv("DSOUND_STATS") != nullptr;  // each change of a stereo stream's volume (#90)
    if (stats && v.channels == 2 && Db(int32_t(a[1])) != v.volume)
        LOGI("dsound: stream %08X volume %d mB", v.obj, int32_t(a[1]));
    v.volume = Db(int32_t(a[1]));
    return 0;
}
STREAM(SetFrequency, 2) {
    v.freq = a[1];
    return 0;
}
STREAM(SetFilter, 2) { return 0; }
// the library's own writes voice registers a host stream does not have; envelopes are not played
HLE_STDCALL(IDirectSoundStream_SetEG, 2) { return 0; }
STREAM(SetHeadroom, 2) {
    v.headroom = Db(-int32_t(a[1]));
    return 0;
}
STREAM(SetMixBinVolumes, 2) {
    SetBinVolumes(v, a[1]);
    return 0;
}
STREAM(SetMixBins, 2) {
    SetBins(v, a[1]);
    return 0;
}
STREAM(SetMaxDistance, 3) {
    v.max_dist = F32(a[1]);
    return 0;
}
STREAM(SetMinDistance, 3) {
    v.min_dist = F32(a[1]);
    return 0;
}
STREAM(SetPosition, 5) {
    for (int i = 0; i < 3; i++) v.p[i] = F32(a[1 + i]);
    return 0;
}
STREAM(SetVelocity, 5) { return 0; }
STREAM(SetI3DL2Source, 3) { return 0; }

// ---- XDK 4928 additions (The Two Towers). Arg counts from the 4928 code's ret imm16. ----
// lPitch is in 1/4096 octave relative to 48 kHz (XAudioCalculatePitch's inverse)
static uint32_t PitchToHz(uint32_t pitch) {
    return uint32_t(std::lround(48000.0 * x86_exp2(double(int32_t(pitch)) / 4096.0)));
}
// (this, time low, time high, flags): plays now, the start time is not reproduced
BUFFER(PlayEx, 4) {
    g_starts++;
    v.playing = true;
    v.paused = false;
    v.looping = a[3] & 1;
    if (a[3] & 2) v.pos = 0;
    v.sync = a[3] & 4;
    return 0;
}
// (this, time low, time high, DSBPAUSE_*): 0 resumes, 1 pauses, 2 holds for SynchPlayback. Pausing keeps the
// buffer playing (GetStatus still reports it, the position and loop are kept), and resuming a buffer that is not
// playing does not start it: The Two Towers pauses and resumes all 48 of its voices around movies and cutscenes,
// idle ones included.
BUFFER(PauseEx, 4) {
    v.paused = a[3] == 1;
    v.sync = a[3] == 2 && v.playing;
    return 0;
}
BUFFER(SetPitch, 2) {
    v.freq = PitchToHz(a[1]);
    return 0;
}
// modulation and 3D settings the software mixer does not reproduce yet; accepted so no console code runs
BUFFER(SetLFO, 2) { return 0; }
BUFFER(SetEG, 2) { return 0; }
BUFFER(SetConeAngles, 4) { return 0; }
BUFFER(SetConeOrientation, 5) { return 0; }
BUFFER(SetConeOutsideVolume, 3) { return 0; }
// (this, DS3DMODE, apply): 0 normal, 1 head relative, 2 3D disabled; the mixer reads it (XACT turns 3D off this way)
BUFFER(SetMode, 3) {
    v.mode = a[1];
    return 0;
}
BUFFER(SetDistanceFactor, 3) { return 0; }
BUFFER(SetDopplerFactor, 3) { return 0; }
BUFFER(SetRolloffFactor, 3) { return 0; }
STREAM(SetPitch, 2) {
    v.freq = PitchToHz(a[1]);
    return 0;
}
STREAM(SetLFO, 2) { return 0; }
STREAM(SetEG, 2) { return 0; }
STREAM(SetOutputBuffer, 2) { return 0; }
// (this, desc, stream out, outer unknown): the device method form of DirectSoundCreateStream
HLE_STDCALL(IDirectSound_CreateSoundStream, 4) { return NewStream(a[1], a[2]); }

// \ (app Snapshot): every sound playing now, as the mixer hears it (#92, #90, #30): its kind, rate and format, its
// own volume and level on the left and right after 3D, where it is and how far it carries, its mix bins and where
// it plays into; and the listener and the mix's levels
namespace dsound {
void LogSnapshot() {
    std::lock_guard<std::recursive_mutex> l(g_lock);
    LOGR("  sound playing now:");
    int total = 0, on = 0;
    for (auto& [obj, v] : g_voices) {
        total++;
        bool playing = v.stream ? !v.packets.empty() : v.playing;
        if (!playing) continue;
        on++;
        float g[2][2];
        Levels(v, g);
        char bins[96] = "";
        size_t n = 0;
        for (uint32_t k = 0; k < v.nbins && k < 8 && n + 12 < sizeof(bins); k++)
            n += size_t(std::snprintf(bins + n, sizeof(bins) - n, "%s%u:%d", k ? " " : "", v.bin[k], v.bin_mb[v.bin[k] & 31]));
        LOGR("    %s %08X: %u Hz %u ch %u-bit (tag %u)%s%s%s; volume %.3f (headroom %.3f), heard L %.3f/%.3f R %.3f/%.3f; "
             "bins [%s]%s%s",
             v.stream ? "stream" : "buffer", obj, v.freq ? v.freq : v.rate, v.channels, v.bits, v.tag,
             v.looping ? ", looping" : "", v.paused ? ", paused" : "", v.sync ? ", held for SynchPlayback" : "",
             double(v.volume), double(v.headroom), double(g[0][0]), double(g[0][1]), double(g[1][0]), double(g[1][1]),
             bins, v.output ? (", into buffer " + std::to_string(v.output)).c_str() : "",
             v.input_bin ? (", a mix-in of bin " + std::to_string(v.input_bin)).c_str() : "");
        if (v.is3d)
            LOGR("      3D%s at (%.1f, %.1f, %.1f), distance %.1f to %.1f%s", v.mode == 1 ? " head relative" : v.mode == 2 ? " off" : "",
                 double(v.p[0]), double(v.p[1]), double(v.p[2]), double(v.min_dist), double(v.max_dist),
                 v.has_pos ? "" : " (never given a place)");
    }
    LOGR("  sound: %d of %d voices playing; listener at (%.1f, %.1f, %.1f) facing (%.2f, %.2f, %.2f); mix peak L %.3f R %.3f, "
         "level L %.3f R %.3f%s",
         on, total, double(g_listener[0]), double(g_listener[1]), double(g_listener[2]), double(g_front[0]),
         double(g_front[1]), double(g_front[2]), double(g_meter_peak[0].load()), double(g_meter_peak[1].load()),
         double(g_meter_rms[0].load()), double(g_meter_rms[1].load()), g_reverb_set ? "; room reverb on" : "");
}
}  // namespace dsound

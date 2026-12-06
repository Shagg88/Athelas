// The Third Age #127 (Dec 2026): Morgul Dispel draws one battle figure as black spikes, the same shape every time.
//
// The battle figures (and other skinned models) are posed by the CPU into one shared vertex pool, the object at
// [0x27EB68] (0x30A928): [+0] and [+4] two range lists (positions/normals and texture coordinates), [+0x18 + 16 k],
// [+0x38 + 16 k], [+0x58 + 16 k] the streams of frame slot k. A list is {entries, count}; an entry 12 bytes: first,
// last, state (0 free, 1 in use, 2 split off). 0x1F210 makes a model's record and asks 0xE7C50 for a range in each
// list (eax at 0x1F312 and 0x1F31E). 0xE7C50 returns -1 when no free range is big enough, and the game doesn't check:
// 0xC1660 then writes the model's vertices from index -1 on (just before the streams) and its draws read from there,
// over another model's vertices. A model drawn as spikes is what that looks like. On the console the same pool served
// a 4:3 picture; widescreen shows (and keeps posed) more of the battlefield, and a spell's effects take more.
//
// The pool is made once, at 0xD9490: an index buffer of 0x4CCC bytes (9830 indices, from the general heap at 0xD9502
// or the scene heap at 0xD94E1), six vertex streams (two frame slots each of 0x12000 bytes of positions, 0x6000 and
// 0xC000 for the other two streams: 6144 vertices) from the contiguous allocator 0xD8410, then the two range lists
// (0x177820: 100 ranges over 6144 vertices, 100 over 9830 indices). Nothing else uses those sizes.
//
// TA_PoolSize: all of it kPoolScale times larger (about 1 MB more of the console's 64), so the field a widescreen
// picture keeps and a spell's effects fit. Only when the index buffer comes from the general heap (the scene heap is
// small, #85): otherwise the game's own sizes are kept. And each failure is still logged with the pool's state.
#include <atomic>
#include <cstdint>

#include "core/log.h"
#include "cpu/x86_context.h"
#include "kernel/kernel.h"

namespace {
constexpr uint32_t kPoolScale = 3;
// one more pool's worth after the ranges the lists hand out: a request the lists can't meet gets a range there
// ("the spill"), so its vertices and indices stay inside the buffers instead of being written from index -1 over
// whatever lies before them (the Mumak snapshot: fog and lighting gone for the rest of the battle after a spike frame)
constexpr uint32_t kBufferScale = kPoolScale + 1;
constexpr uint32_t kVertices = 0x1800, kIndices = 0x2666;
bool g_big = false;  // the index buffer was made larger, so the rest is too

void Report(const char* which, uint32_t list, uint32_t want) {
    static std::atomic<uint32_t> n{0};
    uint32_t k = n.fetch_add(1);
    if (k >= 20 && (k & (k - 1))) return;
    uint32_t entries = ::kernel::R32(list), count = ::kernel::R32(list + 4);
    uint32_t free_n = 0, free_total = 0, largest = 0, used = 0;
    for (uint32_t i = 0; i < count && i < 100000 && entries; i++) {
        uint32_t e = entries + i * 12, first = ::kernel::R32(e), last = ::kernel::R32(e + 4);
        uint8_t state = uint8_t(::kernel::R32(e + 8));
        uint32_t len = last - first;
        if (state == 0) {
            free_n++;
            free_total += len;
            if (len > largest) largest = len;
        } else if (state == 1) {
            used += len;
        }
    }
    LOGR("ta: the figure vertex pool's %s list is full: %u vertices asked, %u ranges (%u free, %u vertices free, largest "
         "%u, %u in use); %s (#127, %u times)",
         which, want, count, free_n, free_total, largest, used,
         g_big ? "it is given the spare range" : "the model will draw over another's", k + 1);
}
}  // namespace

// [[hook]] 0x1F312: eax the range 0xE7C50 gave from list [[0x27EB68]+0], ebx the vertices asked
void TA_PoolRangeA(X86Context& ctx, uint8_t*) {
    if (ctx.eax != 0xFFFFFFFFu) return;
    Report("first", ::kernel::R32(::kernel::R32(0x27EB68)), ctx.ebx);
    if (g_big && ctx.ebx <= kVertices) ctx.eax = kVertices * kPoolScale;  // the spill (0xE7B60 frees it as a no-op)
}
// [[hook]] 0x1F31E: the same from list [[0x27EB68]+4]
void TA_PoolRangeB(X86Context& ctx, uint8_t*) {
    if (ctx.eax != 0xFFFFFFFFu) return;
    Report("second", ::kernel::R32(::kernel::R32(0x27EB68) + 4), ctx.ebx);
    if (g_big && ctx.ebx <= kIndices) ctx.eax = kIndices * kPoolScale;
}

// [[hook]] 0xD9502: the pool's index buffer from the general heap, eax its size (0x4CCC of indices after a 0x18 header)
void TA_PoolIndexSize(X86Context& ctx, uint8_t*) {
    if (ctx.eax != 0x4CE4) return;
    ctx.eax = 0x18 + 0x4CCC * kBufferScale;
    g_big = true;
    LOGR("ta: the figure vertex pool made %ux the console's size (#127)", kPoolScale);
}
// [[hook]] 0xD9558, 0xD95AB, 0xD9600, 0xD9653, 0xD96A8, 0xD96FB: a stream's size at [esp] for 0xD8410
void TA_PoolStreamSize(X86Context& ctx, uint8_t*) {
    if (!g_big) return;
    uint32_t n = ::kernel::R32(ctx.esp);
    if (n == 0x12000 || n == 0x6000 || n == 0xC000) ::kernel::W32(ctx.esp, n * kBufferScale);
}
// [[hook]] 0xD9731, 0xD9745: a range list, [esp] its ranges (100), [esp+4] the vertices or indices it covers
void TA_PoolListSize(X86Context& ctx, uint8_t*) {
    if (!g_big) return;
    uint32_t ranges = ::kernel::R32(ctx.esp), span = ::kernel::R32(ctx.esp + 4);
    if (ranges != 0x64 || (span != 0x1800 && span != 0x2666)) return;
    ::kernel::W32(ctx.esp, ranges * kPoolScale);
    ::kernel::W32(ctx.esp + 4, span * kPoolScale);
}

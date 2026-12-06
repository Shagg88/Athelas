// The guest gate (gate.h)
#include "kernel/gate.h"

#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <mutex>

#include "core/log.h"
#include "kernel/kernel.h"
#include "kernel/lockstep.h"

namespace kernel::gate {

bool g_on = false;
std::atomic<int> g_top_waiting{-1000};

namespace {

constexpr int kNone = -1000;
constexpr int kInterrupt = 100;  // DPCs, timers, callbacks on host threads: above every guest priority
constexpr int kMinPrio = -64, kMaxPrio = 128;
constexpr auto kWait = std::chrono::milliseconds(10);  // gate.h kWaitMs

std::mutex g_m;
std::condition_variable g_cv;
bool g_held = false;
uint32_t g_holder = 0;           // guest thread id, 0: a host thread (for the log)
int g_waiting[kMaxPrio - kMinPrio + 1] = {};
std::atomic<uint64_t> g_went_on{0};

int Top() {
    for (int p = kMaxPrio; p >= kMinPrio; p--)
        if (g_waiting[p - kMinPrio]) return p;
    return kNone;
}

int MyPrio() {
    Thread* t = Current();
    if (t_interrupt || !t) return kInterrupt;
    int p = t->priority;
    return p < kMinPrio ? kMinPrio : p > kMaxPrio ? kMaxPrio : p;
}

uint32_t MyId() {
    Thread* t = Current();
    return t && !t_interrupt ? t->id : 0;
}

}  // namespace

void Init() {
    const char* e = std::getenv("XBE_GATE");
    // off by default since 1.9.15: in 1.9.13 and 1.9.14 the game thread held it while waiting for the drawing
    // (D3D_BlockOnTime is a host wait, not a kernel one), so the drawing's callbacks waited 10 ms for it again and
    // again (the #120 and #127 logs), and Helm's Deep drew its figures as spikes again (#135). XBE_GATE=1 turns it on.
    g_on = !ls::g_on && e && e[0] == '1';
    if (g_on) LOGR("system: the game's code runs one thread at a time (XBE_GATE=1)");
}

bool Preemptible() { return !AtDispatchLevel() && !ls::t_keep_turn; }

bool Acquire() {
    if (!g_on) return false;
    int prio = MyPrio();
    t_prio = prio;
    std::unique_lock<std::mutex> lock(g_m);
    auto free_for_me = [&] { return !g_held && Top() <= prio; };
    if (!free_for_me()) {
        int& slot = g_waiting[prio - kMinPrio];
        slot++;
        g_top_waiting.store(Top(), std::memory_order_relaxed);
        bool got = g_cv.wait_for(lock, kWait, [&] {
            // counted as waiting while checking, so only waiters above this one are ahead of it
            slot--;
            bool ok = free_for_me();
            slot++;
            return ok;
        });
        slot--;
        g_top_waiting.store(Top(), std::memory_order_relaxed);
        if (!got) {
            // the holder neither waits nor calls into the port (it may spin on memory this thread fills, or hold a
            // host lock it needs): go on without the gate, as all threads did before it
            uint64_t n = g_went_on.fetch_add(1);
            if (n < 10 || (n & (n - 1)) == 0)
                LOGR("system: thread %X (priority %d) waited %lld ms for thread %X and went on beside it (%llu times)",
                     MyId(), prio, (long long)kWait.count(), g_holder, (unsigned long long)n + 1);
            g_cv.notify_all();
            return false;
        }
    }
    g_held = true;
    g_holder = MyId();
    t_hold = true;
    return true;
}

void Release() {
    if (!t_hold) return;
    t_hold = false;
    {
        std::lock_guard<std::mutex> lock(g_m);
        g_held = false;
        g_holder = 0;
    }
    g_cv.notify_all();
}

void YieldTo() {
    if (!Preemptible()) return;
    Release();
    Acquire();
}

}  // namespace kernel::gate

// The guest gate: the game's code runs on one thread at a time, as on the Xbox's single processor, while everything
// the port does for it (drawing, sound mixing, file reads, waits) still runs on as many cores as the PC has.
//
// Why: the games were written for one core. A higher-priority thread (The Third Age's file reader, guest thread 1C,
// priority 2) took the processor the moment its wait ended and ran its callback to the end before the game's main
// thread went on; the main thread never saw half of a callback's work. Run side by side, it does: GitHub #40 (a
// callback found its object gone), #127 (Morgul Dispel: a figure drawn as black spikes for a frame, Dec 2026).
//
// How:
//  - A thread holds the gate while it runs game code. CallGuest takes it when the thread doesn't hold it yet (a new
//    thread's start routine, a DPC, a DirectSound or vertical-blank callback on a host thread) and gives it back after.
//  - Every wait, sleep, yield, file read and present (kernel::Blocking) gives it up for its length, so the others run
//    while this one waits, as they did on the console.
//  - Preemption: a thread waiting for the gate with a higher priority than the holder's takes it at the holder's next
//    kernel or XDK call (Boundary), never in the middle of the holder's own code. A thread at DISPATCH_LEVEL or holding
//    the D3D device lock (ls::t_keep_turn) isn't preempted, as the console didn't switch threads there.
//  - Never a hang: a thread that has waited kWaitMs for the gate goes on without it (logged), so a holder spinning on
//    memory another thread fills, or holding a host lock that thread needs, only costs that long once.
//
// Off by default since 1.9.15 (gate.cpp Init: it made the drawing wait and Helm's Deep drew spikes, #135); on with
// XBE_GATE=1 in the environment, never in lockstep mode.
#pragma once
#include <atomic>
#include <cstdint>

namespace kernel::gate {

extern bool g_on;
extern std::atomic<int> g_top_waiting;  // the highest priority waiting for the gate, -1000: none
inline thread_local bool t_hold = false;
inline thread_local int t_prio = 0;
inline thread_local bool t_interrupt = false;  // a host thread that runs game code (StartHostThread): above all guest threads

void Init();                 // decided once, before the first guest thread starts
bool Acquire();              // this thread's priority; false when it went on without the gate
void Release();
void YieldTo();              // gives the gate to a higher-priority waiter and takes it back
bool Preemptible();          // not at DISPATCH_LEVEL nor under the device lock

// at each kernel export and XDK function the port implements (exports.h, hle.h): one relaxed load when nobody waits
inline void Boundary() {
    if (t_hold && g_top_waiting.load(std::memory_order_relaxed) > t_prio) YieldTo();
}

// CallGuest: takes the gate for the call when this thread doesn't hold it
struct Scope {
    bool took = false;
    Scope() {
        if (g_on && !t_hold) took = Acquire();
    }
    ~Scope() {
        if (took) Release();
    }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
};

// kernel::Blocking: gives the gate up for a wait and takes it back after
struct Away {
    bool gave = false;
    Away() {
        if (t_hold && Preemptible()) {
            Release();
            gave = true;
        }
    }
    ~Away() {
        if (gave) Acquire();
    }
    Away(const Away&) = delete;
    Away& operator=(const Away&) = delete;
};

}  // namespace kernel::gate

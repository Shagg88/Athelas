// the host: window, message loop, crash dumps; the game is described by app::kGame
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <windows.h>
#include <dbghelp.h>
#include <shellapi.h>
#include <timeapi.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cwchar>
#include <thread>

#include <imgui.h>
#include <backends/imgui_impl_win32.h>

#include "app/app.h"
#include "xdk/netplay.h"
#include "core/diag.h"
#include "core/input.h"
#include "core/log.h"
#include "gpu/backend.h"
#include "image_symbols.h"
#include "kernel/kernel.h"
#include "kernel/memory.h"
#include "xbe/xbe.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

namespace app {

namespace {

HWND g_hwnd = nullptr;
constexpr UINT kApplyDisplay = WM_APP + 1, kOpenWindow = WM_APP + 2;
bool g_mode_changed = false;
bool g_apply_posted = false;  // a display apply is waiting in the queue or running

std::filesystem::path LogDir() { return LogFolder(); }

// crash dump in CrashDumps beside the exe, or beside the log when --log puts it elsewhere
LONG WINAPI WriteCrashDump(EXCEPTION_POINTERS* e) {
    // the dump holds no guest memory: the guest registers and return addresses go to the log
    if (kernel::Thread* t = kernel::Current(); e && t && t->ctx) {
        auto* r = e->ExceptionRecord;
        LOGE("exception %08lX at %p on guest thread %X", r->ExceptionCode, r->ExceptionAddress, t->id);
        if (r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r->NumberParameters >= 2) {
            uint64_t va = r->ExceptionInformation[1], g = uint64_t(reinterpret_cast<uintptr_t>(kernel::g_base));
            LOGE("  %s %llX, guest %08llX", r->ExceptionInformation[0] ? "write" : "read", (unsigned long long)va,
                 (unsigned long long)(va - g));
        }
        kernel::LogGuestStack(*t->ctx, 256);
        if (g_crash_note) g_crash_note(t->id);  // what the game was doing on that thread, when it says
    }
    auto dir = Args().log.empty() ? ExeDir() / "CrashDumps" : LogDir() / "CrashDumps";
    CreateDirectoryW(dir.c_str(), nullptr);
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t name[64];
    swprintf(name, 64, L"%ls.%04u.%02u.%02u_%02u.%02u.%02u.dmp", kGame.name, t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute,
             t.wSecond);
    HANDLE f = CreateFileW((dir / name).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return EXCEPTION_CONTINUE_SEARCH;
    MINIDUMP_EXCEPTION_INFORMATION info{GetCurrentThreadId(), e, FALSE};
    MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), f,
                      MINIDUMP_TYPE(MiniDumpWithDataSegs | MiniDumpWithHandleData | MiniDumpWithThreadInfo |
                                    MiniDumpWithUnloadedModules | MiniDumpWithIndirectlyReferencedMemory),
                      e ? &info : nullptr, nullptr, nullptr);
    CloseHandle(f);
    logx::Flush();
    return EXCEPTION_CONTINUE_SEARCH;
}

// \ (and M in a test run): the snapshot (Shagg, 5 Dec: "proper logging diagnostics and capture on the \ key"). The
// screenshot (the key handler), a frame capture (every draw, its targets and textures, under the log folder's
// captures\, gpu NewCaptureDir) and a block in the log of where the game is: the time into the run, the frame rate,
// the window and the main settings, the last files the game opened (its level or menu), and each game thread's place
// in the game's code. Plain lines, not errors: a player pressing it by accident finds nothing alarming. Report a
// problem sends the log and the newest capture's draw list and picture with it.
}  // namespace (the snapshot is shared with the overlay and d3d8.cpp)

}  // namespace app
namespace kernel {
extern const xbe::Image* g_image;
}
namespace dsound {
void LogSnapshot();
}
namespace app {

// the console's memory for the snapshot: "ATHMEM1" then each run as its address, its size and its bytes. game:
// the game's own variables (its writable sections) and every thread's stack (small, and none of the game's
// pictures or sounds, so Report a problem can send it); full: all of it, to look into on this PC only
static void WriteMemory(const std::filesystem::path& file, bool full) {
    std::vector<std::pair<uint32_t, uint32_t>> runs;
    auto add = [&](uint32_t va, uint32_t size) {
        if (!size) return;
        if (!runs.empty() && runs.back().first + runs.back().second == va) runs.back().second += size;
        else runs.push_back({va, size});
    };
    std::vector<std::pair<uint32_t, uint32_t>> stacks;   // taken first: the thread list's own lock before the memory's
    if (!full)
        for (auto& t : kernel::Threads())
            if (t->stack_top && t->stack_size) stacks.push_back({t->stack_top - t->stack_size, t->stack_size});
    // the memory lock held throughout, so nothing is freed while it is read (the game waits: a stutter)
    mem::Lock();
    if (full) {
        for (uint32_t pg = 0; pg < (mem::kContiguousBase >> 12); pg++)
            if (mem::IsCommitted(pg << 12)) add(pg << 12, 0x1000);
        add(mem::kContiguousBase, mem::kMappedPhysical);
    } else {
        if (kernel::g_image)
            for (const auto& sec : kernel::g_image->sections)
                if ((sec.flags & xbe::kWritable) && !(sec.flags & xbe::kExecutable)) add(sec.va, (sec.vsize + 0xFFF) & ~0xFFFu);
        for (auto& [va, size] : stacks) add(va, size);
    }
    // copied while the lock is held (a memory copy: a moment), written to disk after it
    std::vector<uint8_t> out;
    uint8_t* base = mem::Base();
    uint64_t bytes = 0;
    try {
        static const char hdr[8] = "ATHMEM1";
        out.insert(out.end(), hdr, hdr + 8);
        for (auto& [va, size] : runs) {
            bool ok = true;   // every page there (a section or stack that isn't is left out)
            for (uint32_t o = 0; o < size && ok; o += 0x1000) ok = mem::IsCommitted(va + o);
            if (!ok) continue;
            size_t at = out.size();
            out.resize(at + 8 + size);
            std::memcpy(&out[at], &va, 4);
            std::memcpy(&out[at + 4], &size, 4);
            std::memcpy(&out[at + 8], base + va, size);
            bytes += size;
        }
    } catch (const std::bad_alloc&) {
        mem::Unlock();
        LOGR("  memory: %s not saved (not enough memory to copy it)", file.filename().string().c_str());
        return;
    }
    mem::Unlock();
    FILE* f = _wfopen(file.c_str(), L"wb");
    if (!f) return;
    fwrite(out.data(), 1, out.size(), f);
    fclose(f);
    LOGR("  memory: %s, %.1f MB in %zu parts", file.filename().string().c_str(), double(bytes) / 1048576.0, runs.size());
}

std::atomic<int64_t> g_snapshot_ms{0};   // GetTickCount64 of the last one: the overlay's note, and at most one a second

std::atomic<int> g_snapshot_level{-1};   // the log level before the snapshot raised it

void Snapshot() {
    int64_t now = int64_t(GetTickCount64());
    if (now - g_snapshot_ms.load() < 1000) return;   // a held or doubled key: one snapshot
    g_snapshot_ms = now;
    // the folder, now: its settings and dump beside the frame the renderer saves into it (gpu NewCaptureDir)
    {   // a snapshot whose frame never came (a hung game) leaves its folder: not used again
        std::lock_guard<std::mutex> l(gpu::g_snapshot_m);
        gpu::g_snapshot_dir.clear();
        gpu::g_snapshot_recent_dir.clear();
    }
    std::filesystem::path dir = gpu::NewCaptureDir();
    {
        std::lock_guard<std::mutex> l(gpu::g_snapshot_m);
        gpu::g_snapshot_dir = dir;
    }
    std::error_code ec;
    std::filesystem::copy_file(SettingsFile(), dir / "settings.toml", std::filesystem::copy_options::overwrite_existing, ec);
    {
        std::lock_guard<std::mutex> l(gpu::g_snapshot_m);
        gpu::g_snapshot_recent_dir = dir;   // the last 10 seconds' small pictures, saved by the renderer
    }
    // the program's threads and handles (not its memory: a few MB), as a crash leaves, for a hang or a host-side fault
    // written by a second copy of this program from outside (--snapshot-dump): a dump written from inside a running
    // game can hang it, when a thread it stops holds a lock the dump needs (review of 1.9.7)
    {
        wchar_t exe[MAX_PATH * 2];
        DWORD n = GetModuleFileNameW(nullptr, exe, DWORD(std::size(exe)));
        if (n && n < std::size(exe)) {
            std::wstring cmd = L"\"" + std::wstring(exe) + L"\" --snapshot-dump " + std::to_wstring(GetCurrentProcessId()) + L" \"" +
                               (dir / "snapshot.dmp").wstring() + L"\"";
            STARTUPINFOW si{sizeof(si)};
            PROCESS_INFORMATION pi{};
            if (CreateProcessW(exe, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
                CloseHandle(pi.hThread);
                CloseHandle(pi.hProcess);
            }
        }
    }
    // the next frames logged in full (every file opened, the vertices drawn from memory), then the level back
    int was = -1;
    if (g_snapshot_level.compare_exchange_strong(was, logx::GetLevel())) logx::SetLevel(2);
    gpu::g_snapshot_frames = 3;
    gpu::g_capture = true;
    const Settings& s = Get();
    static int n = 0;
    LOGR("==== snapshot %d (\\ pressed) ====", ++n);
    LOGR("  %s; frame %u, %.0f fps (cap %u), speed %ux", kGame.version, gpu::g_backend_presents.load(),
         double(gpu::g_backend_fps.load()), s.fps_cap, kernel::Speed());
    RECT rc{};
    if (g_hwnd) GetClientRect(g_hwnd, &rc);
    LOGR("  window %ldx%ld; renderer %s, render %u%%, widescreen %s, upscaler %u, frame generation %u, vsync %s%s",
         rc.right - rc.left, rc.bottom - rc.top, s.renderer ? "Vulkan" : "Direct3D 12", s.render_percent,
         s.widescreen ? "on" : "off", s.upscaler, s.frame_generation, s.vsync ? "on" : "off",
         gpu::g_movie ? "; a movie is playing" : "");
    auto files = kernel::RecentFiles();
    LOGR("  the last %zu files the game opened (oldest first):", files.size());
    for (auto& f : files) LOGR("    %s", f.c_str());
    kernel::LogThreadStacks(32);
    // the frame times of the last seconds (speed, stutter and pacing reports: #99, #58, #91): a summary here, each
    // frame in frame times.csv
    {
        std::vector<float> ft = gpu::RecentFrameTimes();
        // the last 10 seconds of them
        size_t from = ft.size();
        double back = 0;
        while (from > 0 && back < 10000.0) back += ft[--from];
        std::vector<float> last(ft.begin() + long(from), ft.end());
        if (!last.empty()) {
            std::vector<float> sorted = last;
            std::sort(sorted.begin(), sorted.end());
            double avg = back / double(last.size());
            float worst1 = sorted[std::min(sorted.size() - 1, size_t(double(sorted.size()) * 0.99))];
            int hitches = 0;
            for (float x : last) hitches += x > avg * 2 && x > 20.0f;
            LOGR("  frame times, last %.1f s: %zu frames, average %.2f ms (%.0f fps), fastest %.2f, slowest %.2f, 1%% slowest "
                 "over %.2f ms, %d hitches (over twice the average)",
                 back / 1000.0, last.size(), avg, avg > 0 ? 1000.0 / avg : 0.0, double(sorted.front()),
                 double(sorted.back()), double(worst1), hitches);
        }
        if (FILE* f = _wfopen((dir / "frame times.csv").c_str(), L"w")) {
            fprintf(f, "frame,ms\n");
            for (size_t i = 0; i < ft.size(); i++) fprintf(f, "%zu,%.3f\n", i, double(ft[i]));
            fclose(f);
        }
    }
    input::LogSnapshot();
    dsound::LogSnapshot();
    // the next 20 seconds: what each frame does to surfaces other than the screen (draws into targets, clears, copies,
    // locks), so a snapshot taken just before a page turn shows how the page gets its picture (#122)
    gpu::g_trace_targets_until = std::chrono::duration_cast<std::chrono::milliseconds>(
                                     std::chrono::steady_clock::now().time_since_epoch()).count() + 20000;
    LOGR("trace: surfaces, for the next 20 seconds (one line per frame that draws to anything but the screen)");
    WriteMemory(dir / "memory (game).bin", false);
    WriteMemory(dir / "memory (full).bin", true);
    // the full memory (tens of MB) is kept in the newest two snapshots only
    {
        std::vector<std::filesystem::path> olds;
        for (auto& e : std::filesystem::directory_iterator(dir.parent_path(), ec))
            if (e.is_directory(ec) && std::filesystem::exists(e.path() / "memory (full).bin", ec)) olds.push_back(e.path());
        std::sort(olds.begin(), olds.end());
        for (size_t i = 0; i + 2 < olds.size(); i++) std::filesystem::remove(olds[i] / "memory (full).bin", ec);
    }
    LOGR("  saved to %s (with the frame capture, the last 10 seconds' pictures, frame times, the settings, the game's "
         "memory and a dump of the program's threads)", dir.string().c_str());
    LOGR("==== snapshot %d: the next frames are logged in full ====", n);
    logx::Flush();
}

void SnapshotDone() {
    int was = g_snapshot_level.exchange(-1);
    if (was >= 0) logx::SetLevel(was);
    LOGR("==== snapshot: full logging off again ====");
}

namespace {

// window thread only
// the highest refresh rate the screen offers for a size, 0 when it has none
DWORD BestRefresh(const wchar_t* device, DWORD w, DWORD h) {
    DWORD best = 0;
    DEVMODEW dm{};
    dm.dmSize = sizeof(dm);
    for (DWORD i = 0; EnumDisplaySettingsW(device, i, &dm); i++)
        if (dm.dmPelsWidth == w && dm.dmPelsHeight == h && dm.dmBitsPerPel == 32) best = std::max(best, dm.dmDisplayFrequency);
    return best;
}

void ApplyNow() {
    const Settings& s = Get();
    // the chosen screen, read from it alone: its own modes and refresh rates, not the main screen's
    HMONITOR mon = static_cast<HMONITOR>(ScreenMonitor());
    MONITORINFOEXW mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(mon, &mi);
    if (g_mode_changed) {
        ChangeDisplaySettingsExW(mi.szDevice, nullptr, nullptr, 0, nullptr);
        g_mode_changed = false;
    }
    Mode out = Output();
    LONG_PTR visible = IsWindowVisible(g_hwnd) ? WS_VISIBLE : 0;  // a window held back for a splash or handover stays so
    DEVMODEW desktop{};
    desktop.dmSize = sizeof(desktop);
    EnumDisplaySettingsW(mi.szDevice, ENUM_REGISTRY_SETTINGS, &desktop);
    // fullscreen at another size or refresh rate switches the screen's mode; the desktop's own mode is no change,
    // switching to it anyway blanks the screen for nothing
    DWORD fw = s.width && s.height ? s.width : desktop.dmPelsWidth, fh = s.width && s.height ? s.height : desktop.dmPelsHeight;
    bool other_size = fw != desktop.dmPelsWidth || fh != desktop.dmPelsHeight;
    DWORD hz = s.refresh ? s.refresh : other_size ? BestRefresh(mi.szDevice, fw, fh) : 0;
    bool other_rate = hz && hz != desktop.dmDisplayFrequency;
    // gamescope (Steam Deck Game Mode, Steam Big Picture on Linux) scales the game itself and owns the screen: a display
    // mode change there does nothing useful, and stepping aside minimized on focus loss could leave the game hidden
    // (Wine / Proton review): the desktop mode is kept
    // (SteamDeck=1 only: Steam may set SteamDeck=0 on other machines, review)
    static const bool gamescope = [] {
        const char* deck = std::getenv("SteamDeck");
        return std::getenv("GAMESCOPE_WAYLAND_DISPLAY") || (deck && std::strcmp(deck, "1") == 0);
    }();
    if (gamescope && s.display_mode == DisplayMode::Fullscreen && (other_size || other_rate))
        LOGR("display: under gamescope (Steam Deck / Steam's Game Mode): the screen's own mode is kept, gamescope scales");
    if (!gamescope && s.display_mode == DisplayMode::Fullscreen && (other_size || other_rate)) {
        DEVMODEW dm{};
        dm.dmSize = sizeof(dm);
        dm.dmPelsWidth = fw;
        dm.dmPelsHeight = fh;
        dm.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT;
        if (hz) {
            dm.dmDisplayFrequency = hz;
            dm.dmFields |= DM_DISPLAYFREQUENCY;
        }
        LONG r = ChangeDisplaySettingsExW(mi.szDevice, &dm, nullptr, CDS_FULLSCREEN, nullptr);
        if (r != DISP_CHANGE_SUCCESSFUL && hz) {  // a rate the screen does not take: the size alone
            dm.dmFields &= ~DWORD(DM_DISPLAYFREQUENCY);
            r = ChangeDisplaySettingsExW(mi.szDevice, &dm, nullptr, CDS_FULLSCREEN, nullptr);
        }
        g_mode_changed = r == DISP_CHANGE_SUCCESSFUL;
        LOGR("display: %ls %lux%lu at %lu Hz%s", mi.szDevice, fw, fh, hz, g_mode_changed ? "" : " failed, the desktop mode kept");
        GetMonitorInfoW(mon, &mi);
    }
    if (s.display_mode == DisplayMode::Windowed) {
        RECT r{0, 0, LONG(out.width), LONG(out.height)};
        // the frame at the window's own scaling (150%, 200%), so the picture inside is the size asked for
        AdjustWindowRectExForDpi(&r, WS_OVERLAPPEDWINDOW, FALSE, 0, GetDpiForWindow(g_hwnd));
        int w = r.right - r.left, h = r.bottom - r.top;
        const RECT& a = mi.rcWork;
        SetWindowLongPtrW(g_hwnd, GWL_STYLE, WS_OVERLAPPEDWINDOW | visible);
        SetWindowPos(g_hwnd, HWND_NOTOPMOST, a.left + (a.right - a.left - w) / 2, a.top + (a.bottom - a.top - h) / 2, w, h,
                     SWP_FRAMECHANGED);
    } else {
        const RECT& m = mi.rcMonitor;
        SetWindowLongPtrW(g_hwnd, GWL_STYLE, WS_POPUP | visible);
        SetWindowPos(g_hwnd, HWND_NOTOPMOST, m.left, m.top, m.right - m.left, m.bottom - m.top, SWP_FRAMECHANGED);
    }
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    {
        std::lock_guard lock(UiLock());
        if (ImGui::GetCurrentContext() && ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp)) return 1;
    }
    if (intptr_t result = 0; OverlayMessage(hwnd, msg, wp, lp, &result)) return result;
    if (intptr_t result = 0; kGame.message && kGame.message(hwnd, msg, wp, lp, &result)) return result;
    switch (msg) {
        case WM_KEYDOWN:
            // \, the key above Enter on a US keyboard (VK_OEM_5): a screenshot and the snapshot (above), once a press;
            // M too in a test run (XBE_CAPTURE_DIR set, capture.bat)
            if (wp == VK_OEM_5 && !(lp & (1 << 30))) {
                gpu::g_screenshot = true;
                Snapshot();
            }
            if (wp == 'M' && !(lp & (1 << 30)) && !diag::CaptureDir().empty()) Snapshot();
            // F8: texture packs off and on, to compare; F7: a pair of screenshots, with and without them
            if (wp == VK_F8 && !(lp & (1 << 30))) {
                bool off = !gpu::g_pack_off;
                gpu::g_pack_off = off;
                LOGR("texture packs %s (F8)", off ? "off" : "on");
            }
            if (wp == VK_F7 && !(lp & (1 << 30))) gpu::g_pack_pair = true;
            // ] (VK_OEM_6): the next colour look, as ROTK Fix
            if (wp == VK_OEM_6 && !(lp & (1 << 30))) {
                static const char* const kNames[] = {"original", "film", "vivid", "dark fantasy"};
                uint32_t n = (gpu::g_colour_look + 1) % gpu::kColourLooks;
                gpu::g_colour_look = n;
                LOGR("colour look %s (])", kNames[n]);
            }
            // [ (VK_OEM_4): sharpening off and on, to compare, as ROTK Fix
            if (wp == VK_OEM_4 && !(lp & (1 << 30)) && Get().sharpening) {
                bool off = !gpu::g_sharpen_off;
                gpu::g_sharpen_off = off;
                LOGR("sharpening %s ([)", off ? "off" : "on");
            }
            return 0;
        case WM_ACTIVATE:
            SetFocus(LOWORD(wp) != WA_INACTIVE);
            if (LOWORD(wp) == WA_INACTIVE) {
                // a changed display mode steps aside for the desktop, minimized, and comes back on return; not while
                // handing over to the next instance, which runs in the same mode
                if (g_mode_changed && !kernel::g_relaunching) {
                    MONITORINFOEXW mi{};
                    mi.cbSize = sizeof(mi);
                    GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY), &mi);
                    ChangeDisplaySettingsExW(mi.szDevice, nullptr, nullptr, 0, nullptr);
                    g_mode_changed = false;
                    ShowWindow(hwnd, SW_MINIMIZE);
                }
            } else if (Get().display_mode == DisplayMode::Fullscreen && Get().width && Get().height && !g_mode_changed &&
                       IsWindowVisible(hwnd) && !g_apply_posted) {
                // once: restoring the window activates it again from inside the apply, and a second apply switched
                // the mode back and forth, after which presents were not taken for a while (the game stood still
                // until the next alt-tab)
                g_apply_posted = true;
                PostMessageW(hwnd, kApplyDisplay, 0, 0);
            }
            break;
        case kApplyDisplay:
            if (IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE);
            ApplyNow();
            g_apply_posted = false;
            return 0;
        case kOpenWindow:
            CloseSplash();
            if (wp) ApplyNow();
            ShowWindow(hwnd, SW_SHOW);
            SetForegroundWindow(hwnd);
            return 0;
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

}  // namespace

std::filesystem::path ExeDir() {
    wchar_t p[MAX_PATH];
    GetModuleFileNameW(nullptr, p, MAX_PATH);
    return std::filesystem::path(p).parent_path();
}

const CommandLine& Args() {
    static const CommandLine c = [] {
        CommandLine c;
        int n = 0;
        wchar_t** v = CommandLineToArgvW(GetCommandLineW(), &n);
        for (int i = 1; v && i < n; i++) {
            std::wstring a = v[i];
            auto next = [&]() -> std::filesystem::path { return i + 1 < n ? std::filesystem::path(v[++i]) : std::filesystem::path(); };
            if (a == L"--game") c.game = next();
            else if (a == L"--config") c.config = next();
            else if (a == L"--textures") c.textures = next();
            else if (a == L"--log") c.log = next();
            else if (a == L"--saves") c.saves = next();
            else if (a == L"--shader-cache") c.shader_cache = next();
            else if (a == L"--screenshots") c.screenshots = next();
            else if (a == L"--instance") c.instance = std::max(0, std::min(8, _wtoi(next().c_str())));
            else if (a == L"--no-dialogs") c.no_dialogs = true;
            else if (a == L"--any-release") c.any_release = true;
            else if (a == L"--launcher") c.launcher = true;
            else if (a == L"--version") c.version = true;
            else if (a == L"--describe-settings") c.describe = true;
        }
        if (v) LocalFree(v);
        // relative paths are taken from where the launcher started us, before anything changes the directory
        std::error_code ec;
        for (auto* p : {&c.game, &c.config, &c.textures, &c.log, &c.saves, &c.shader_cache, &c.screenshots})
            if (!p->empty()) *p = std::filesystem::absolute(*p, ec);
        return c;
    }();
    return c;
}

int Instance() { return Args().instance; }

std::filesystem::path TextureDir() { return Args().textures.empty() ? ExeDir() / "textures" : Args().textures; }

std::filesystem::path LogFolder() { return Args().log.empty() ? ExeDir() / "logs" : Args().log.parent_path(); }

std::filesystem::path SavesDir() {
    if (auto p = netplay::SessionSaves(); !p.empty()) return p;  // online co-op, player 2: player 1's saves
    // started on its own: the saves Athelas keeps beside the exe (saves) when it has played the game, else hdd
    std::error_code ec;
    // Athelas 1.9.5 on: the four Xbox games' shared "Xbox saves" beside Athelas (the port's folder's parent, #117).
    // Used only when it holds this game's saves or the game's own folder holds none: a game that was only ever started
    // on its own keeps finding its saves in hdd\ (or saves\) until the launcher moves them (review, 28 Nov)
    std::filesystem::path shared = ExeDir().parent_path() / "Xbox saves";
    std::filesystem::path own = std::filesystem::is_directory(ExeDir() / "saves", ec) ? ExeDir() / "saves" : ExeDir() / "hdd";
    auto has_saves = [&](const std::filesystem::path& root) {
        char tid[16];
        snprintf(tid, sizeof tid, "%08x", kGame.title_id);
        std::error_code e2;
        for (auto it = std::filesystem::recursive_directory_iterator(root / "E" / "UDATA" / tid, e2);
             !e2 && it != std::filesystem::recursive_directory_iterator(); it.increment(e2))
            if (it->is_regular_file(e2)) return true;
        return false;
    };
    bool use_shared = std::filesystem::is_directory(shared, ec) && (has_saves(shared) || !has_saves(own));
    std::filesystem::path base = !Args().saves.empty() ? Args().saves : use_shared ? shared : own;
    // a second copy for system link tests keeps a disk of its own
    if (Instance() > 1) base += std::to_wstring(Instance());
    return base;
}

std::filesystem::path ScreenshotDir() { return Args().screenshots.empty() ? ExeDir() / "Screenshots" : Args().screenshots; }

std::filesystem::path ShaderCacheDir() {
    return Args().shader_cache.empty() ? ExeDir() / "shadercache" : Args().shader_cache;
}

static std::atomic<int> g_exiting_with{-1};
std::atomic<int> g_quit_code{kExitOk};
int ExitingWith() { return g_exiting_with.load(); }

void Fail(int code, const std::wstring& message) {
    std::string narrow;
    int n = WideCharToMultiByte(CP_UTF8, 0, message.c_str(), int(message.size()), nullptr, 0, nullptr, nullptr);
    narrow.resize(size_t(std::max(n, 0)));
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, message.c_str(), int(message.size()), narrow.data(), n, nullptr, nullptr);
    LOGE("Exit (%d): %s", code, narrow.c_str());
    logx::Flush();
    if (!Args().no_dialogs) {
        // the game's full-screen window would cover the box (it is shown from any thread, the renderer's for a lost
        // device): the window hidden first, and the box kept on top
        if (g_hwnd) ShowWindowAsync(static_cast<HWND>(g_hwnd), SW_HIDE);
        MessageBoxW(nullptr, message.c_str(), kGame.short_title, MB_ICONERROR | MB_TOPMOST | MB_SETFOREGROUND);
    }
    // as kernel::Shutdown: NVIDIA's Streamline crashes in its own clean-up at exit, so with it loaded no DLL clean-up
    netplay::End();          // online co-op: as kernel::Shutdown
    g_exiting_with = code;   // only now (after the box): the renderer's teardown then doesn't wait for a thread the exit ends
    if (GetModuleHandleW(L"sl.interposer.dll")) TerminateProcess(GetCurrentProcess(), UINT(code));
    ExitProcess(UINT(code));
}

void* Window() { return g_hwnd; }

std::recursive_mutex& UiLock() {
    static std::recursive_mutex m;
    return m;
}

void OpenGameWindow(bool apply) { SendMessageW(g_hwnd, kOpenWindow, apply, 0); }

bool FastForward() { return kernel::Speed() > 1; }

namespace {
std::atomic<bool> g_ff_on{false};        // fast forward turned on (F9 in toggle mode, or the controller's combination)
std::atomic<uint32_t> g_game_speed{1};   // SetGameSpeed
std::atomic<bool> g_game_speed_sound{false};   // SetGameSpeedSound
std::atomic<bool> g_speed_mutes{false};        // Pace: the sound is off for the speed-up now
}  // namespace

void SetGameSpeedSound(bool keep) { g_game_speed_sound = keep; }
bool SpeedMutes() { return g_speed_mutes.load(); }

void ToggleFastForward() {
    bool on = !g_ff_on.load();
    g_ff_on = on;
    LOGR("fast forward: %s", on ? "on" : "off");
}

void SetGameSpeed(uint32_t times) { g_game_speed = std::max(1u, std::min(8u, times)); }

void Pace() {
    using clock = std::chrono::steady_clock;
    static clock::time_point next = clock::now();
    // [log] level Full diagnostic: the frames of each second and the slowest of them (a stutter or a hang shows)
    static bool stats_was = false;
    bool stats = logx::GetLevel() >= 2;
    if (stats) {
        static clock::time_point second = clock::now(), last = second;
        static int frames = 0;
        static double slowest = 0;
        auto t = clock::now();
        if (!stats_was) second = last = t, frames = 0, slowest = 0;  // just turned on: no false stutter from the gap
        slowest = std::max(slowest, std::chrono::duration<double, std::milli>(t - last).count());
        last = t;
        frames++;
        if (t - second >= std::chrono::seconds(1)) {
            LOGD("frames: %d in %.2f s, slowest %.1f ms", frames, std::chrono::duration<double>(t - second).count(), slowest);
            second = t;
            frames = 0;
            slowest = 0;
        }
    }
    stats_was = stats;
    // fast forward: F9 held in the game window while it isn't paused (or, with [system] fast_forward_toggle, pressed
    // once to turn it on and again to turn it off); the guest's clocks run faster (kernel::SetSpeed) and the frame
    // limit, the vertical blanks and V-Sync let that many more frames through
    bool f9 = Focused() && (GetAsyncKeyState(VK_F9) & 0x8000);
    static bool f9_was = false;
    // toggle mode switched off from the menu while fast forward was on: off with it, or it would stay on with no F9
    // press left to end it (review of 1.8.0)
    static bool toggle_was = Get().fast_forward_toggle;
    if (toggle_was && !Get().fast_forward_toggle && g_ff_on.load()) ToggleFastForward();
    toggle_was = Get().fast_forward_toggle;
    if (Get().fast_forward_toggle && f9 && !f9_was && !Paused()) ToggleFastForward();
    f9_was = f9;
    bool ff = g_ff_on.load() || (!Get().fast_forward_toggle && f9);
    uint32_t times = 1;
    if (!Paused()) {
        if (ff && !netplay::Active()) times = std::max(2u, std::min(8u, Get().fast_forward_speed));  // not online
        // the game's own speed-up (its battles) when fast forward isn't faster
        times = std::max(times, g_game_speed.load());
    }
    static bool told = false;
    if (ff && times > 1 && !told) {
        told = true;
        LOGR("fast forward: %ux (sound off while it runs)", times);
    }
    kernel::SetSpeed(times);
    // the sound is off while sped up, unless only the game's own speed-up runs and the game keeps its sound
    // (The Third Age's [gameplay] battle_sound, #129: the player would rather hear it, a little choppy)
    g_speed_mutes = times > 1 && (!g_game_speed_sound.load() || (ff && !netplay::Active()));
    uint32_t cap = Get().fps_cap * times;
    auto now = clock::now();
    if (!cap) {
        next = now;
        return;
    }
    auto period = std::chrono::nanoseconds(1000000000ull / cap);
    next += period;
    if (next < now - period) next = now;
    // Windows 10 1803 and later: a high resolution timer wakes within about half a millisecond, so only the last
    // quarter millisecond is spun (at 240 fps the 1 ms sleeps left up to 2 ms of each 4 ms frame spinning a core)
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif
    static HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (timer) {
        for (;;) {
            auto left = next - clock::now() - std::chrono::microseconds(250);
            if (left <= std::chrono::microseconds(100)) break;
            LARGE_INTEGER due;
            due.QuadPart = -std::max<int64_t>(1, std::chrono::duration_cast<std::chrono::nanoseconds>(left).count() / 100);
            if (!SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE) || WaitForSingleObject(timer, 50) != WAIT_OBJECT_0)
                break;
        }
    }
    while (clock::now() + std::chrono::milliseconds(2) < next) Sleep(1);
    while (clock::now() < next) std::this_thread::yield();
}

}  // namespace app

namespace {

// a line for whoever started us: a launcher's pipe, or the console it was typed in
void Print(const std::string& text) {
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (!out || out == INVALID_HANDLE_VALUE) {
        if (AttachConsole(ATTACH_PARENT_PROCESS)) out = GetStdHandle(STD_OUTPUT_HANDLE);
    }
    if (!out || out == INVALID_HANDLE_VALUE) return;
    DWORD written;
    WriteFile(out, text.data(), DWORD(text.size()), &written, nullptr);
}

}  // namespace

#ifdef XBE_PGO_GEN
// a PGO measuring build (XBE_PGO=GEN): the counts so far written every 20 s and at exit, over the same file (a
// killed or crashed run keeps what it measured). LLVM_PROFILE_FILE chooses the file, else <exe>-<pid>.profraw.
extern "C" int __llvm_profile_write_file(void);
extern "C" void __llvm_profile_set_filename(const char*);
namespace {
void PgoStart() {
    static char name[MAX_PATH];
    if (!std::getenv("LLVM_PROFILE_FILE")) {
        char exe[MAX_PATH];
        GetModuleFileNameA(nullptr, exe, MAX_PATH);
        char* dot = std::strrchr(exe, '.');
        if (dot) *dot = 0;
        std::snprintf(name, sizeof name, "%s-%lu.profraw", exe, GetCurrentProcessId());
        __llvm_profile_set_filename(name);
    }
    std::thread([] {
        for (;;) {
            std::this_thread::sleep_for(std::chrono::seconds(20));
            __llvm_profile_write_file();
        }
    }).detach();
}
}  // namespace
#endif

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
#ifdef XBE_PGO_GEN
    PgoStart();
#endif
    // \ (app Snapshot): this program started again to write the running game's dump from outside it, then gone
    {
        int argc = 0;
        if (LPWSTR* av = CommandLineToArgvW(GetCommandLineW(), &argc)) {
            if (argc == 4 && !wcscmp(av[1], L"--snapshot-dump")) {
                DWORD pid = DWORD(wcstoul(av[2], nullptr, 10));
                HANDLE p = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ | PROCESS_DUP_HANDLE, FALSE, pid);
                HANDLE f = CreateFileW(av[3], GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
                BOOL ok = p && f != INVALID_HANDLE_VALUE &&
                          MiniDumpWriteDump(p, pid, f,
                                            MINIDUMP_TYPE(MiniDumpWithHandleData | MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules),
                                            nullptr, nullptr, nullptr);
                if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
                if (p) CloseHandle(p);
                LocalFree(av);
                return ok ? 0 : 1;
            }
            LocalFree(av);
        }
    }
    // a launcher's questions, answered before anything else starts
    if (app::Args().version) {
        Print(std::string(app::kGame.version) + "\n");
        return app::kExitOk;
    }
    if (app::Args().describe) {
        Print(cfg::Describe(app::SettingsList(), app::kGame.presets));
        return app::kExitOk;
    }
    // Started by RecompLauncher (RECOMPLAUNCHER=1) without Athelas' launcher: handed to Athelas, which starts the game
    // the way its own Play does (the saves move, the settings, the checks). RecompLauncher is set up to start Athelas
    // (recomplauncher.json, #124); this covers a player picking the game's program there by hand. Started any other
    // way (by Athelas, a shortcut, on its own), nothing changes.
    // Only a bare start (the program and nothing else, as RecompLauncher runs a program picked by hand): anything
    // Athelas or a tool starts it with (--import-ini, --relaunched, co-op) carries arguments (review, 29 Nov).
    int argn = 0;
    if (LPWSTR* av = CommandLineToArgvW(GetCommandLineW(), &argn)) LocalFree(av);
    if (const char* rl = std::getenv("RECOMPLAUNCHER"); rl && !std::strcmp(rl, "1") && !app::Args().launcher && argn <= 1) {
        const wchar_t* key = app::kGame.title_id == 0x45410010u   ? L"tt"
                             : app::kGame.title_id == 0x4541003Eu ? L"rotk-xbox"
                             : app::kGame.title_id == 0x56550004u ? L"fotr"
                             : app::kGame.title_id == 0x4541005Fu ? L"ta"
                                                                   : nullptr;
        std::filesystem::path athelas = app::ExeDir().parent_path() / "Athelas.exe";
        std::error_code ec;
        if (key && std::filesystem::exists(athelas, ec)) {
            std::wstring cmd = L"\"" + athelas.wstring() + L"\" --play " + key;
            STARTUPINFOW si{sizeof si};
            PROCESS_INFORMATION pi{};
            if (CreateProcessW(athelas.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr,
                               athelas.parent_path().c_str(), &si, &pi)) {
                CloseHandle(pi.hThread);
                CloseHandle(pi.hProcess);
                return app::kExitOk;
            }
        }
    }
    SetUnhandledExceptionFilter(app::WriteCrashDump);
    std::signal(SIGABRT, [](int) { app::WriteCrashDump(nullptr); });
    timeBeginPeriod(1);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    // one log a session: a relaunch into another image carries on its predecessor's
    bool relaunched = std::wcsstr(GetCommandLineW(), L"--relaunched") != nullptr;
    std::string log = app::kGame.log;
    if (app::Instance() > 1) log += "-" + std::to_string(app::Instance());
    if (!app::Args().log.empty()) log = app::Args().log.stem().string();
    logx::Init(app::LogDir().string(), log, relaunched);
    netplay::g_status = app::NetplayStatus;  // online co-op: a small window while the PCs connect (in Load)
    netplay::g_cancelled = app::NetplayCancelled;
    netplay::g_windowless = app::NetplayWindowless;
    app::Load();
    if (app::kGame.init) app::kGame.init();
    if (relaunched && !logx::kVerbose) LOGR("Relaunched: %s", IMAGE_XBE);
    else app::LogSystem();

    app::GameFiles game;
    if (!app::FindGame(game)) return app::kExitNoGame;

    bool splash = app::OpenSplash(), handover = app::StartHandover();

    WNDCLASSEXW wc{sizeof(wc)};
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = app::WndProc;
    wc.hInstance = inst;
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    wc.lpszClassName = app::kGame.name;
    RegisterClassExW(&wc);
    app::g_hwnd = CreateWindowExW(0, wc.lpszClassName, app::kGame.title, WS_POPUP, 0, 0, 1280, 720,
                                  nullptr, nullptr, inst, nullptr);
    // behind a splash the window stays hidden until the game's first frame; handed over, it is set up hidden
    if (handover) {
        app::ApplyNow();
    } else if (!splash) {
        app::ApplyNow();
        ShowWindow(app::g_hwnd, SW_SHOW);
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    ImGui_ImplWin32_Init(app::g_hwnd);
    app::OverlayInit();

    input::Init();
    ach::Start();
    discord::Start();
    if (app::kGame.window) app::kGame.window(app::g_hwnd);
    if (app::Instance())
        SetWindowTextW(app::g_hwnd, (std::wstring(app::kGame.title) + L" [" + std::to_wstring(app::Instance()) + L"]").c_str());
    if (app::Get().one_core) {
        uint64_t m = app::OneCoreMask();
        kernel::SetGuestAffinity(m);
        LOGR("system: the game's threads on one core (mask %llX)", (unsigned long long)m);
    }
    if (!kernel::Boot(std::move(game.xbe), IMAGE_XBE, game.dir.string(), app::SavesDir().string())) {
        // another version of the game (started anyway after the launcher's warning): say so in plain words, with the
        // exit code the launcher shows in the player's language, not the log's addresses (a Reddit report, 1 Nov)
        if (kernel::g_boot_wrong_release)
            app::Fail(app::kExitWrongRelease,
                      L"This copy of the game is a different version from the US release this port was made from, so it "
                      L"can't start. Only the US version is supported for now (Athelas' language packs work on top of it).");
        MessageBoxW(app::g_hwnd, L"The game failed to start, see the log in the logs folder.", app::kGame.short_title,
                    MB_ICONERROR);
        return 1;
    }

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (app::g_mode_changed) ChangeDisplaySettingsW(nullptr, 0);
    ach::Flush();
    logx::Flush();
    kernel::Shutdown(app::g_quit_code.load());
}

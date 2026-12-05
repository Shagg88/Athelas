/*
 * ROTK Fix - the snapshot (\ key)
 *
 * \ saves everything a bug report needs into its own folder, ROTKFix\captures\<date time>: the screenshot, small
 * pictures of the last 10 seconds, each frame's time over the last seconds and the settings. The log gets where the game is: the level, the frame rate, the window, the last files opened, the
 * controllers and the sound. The next frames are logged in full. Print Screen stays a plain screenshot.
 */
#define CINTERFACE
#include "rotkfix.h"
#include <d3d9.h>
#include <dbghelp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void shot_take_to(IDirect3DDevice9 *dev, const char *path);
int  shot_save_recent(IDirect3DDevice9 *dev, const char *dir);
void input_log_snapshot(void);
void sound_log_snapshot(void);

/* ---- each frame's time (the present hook), the last 4096 */
#define FT_N 4096
static float g_ft[FT_N];
static unsigned g_ftN;
static LARGE_INTEGER g_ftLast, g_ftFreq;
static volatile LONG g_snapFrames;   /* frames still logged in full */
static int g_detailWas = -1;

void snap_frame(void)
{
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    if (!g_ftFreq.QuadPart) QueryPerformanceFrequency(&g_ftFreq);
    if (g_ftLast.QuadPart) g_ft[g_ftN++ % FT_N] = (float)((now.QuadPart - g_ftLast.QuadPart) * 1000.0 / g_ftFreq.QuadPart);
    g_ftLast = now;
    if (g_snapFrames > 0 && InterlockedDecrement(&g_snapFrames) == 0) {
        if (g_detailWas >= 0) g_detailLog = g_detailWas;
        g_detailWas = -1;
        logf_("==== snapshot: full logging off again ====");
    }
}

/* ---- the last files the game opened (the CreateFileA hook) */
#define RF_N 24
static char g_rf[RF_N][MAX_PATH];
static unsigned g_rfN;
static CRITICAL_SECTION g_rfLock;
static LONG g_rfInit;

static void rf_lock(void)
{
    if (InterlockedCompareExchange(&g_rfInit, 1, 0) == 0) { InitializeCriticalSection(&g_rfLock); g_rfInit = 2; }
    while (g_rfInit != 2) Sleep(0);
    EnterCriticalSection(&g_rfLock);
}

void snap_note_file(const char *name)
{
    rf_lock();
    if (!g_rfN || lstrcmpiA(g_rf[(g_rfN - 1) % RF_N], name)) lstrcpynA(g_rf[g_rfN++ % RF_N], name, MAX_PATH);
    LeaveCriticalSection(&g_rfLock);
}

static int cmp_float(const void *a, const void *b)
{
    float x = *(const float *)a, y = *(const float *)b;
    return x < y ? -1 : x > y;
}

static void write_dump(const char *path, MINIDUMP_TYPE type) __attribute__((unused));
static void write_dump(const char *path, MINIDUMP_TYPE type)
{
    HANDLE f = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    BOOL ok = MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), f, type, NULL, NULL, NULL);
    LARGE_INTEGER size = {0};
    GetFileSizeEx(f, &size);
    CloseHandle(f);
    const char *b = strrchr(path, '\\');
    logf_("  %s: %s, %.1f MB", b ? b + 1 : path, ok ? "saved" : "failed", size.QuadPart / 1048576.0);
}

/* the folders in captures, oldest first (their names sort by time) */
static int list_snapshots(const char *root, char names[][64], int most)
{
    char pat[MAX_PATH];
    snprintf(pat, sizeof pat, "%s\\*", root);
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pat, &fd);
    int n = 0;
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == '.' || n >= most) continue;
        lstrcpynA(names[n++], fd.cFileName, 64);
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    for (int i = 1; i < n; i++)   /* insertion sort: a few dozen at most */
        for (int k = i; k > 0 && strcmp(names[k - 1], names[k]) > 0; k--) {
            char t[64];
            memcpy(t, names[k], 64); memcpy(names[k], names[k - 1], 64); memcpy(names[k - 1], t, 64);
        }
    return n;
}

/* the oldest snapshots go past 8; the full memory (hundreds of MB) is kept in the newest two only */
static void prune(const char *root)
{
    static char names[256][64];
    int n = list_snapshots(root, names, 256);
    for (int i = 0; i < n; i++) {
        char p[MAX_PATH];
        if (i + 8 < n) {   /* the whole folder */
            char pat[MAX_PATH];
            snprintf(pat, sizeof pat, "%s\\%s\\*", root, names[i]);
            WIN32_FIND_DATAA fd;
            HANDLE h = FindFirstFileA(pat, &fd);
            if (h != INVALID_HANDLE_VALUE) {
                do {
                    if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
                    snprintf(p, sizeof p, "%s\\%s\\%s", root, names[i], fd.cFileName);
                    DeleteFileA(p);
                } while (FindNextFileA(h, &fd));
                FindClose(h);
            }
            snprintf(p, sizeof p, "%s\\%s", root, names[i]);
            RemoveDirectoryA(p);
        } else if (i + 2 < n) {
            snprintf(p, sizeof p, "%s\\%s\\memory (full).dmp", root, names[i]);
            DeleteFileA(p);
        }
    }
}

void snap_take(IDirect3DDevice9 *dev, HWND wnd)
{
    static DWORD last;
    static int count;
    DWORD now = GetTickCount();
    if (last && now - last < 1000) return;   /* a held or doubled key: one snapshot */
    last = now;

    char root[MAX_PATH], dir[MAX_PATH], p[MAX_PATH];
    path_in_dir(root, "ROTKFix");
    CreateDirectoryA(root, NULL);
    lstrcatA(root, "\\captures");
    CreateDirectoryA(root, NULL);
    SYSTEMTIME t;
    GetLocalTime(&t);
    snprintf(dir, sizeof dir, "%s\\%04u-%02u-%02u %02u%02u%02u_%03u", root, t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute,
             t.wSecond, t.wMilliseconds);
    CreateDirectoryA(dir, NULL);

    logf_("==== snapshot %d (\\ pressed) ====", ++count);
    /* the frame as shown, in the folder and (as before) in Screenshots */
    snprintf(p, sizeof p, "%s\\screenshot.png", dir);
    shot_take_to(dev, p);
    shot_take_to(dev, NULL);
    int before = shot_save_recent(dev, dir);
    logf_("  the last %d seconds as %d small pictures (before_*.png)", (before + 1) / 2, before);

    /* settings */
    char ini[MAX_PATH];
    path_in_dir(ini, "ROTKFix.ini");
    snprintf(p, sizeof p, "%s\\ROTKFix.ini", dir);
    CopyFileA(ini, p, FALSE);
    path_in_dir(ini, "dxvk.conf");
    snprintf(p, sizeof p, "%s\\dxvk.conf", dir);
    CopyFileA(ini, p, FALSE);

    /* where the game is */
    RECT rc = {0};
    if (wnd) GetClientRect(wnd, &rc);
    logf_("  ROTK Fix " ROTKFIX_VERSION "; window %ldx%ld%s%s; %s", rc.right - rc.left, rc.bottom - rc.top,
          graphics_is_windowed() ? " (windowed)" : "", graphics_movie_playing() ? "; a movie is playing" : "",
          g_inMenuLevel ? "in the menus" : "in a level");

    /* frame times: a summary of the last 10 seconds, each frame in frame times.csv */
    {
        unsigned kept = g_ftN < FT_N ? g_ftN : FT_N;
        static float all[FT_N], last10[FT_N];
        for (unsigned i = 0; i < kept; i++) all[i] = g_ft[(g_ftN - kept + i) % FT_N];
        double back = 0;
        unsigned from = kept;
        while (from > 0 && back < 10000.0) back += all[--from];
        unsigned n = kept - from;
        if (n) {
            memcpy(last10, all + from, n * sizeof(float));
            qsort(last10, n, sizeof(float), cmp_float);
            double avg = back / n;
            int hitches = 0;
            for (unsigned i = from; i < kept; i++) hitches += all[i] > avg * 2 && all[i] > 20.0f;
            unsigned k = (unsigned)(n * 0.99);
            if (k >= n) k = n - 1;
            logf_("  frame times, last %.1f s: %u frames, average %.2f ms (%.0f fps), fastest %.2f, slowest %.2f, 1%% "
                  "slowest over %.2f ms, %d hitches (over twice the average)",
                  back / 1000.0, n, avg, avg > 0 ? 1000.0 / avg : 0.0, last10[0], last10[n - 1], last10[k], hitches);
        }
        snprintf(p, sizeof p, "%s\\frame times.csv", dir);
        FILE *f = fopen(p, "w");
        if (f) {
            fputs("frame,ms\n", f);
            for (unsigned i = 0; i < kept; i++) fprintf(f, "%u,%.3f\n", i, all[i]);
            fclose(f);
        }
    }

    /* the last files opened (the level, the menu, a movie) */
    rf_lock();
    unsigned rk = g_rfN < RF_N ? g_rfN : RF_N;
    logf_("  the last %u files the game opened (oldest first):", rk);
    for (unsigned i = 0; i < rk; i++) logf_("    %s", g_rf[(g_rfN - rk + i) % RF_N]);
    LeaveCriticalSection(&g_rfLock);

    input_log_snapshot();
    sound_log_snapshot();

    /* No dumps of the program here: written from inside the running game they can hang it (a thread they stop can
     * hold a lock they need), and its full memory would be hundreds of MB on the render thread (review of 1.9.7).
     * A crash still leaves its own crash file. */
    prune(root);

    logf_("  saved to %s", dir);
    logf_("==== snapshot %d: the next frames are logged in full ====", count);
    /* the next 3 frames in full, and their text draws (#61) */
    {
        extern volatile LONG g_textLog;
        g_textLog = 1;
    }
    if (g_detailWas < 0) g_detailWas = g_detailLog;
    g_detailLog = 1;
    g_snapFrames = 3;
    RF_ShowNotification("Snapshot saved", "Screenshot, the last seconds and diagnostics");
}

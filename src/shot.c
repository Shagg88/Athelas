/*
 * ROTK Fix - screenshots
 *
 * Print Screen (or \) saves the finished frame - after brightness and
 * sharpening, before any overlay is drawn on top - as a PNG in the game
 * folder's Screenshots subfolder. The PNG is written on a background thread
 * so the game does not hitch.
 *
 * PNG encoding: stb_image_write by Sean Barrett (public domain / MIT).
 */
#define CINTERFACE
#include "rotkfix.h"
#include <d3d9.h>
#include <stdio.h>
#include <stdlib.h>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#include "third_party/stb_image_write.h"
#pragma GCC diagnostic pop

static IDirect3DSurface9 *g_shotRT;    /* plain (non-MSAA) copy of the back buffer */
static IDirect3DSurface9 *g_shotSys;   /* system-memory copy we can read */
static UINT g_shotW, g_shotH;
static D3DFORMAT g_shotFmt;

typedef struct { BYTE *rgb; UINT w, h; char path[MAX_PATH]; } ShotJob;

static DWORD WINAPI shot_writer(LPVOID p)
{
    ShotJob *j = (ShotJob *)p;
    int ok = stbi_write_png(j->path, (int)j->w, (int)j->h, 3, j->rgb, (int)j->w * 3);
    logf_("screenshot: %s %s", ok ? "saved" : "could not save", j->path);
    free(j->rgb);
    free(j);
    return 0;
}

static void recent_release(void);
void shot_release(void)
{
    recent_release();
    if (g_shotRT) { IDirect3DSurface9_Release(g_shotRT); g_shotRT = NULL; }
    if (g_shotSys) { IDirect3DSurface9_Release(g_shotSys); g_shotSys = NULL; }
}

void shot_take_to(IDirect3DDevice9 *dev, const char *path);
void shot_take(IDirect3DDevice9 *dev) { shot_take_to(dev, NULL); }

/* path: where the PNG goes (the snapshot's folder), or NULL for the Screenshots folder */
void shot_take_to(IDirect3DDevice9 *dev, const char *path)
{
    IDirect3DSurface9 *bb = NULL;
    if (FAILED(IDirect3DDevice9_GetBackBuffer(dev, 0, 0, D3DBACKBUFFER_TYPE_MONO, &bb))) return;
    D3DSURFACE_DESC d;
    IDirect3DSurface9_GetDesc(bb, &d);
    if (d.Format != D3DFMT_X8R8G8B8 && d.Format != D3DFMT_A8R8G8B8) {
        logf_("screenshot: unsupported back buffer format %d", (int)d.Format);
        IDirect3DSurface9_Release(bb);
        return;
    }
    if (g_shotRT && (g_shotW != d.Width || g_shotH != d.Height || g_shotFmt != d.Format)) shot_release();
    if (!g_shotRT) {
        if (FAILED(IDirect3DDevice9_CreateRenderTarget(dev, d.Width, d.Height, d.Format, D3DMULTISAMPLE_NONE, 0, FALSE, &g_shotRT, NULL)) ||
            FAILED(IDirect3DDevice9_CreateOffscreenPlainSurface(dev, d.Width, d.Height, d.Format, D3DPOOL_SYSTEMMEM, &g_shotSys, NULL))) {
            logf_("screenshot: could not create the capture surfaces");
            shot_release();
            IDirect3DSurface9_Release(bb);
            return;
        }
        g_shotW = d.Width; g_shotH = d.Height; g_shotFmt = d.Format;
    }
    HRESULT hr = IDirect3DDevice9_StretchRect(dev, bb, NULL, g_shotRT, NULL, D3DTEXF_NONE);
    if (SUCCEEDED(hr)) hr = IDirect3DDevice9_GetRenderTargetData(dev, g_shotRT, g_shotSys);
    IDirect3DSurface9_Release(bb);
    if (FAILED(hr)) { logf_("screenshot: could not read the frame (%#lx)", (unsigned long)hr); return; }

    D3DLOCKED_RECT lr;
    if (FAILED(IDirect3DSurface9_LockRect(g_shotSys, &lr, NULL, D3DLOCK_READONLY))) return;
    ShotJob *j = (ShotJob *)calloc(1, sizeof *j);
    BYTE *rgb = j ? (BYTE *)malloc((size_t)d.Width * d.Height * 3) : NULL;
    if (!rgb) { free(j); IDirect3DSurface9_UnlockRect(g_shotSys); return; }
    for (UINT y = 0; y < d.Height; y++) {
        const BYTE *s = (const BYTE *)lr.pBits + (size_t)y * lr.Pitch;
        BYTE *o = rgb + (size_t)y * d.Width * 3;
        for (UINT x = 0; x < d.Width; x++, s += 4, o += 3) { o[0] = s[2]; o[1] = s[1]; o[2] = s[0]; }
    }
    IDirect3DSurface9_UnlockRect(g_shotSys);

    if (path) lstrcpynA(j->path, path, sizeof j->path);
    else {
        char dir[MAX_PATH];
        path_in_dir(dir, "Screenshots");
        CreateDirectoryA(dir, NULL);
        SYSTEMTIME t;
        GetLocalTime(&t);
        snprintf(j->path, sizeof j->path, "%s\\ROTK_%04u-%02u-%02u_%02u-%02u-%02u_%03u.png", dir,
                 t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    }
    j->rgb = rgb; j->w = d.Width; j->h = d.Height;
    HANDLE th = CreateThread(NULL, 0, shot_writer, j, 0, NULL);
    if (th) CloseHandle(th); else shot_writer(j);
}

/* ---- the snapshot's last seconds (\\, snap.c): a small copy of the frame every half second, the last 20 kept on the
 * GPU (a copy on the GPU only: nothing waits for it), read back only when a snapshot is taken */
#define RECENT_N 20
static IDirect3DSurface9 *g_recent[RECENT_N];
static DWORD g_recentAt[RECENT_N];
static UINT g_recentW, g_recentH;
static int g_recentNext, g_recentCount;
static DWORD g_recentLast;

static void recent_release(void)
{
    for (int i = 0; i < RECENT_N; i++)
        if (g_recent[i]) { IDirect3DSurface9_Release(g_recent[i]); g_recent[i] = NULL; }
    g_recentNext = g_recentCount = 0;
}

void shot_keep_recent(IDirect3DDevice9 *dev)
{
    DWORD now = GetTickCount();
    if (now - g_recentLast < 500) return;
    g_recentLast = now;
    IDirect3DSurface9 *bb = NULL;
    if (FAILED(IDirect3DDevice9_GetBackBuffer(dev, 0, 0, D3DBACKBUFFER_TYPE_MONO, &bb))) return;
    D3DSURFACE_DESC d;
    IDirect3DSurface9_GetDesc(bb, &d);
    UINT h = d.Height > 360 ? 360 : d.Height, w = d.Height ? (UINT)((unsigned long long)d.Width * h / d.Height) : d.Width;
    if (w != g_recentW || h != g_recentH) { recent_release(); g_recentW = w; g_recentH = h; }
    IDirect3DSurface9 **slot = &g_recent[g_recentNext];
    if (!*slot && FAILED(IDirect3DDevice9_CreateRenderTarget(dev, w, h, D3DFMT_X8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, slot, NULL)))
        *slot = NULL;
    if (*slot && SUCCEEDED(IDirect3DDevice9_StretchRect(dev, bb, NULL, *slot, NULL, D3DTEXF_LINEAR))) {
        g_recentAt[g_recentNext] = now;
        g_recentNext = (g_recentNext + 1) % RECENT_N;
        if (g_recentCount < RECENT_N) g_recentCount++;
    }
    IDirect3DSurface9_Release(bb);
}

/* each kept picture into dir as before_NN (x.x s before).png, oldest first */
int shot_save_recent(IDirect3DDevice9 *dev, const char *dir)
{
    if (!g_recentCount) return 0;
    IDirect3DSurface9 *sys = NULL;
    if (FAILED(IDirect3DDevice9_CreateOffscreenPlainSurface(dev, g_recentW, g_recentH, D3DFMT_X8R8G8B8, D3DPOOL_SYSTEMMEM, &sys, NULL)))
        return 0;
    DWORD now = GetTickCount();
    int saved = 0;
    for (int k = 0; k < g_recentCount; k++) {
        int i = (g_recentNext - g_recentCount + k + RECENT_N) % RECENT_N;
        if (!g_recent[i] || FAILED(IDirect3DDevice9_GetRenderTargetData(dev, g_recent[i], sys))) continue;
        D3DLOCKED_RECT lr;
        if (FAILED(IDirect3DSurface9_LockRect(sys, &lr, NULL, D3DLOCK_READONLY))) continue;
        ShotJob *j = (ShotJob *)calloc(1, sizeof *j);
        BYTE *rgb = j ? (BYTE *)malloc((size_t)g_recentW * g_recentH * 3) : NULL;
        if (!rgb) { free(j); IDirect3DSurface9_UnlockRect(sys); break; }
        for (UINT y = 0; y < g_recentH; y++) {
            const BYTE *s = (const BYTE *)lr.pBits + (size_t)y * lr.Pitch;
            BYTE *o = rgb + (size_t)y * g_recentW * 3;
            for (UINT x = 0; x < g_recentW; x++, s += 4, o += 3) { o[0] = s[2]; o[1] = s[1]; o[2] = s[0]; }
        }
        IDirect3DSurface9_UnlockRect(sys);
        snprintf(j->path, sizeof j->path, "%s\\before_%02d (%.1f s before).png", dir, ++saved, (now - g_recentAt[i]) / 1000.0);
        j->rgb = rgb; j->w = g_recentW; j->h = g_recentH;
        shot_writer(j);   /* (here: the snapshot may stutter) */
    }
    IDirect3DSurface9_Release(sys);
    return saved;
}

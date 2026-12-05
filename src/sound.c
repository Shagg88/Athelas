/*
 * ROTK Fix - 3D sound and EAX reverb
 *
 * The game's sound uses DirectSound 3D with Creative EAX: it loads eax.dll and
 * calls EAXDirectSoundCreate8. Windows has had no hardware DirectSound 3D or
 * EAX since Vista, so on a modern PC the game loses its environmental reverb
 * and much of its 3D positioning. DSOAL (LGPL) implements DirectSound 3D and
 * EAX in software on top of OpenAL Soft (LGPL), with optional HRTF for
 * headphones.
 *
 * eax.dll creates DirectSound through COM, which always loads Windows' own
 * dsound.dll, so DSOAL can't simply be dropped next to the game. Instead the
 * game's GetProcAddress (import slot in rotk.exe) is wrapped: when it asks
 * eax.dll for EAXDirectSoundCreate8, it gets ROTK Fix's version, which makes
 * the DirectSound object with DSOAL from ROTKFix\sound. If DSOAL can't load,
 * the game's own eax.dll is used as before.
 */
#include "rotkfix.h"
#include <stdio.h>
#include <string.h>

#define ADDR_IAT_GETPROCADDRESS 0x005351A4u   /* rotk.exe import slot */

enum { SOUND_OFF, SOUND_SPEAKERS, SOUND_HEADPHONES };
static int g_soundMode = SOUND_SPEAKERS;

typedef FARPROC (WINAPI *GetProcAddress_t)(HMODULE, LPCSTR);
typedef HRESULT (WINAPI *DSCreate8_t)(const GUID *, void **, void *);
static GetProcAddress_t g_realGetProcAddress;
static DSCreate8_t      g_gameEaxCreate;      /* eax.dll's EAXDirectSoundCreate8 */
static DSCreate8_t      g_dsoalCreate;        /* DSOAL's DirectSoundCreate8 */
static int              g_dsoalTried;
static int              g_needEaxExport;      /* disc exe: hook eax.dll's export table */

void sound_load_settings(const char *ini)
{
    char v[32];
    GetPrivateProfileStringA("Sound", "Mode", "speakers", v, sizeof v, ini);
    g_soundMode = !lstrcmpiA(v, "off") ? SOUND_OFF : !lstrcmpiA(v, "headphones") ? SOUND_HEADPHONES : SOUND_SPEAKERS;
}

static void write_alsoft_ini(const char *dir)
{
    char p[MAX_PATH];
    snprintf(p, sizeof p, "%s\\alsoft.ini", dir);
    FILE *f = fopen(p, "w");
    if (!f) return;
    fputs("# Written by ROTK Fix at every launch from ROTKFix.ini ([Sound] Mode) - edit that instead.\n[general]\n", f);
    if (g_soundMode == SOUND_HEADPHONES)
        fputs("channels = stereo\nstereo-mode = headphones\nstereo-encoding = hrtf\n", f);
    else
        fputs("stereo-mode = speakers\n", f);
    fclose(f);
    SetEnvironmentVariableA("ALSOFT_CONF", p);
}

static int load_dsoal(void)
{
    if (g_dsoalTried) return g_dsoalCreate != NULL;
    g_dsoalTried = 1;
    char dir[MAX_PATH], drv[MAX_PATH], ds[MAX_PATH];
    snprintf(dir, sizeof dir, "%s\\ROTKFix\\sound", g_dir);
    snprintf(drv, sizeof drv, "%s\\dsoal-aldrv.dll", dir);
    snprintf(ds, sizeof ds, "%s\\dsound.dll", dir);
    if (GetFileAttributesA(ds) == INVALID_FILE_ATTRIBUTES) { logf_("sound: ROTKFix\\sound\\dsound.dll not found; using the game's own sound"); return 0; }
    write_alsoft_ini(dir);
    /* DSOAL loads its OpenAL driver by name ("dsoal-aldrv.dll"); loading it
     * first from our folder makes that name resolve to this copy. */
    HMODULE hd = LoadLibraryExA(drv, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
    HMODULE hs = hd ? LoadLibraryExA(ds, NULL, LOAD_WITH_ALTERED_SEARCH_PATH) : NULL;
    if (!hd || !hs) {
        DWORD e = GetLastError();
        logf_("sound: could not load DSOAL (error %lu)%s; using the game's own sound", e,
              e == ERROR_MOD_NOT_FOUND ? " - the Microsoft Visual C++ 2015-2022 x86 runtime may be missing" : "");
        return 0;
    }
    g_dsoalCreate = (DSCreate8_t)(void *)GetProcAddress(hs, "DirectSoundCreate8");   /* our own import, never hooked */
    if (!g_dsoalCreate) logf_("sound: DSOAL has no DirectSoundCreate8; using the game's own sound");
    return g_dsoalCreate != NULL;
}

static HRESULT WINAPI rf_EAXDirectSoundCreate8(const GUID *dev, void **out, void *outer)
{
    if (load_dsoal()) {
        HRESULT hr = g_dsoalCreate(dev, out, outer);
        if (SUCCEEDED(hr)) {
            logf_("sound: DirectSound 3D and EAX through DSOAL / OpenAL Soft (%s)",
                  g_soundMode == SOUND_HEADPHONES ? "headphones, HRTF" : "speakers");
            return hr;
        }
        logf_("sound: DSOAL could not start (%#lx); using the game's own sound", (unsigned long)hr);
    }
    return g_gameEaxCreate ? g_gameEaxCreate(dev, out, outer) : E_FAIL;
}

static FARPROC WINAPI rf_GetProcAddress(HMODULE m, LPCSTR name)
{
    FARPROC p = g_realGetProcAddress(m, name);
    if (p && (DWORD_PTR)name > 0xFFFF && !strcmp(name, "EAXDirectSoundCreate8") && g_soundMode != SOUND_OFF) {
        g_gameEaxCreate = (DSCreate8_t)(void *)p;
        return (FARPROC)(void *)rf_EAXDirectSoundCreate8;
    }
    return p;
}

void sound_patch(void)
{
    if (g_soundMode == SOUND_OFF) { logf_("sound: [Sound] Mode=off, the game's own sound"); return; }
    void **slot = (void **)ADDR_IAT_GETPROCADDRESS;
    HMODULE k32 = GetModuleHandleA("kernel32.dll");
    void *real = (void *)GetProcAddress(k32, "GetProcAddress");
    HMODULE owner = NULL;
    if (!readable(slot, sizeof *slot) || !*slot ||
        !GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)*slot, &owner) ||
        (*slot != real && *slot != (void *)GetProcAddress(GetModuleHandleA("kernelbase.dll") ? GetModuleHandleA("kernelbase.dll") : k32, "GetProcAddress"))) {
        /* (only GetProcAddress itself: another kernel32 function in that slot means a differently laid-out exe) */
        /* the original disc exe: SafeDisc routes the game's imports through
         * its own code. Hook eax.dll's export instead, once graphics start
         * (sound_late_patch): the game looks the function up after that. */
        g_needEaxExport = 1;
        logf_("sound: disc version - 3D sound attaches when the game starts");
        return;
    }
    g_realGetProcAddress = (GetProcAddress_t)*slot;
    void *hook = (void *)rf_GetProcAddress;
    if (write_code(slot, &hook, sizeof hook)) logf_("sound: ready to restore 3D sound and EAX (%s)", g_soundMode == SOUND_HEADPHONES ? "headphones" : "speakers");
}

/* Disc exe: send eax.dll's EAXDirectSoundCreate8 to our function. The game
 * looks the function up through SafeDisc's import code, so the address it
 * gets must stay inside eax.dll: the function's first instruction becomes a
 * jump to us, and a small trampoline runs the original for the fallback.
 * The game loads "<game folder>\\eax.dll" by full path, so loading the same
 * path here gives the same module; our reference keeps it loaded. Called
 * from Direct3DCreate8 (not under the loader lock), before the game's sound
 * starts. */
void sound_late_patch(void)
{
    static int done;
    if (!g_needEaxExport || done) return;
    done = 1;
    char p[MAX_PATH];
    path_in_dir(p, "eax.dll");
    HMODULE m = LoadLibraryA(p);
    BYTE *fn = m ? (BYTE *)(void *)GetProcAddress(m, "EAXDirectSoundCreate8") : NULL;
    /* Creative's eax.dll: mov eax,[esp+0Ch] (4 bytes); push ebp (1 byte) */
    static const BYTE prologue[5] = { 0x8B, 0x44, 0x24, 0x0C, 0x55 };
    if (!fn || !readable(fn, 5) || memcmp(fn, prologue, 5)) {
        logf_("sound: eax.dll not recognised; using the game's own sound");
        return;
    }
    BYTE *tr = (BYTE *)VirtualAlloc(NULL, 16, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!tr) return;
    memcpy(tr, prologue, 5);                                      /* original first instructions */
    tr[5] = 0xE9;                                                 /* jmp back into eax.dll */
    *(LONG *)(tr + 6) = (LONG)((DWORD_PTR)(fn + 5) - ((DWORD_PTR)tr + 10));
    DWORD old;
    VirtualProtect(tr, 16, PAGE_EXECUTE_READ, &old);
    FlushInstructionCache(GetCurrentProcess(), tr, 16);
    g_gameEaxCreate = (DSCreate8_t)(void *)tr;
    if (!g_realGetProcAddress)   /* load_dsoal looks DSOAL up with it */
        g_realGetProcAddress = (GetProcAddress_t)(void *)GetProcAddress(GetModuleHandleA("kernel32.dll"), "GetProcAddress");
    BYTE jmp[5] = { 0xE9, 0, 0, 0, 0 };
    *(LONG *)(jmp + 1) = (LONG)((DWORD_PTR)&rf_EAXDirectSoundCreate8 - ((DWORD_PTR)fn + 5));
    if (write_code(fn, jmp, 5))
        logf_("sound: ready to restore 3D sound and EAX (%s; disc version)", g_soundMode == SOUND_HEADPHONES ? "headphones" : "speakers");
}

/* #78: with real DirectSound a game's sounds go quiet while its window isn't in front (no global-focus buffers);
 * DSOAL keeps playing, so minimized, the music's last streamed piece played on and on as a short loop. While the
 * window is minimized, this process's sound session in Windows is muted, and unmuted when it comes back (only if
 * we muted it: a mute the player set in the Volume mixer stays). */
#define COBJMACROS
#include <initguid.h>
#include <mmdeviceapi.h>
#include <audiopolicy.h>
/* looked up fresh each time (a minimize or restore): the default device may have changed since (headphones) */
static ISimpleAudioVolume *session_volume(void)
{
    static int com;
    ISimpleAudioVolume *vol = NULL;
    if (!com) {
        /* first called at a minimize, long after the game has set COM up on this thread itself: then this is
         * S_FALSE (same kind) or RPC_E_CHANGED_MODE (the game chose multithreaded), and either way COM is ready and
         * nothing of the game's changes. Only if the game never set it up does this one stay, as STA. */
        HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
        if (hr != S_OK && hr != S_FALSE && hr != RPC_E_CHANGED_MODE) logf_("sound: COM not available (%08lx)", (unsigned long)hr);
        com = 1;
    }
    IMMDeviceEnumerator *en = NULL;
    IMMDevice *dev = NULL;
    IAudioSessionManager *mgr = NULL;
    if (SUCCEEDED(CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator, (void **)&en)) &&
        SUCCEEDED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(en, eRender, eConsole, &dev)) &&
        SUCCEEDED(IMMDevice_Activate(dev, &IID_IAudioSessionManager, CLSCTX_ALL, NULL, (void **)&mgr)))
        IAudioSessionManager_GetSimpleAudioVolume(mgr, NULL, FALSE, &vol);
    if (mgr) IAudioSessionManager_Release(mgr);
    if (dev) IMMDevice_Release(dev);
    if (en) IMMDeviceEnumerator_Release(en);
    static int logged;
    if (!logged++) logf_("sound: %s", vol ? "the game's sound is muted while it's minimized (#78)" : "Windows' sound session not found: no mute when minimized");
    return vol;
}
static volatile LONG g_muted_by_us;
static ISimpleAudioVolume *g_muted_vol;   /* the session we muted: the unmute goes to it, even if the device changed */
static void muted_note(char *out) { path_in_dir(out, "ROTKFix.muted"); }   /* beside ROTKFix.dll, whatever "Start in" is */
void sound_minimized(int minimized)
{
    char note[MAX_PATH];
    muted_note(note);
    if (minimized) {
        if (g_muted_by_us) return;
        ISimpleAudioVolume *v = session_volume();
        if (!v) return;
        BOOL m = FALSE;
        if (SUCCEEDED(ISimpleAudioVolume_GetMute(v, &m)) && !m) {
            /* a note beside the game first, in case it ends while minimized: the next start undoes the mute. No note
             * (the folder can't be written), no mute: Windows would remember it with nothing to undo it (review) */
            HANDLE f = CreateFileA(note, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
            if (f != INVALID_HANDLE_VALUE) {
                CloseHandle(f);
                if (SUCCEEDED(ISimpleAudioVolume_SetMute(v, TRUE, NULL))) {
                    g_muted_by_us = 1;
                    g_muted_vol = v;   /* kept until the restore */
                    return;
                }
                DeleteFileA(note);
            }
        }
        ISimpleAudioVolume_Release(v);
    } else if (g_muted_by_us) {
        ISimpleAudioVolume *v = g_muted_vol ? g_muted_vol : session_volume();
        int undone = 0;
        if (v) { undone = SUCCEEDED(ISimpleAudioVolume_SetMute(v, FALSE, NULL)); ISimpleAudioVolume_Release(v); }
        if (!undone && g_muted_vol && (v = session_volume()) != NULL) {   /* the device went away meanwhile: the session there is now */
            undone = SUCCEEDED(ISimpleAudioVolume_SetMute(v, FALSE, NULL));
            ISimpleAudioVolume_Release(v);
        }
        g_muted_vol = NULL;
        g_muted_by_us = 0;
        if (undone) DeleteFileA(note);   /* else it stays: the next start tries again */
    }
}
/* the game ended while minimized last time (closed from the taskbar, a crash): Windows remembers a program's mute,
 * so the first frame of this run undoes the one we set (only ours: the note says so) */
void sound_unmute_left_over(void)
{
    char note[MAX_PATH];
    muted_note(note);
    if (GetFileAttributesA(note) == INVALID_FILE_ATTRIBUTES) return;
    g_muted_by_us = 1;
    sound_minimized(0);
    logf_(g_muted_by_us ? "sound: still muted from last time (the game had ended while minimized); will try again"
                        : "sound: unmuted (the game had ended while minimized)");
}

/* the snapshot (\, snap.c): how the game's sound is made and where it goes (#92, #90, #30, #116) */
#include <audioclient.h>
#include <propsys.h>
void sound_log_snapshot(void)
{
    static const GUID iid_client = {0x1CB9AD4C, 0xDBFA, 0x4c32, {0xB1, 0x78, 0xC2, 0xF5, 0x68, 0xA7, 0x03, 0xB2}};
    static const PROPERTYKEY name_key = {{0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 14};
    logf_("  sound: mode %s; %s%s", g_soundMode == SOUND_OFF ? "off (the game's own)" : g_soundMode == SOUND_HEADPHONES ? "headphones" : "speakers",
          g_dsoalCreate ? "DSOAL (3D sound and EAX restored)" : g_dsoalTried ? "DSOAL failed to load, the game's own sound" : "DSOAL not started",
          g_muted_by_us ? "; muted by ROTK Fix while minimized" : "");
    ISimpleAudioVolume *v = session_volume();
    if (v) {
        float level = 0; BOOL mute = FALSE;
        ISimpleAudioVolume_GetMasterVolume(v, &level);
        ISimpleAudioVolume_GetMute(v, &mute);
        logf_("    Windows' volume for the game: %.0f%%%s", level * 100.0, mute ? ", muted" : "");
        ISimpleAudioVolume_Release(v);
    }
    IMMDeviceEnumerator *en = NULL;
    IMMDevice *dev = NULL;
    if (SUCCEEDED(CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator, (void **)&en)) &&
        SUCCEEDED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(en, eRender, eConsole, &dev))) {
        char name[256] = "?";
        IPropertyStore *ps = NULL;
        if (SUCCEEDED(IMMDevice_OpenPropertyStore(dev, STGM_READ, &ps))) {
            PROPVARIANT pv;
            PropVariantInit(&pv);
            if (SUCCEEDED(IPropertyStore_GetValue(ps, &name_key, &pv)) && pv.vt == VT_LPWSTR && pv.pwszVal)
                WideCharToMultiByte(CP_UTF8, 0, pv.pwszVal, -1, name, sizeof name, NULL, NULL);
            PropVariantClear(&pv);
            IPropertyStore_Release(ps);
        }
        IAudioClient *ac = NULL;
        WAVEFORMATEX *wf = NULL;
        if (SUCCEEDED(IMMDevice_Activate(dev, &iid_client, CLSCTX_ALL, NULL, (void **)&ac)) &&
            SUCCEEDED(IAudioClient_GetMixFormat(ac, &wf)) && wf)
            logf_("    Windows' sound device: %s, %u channels at %lu Hz", name, wf->nChannels, (unsigned long)wf->nSamplesPerSec);
        else
            logf_("    Windows' sound device: %s", name);
        if (wf) CoTaskMemFree(wf);
        if (ac) IAudioClient_Release(ac);
    } else {
        logf_("    no Windows sound device");
    }
    if (dev) IMMDevice_Release(dev);
    if (en) IMMDeviceEnumerator_Release(en);
}

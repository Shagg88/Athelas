// Athelas - the Xbox ports: finding each port's program, its settings file, starting it, and a game closing.
#include "app.h"

#include <functional>
#include <windows.h>
#include <tlhelp32.h>

// ---------------------------------------------------------------------------
// The Two Towers (Xbox), played through its PC port, TwoTowers.exe.
// The port is where the player pointed to it (remembered in ROTKFix\ports.ini), or
// else next to the launcher (TwoTowers\TwoTowers.exe). Its settings, texture
// packs and log live in ROTKFix\TwoTowers next to the launcher.

// The Xbox ports keep their settings, saves, logs and texture packs in their own folders beside Athelas
// (TT-Xbox, ROTK-Xbox). Earlier test builds kept them in ROTKFix\TwoTowers and ROTKFix\ROTKXbox: those are
// carried over once, when the new folder has no settings yet.
std::string port_data_dir(const char *dir, const char *oldDir)
{
    std::string d = exe_dir() + "\\" + dir;
    if (!oldDir) return d;   // a port that had no test builds before
    std::string old = exe_dir() + "\\ROTKFix\\" + oldDir;
    static bool moved[2];
    bool &done = moved[dir[1] == 'T' ? 0 : 1];   // "TT-Xbox" / "ROTK-Xbox"
    if (!done) {
        done = true;
        bool fresh = GetFileAttributesA((d + "\\settings.toml").c_str()) == INVALID_FILE_ATTRIBUTES;
        if (fresh && GetFileAttributesA(old.c_str()) != INVALID_FILE_ATTRIBUTES) copy_folder(old, d);
    }
    return d;
}

int g_ttWho = 0;                // App::ttWho, for the functions without the App

const TomlPortId &tp() { return k_tomlPorts[g_ttWho]; }

int tp_of(GameKind k) { return k == GK_FOTR_XBOX ? 1 : k == GK_ROTK_XBOX ? 2 : k == GK_TA_XBOX ? 3 : 0; }

bool tp_kind(GameKind k) { return k == GK_TT_XBOX || k == GK_FOTR_XBOX || k == GK_ROTK_XBOX || k == GK_TA_XBOX; }

// The tt fields hold this port's state from here on: the one there is parked in its place, this one taken out of its
void tp_use(App &a, int who)
{
    if (a.ttWho == who) return;
    int was = a.ttWho;
    std::swap(a.tt, a.ttPark[was]);
    std::swap(a.ttLooked, a.ttParkLooked[was]);
    std::swap(a.ttFile, a.ttParkFile[was]);
    std::swap(a.ttLoaded, a.ttParkLoaded[was]);
    std::swap(a.tt, a.ttPark[who]);
    std::swap(a.ttLooked, a.ttParkLooked[who]);
    std::swap(a.ttFile, a.ttParkFile[who]);
    std::swap(a.ttLoaded, a.ttParkLoaded[who]);
    a.ttWho = g_ttWho = who;
}

std::string tt_data_dir() { return port_data_dir(tp().dir, tp().oldDir); }

std::string tt_settings_path() { return tt_data_dir() + "\\settings.toml"; }

std::string tt_log_path() { return tt_data_dir() + "\\" + tp().log; }

std::string ports_ini() { return exe_dir() + "\\" ATHELAS_INI; }

// [Ports] in Athelas.ini, or the older ROTKFix\ports.ini
static std::string port_override(const char *key)
{
    char b[MAX_PATH * 2] = "";
    GetPrivateProfileStringA("Ports", key, "", b, sizeof b, ports_ini().c_str());
    if (!b[0]) GetPrivateProfileStringA("Ports", key, "", b, sizeof b, (exe_dir() + "\\ROTKFix\\ports.ini").c_str());
    return b;
}

static bool file_there(const std::string &p) { DWORD a = GetFileAttributesA(p.c_str()); return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY); }

// A Windows on ARM PC runs a port's ARM64 build (<name>-arm64.exe beside the x64 one) natively; the x64 build only
// through Windows' translation, far slower. The launcher is an x86 program, so it asks for the machine's own CPU.
bool native_arm64()
{
    static int v = -1;
    if (v < 0) {
        typedef BOOL(WINAPI * Wow64Process2)(HANDLE, USHORT *, USHORT *);
        Wow64Process2 f = (Wow64Process2)(void *)GetProcAddress(GetModuleHandleA("kernel32.dll"), "IsWow64Process2");
        USHORT process = 0, machine = 0;
        v = f && f(GetCurrentProcess(), &process, &machine) && machine == 0xAA64;   // IMAGE_FILE_MACHINE_ARM64
    }
    return v != 0;
}

// The ARM64 builds are this release's when Athelas's zip put them there: it carries ARM64.txt with its version.
// Otherwise (the regular zip was unpacked over an ARM install, as an update from 1.1.2 does) they are an older
// release's, and the x64 builds run until the ARM files are installed again (update_section offers it).
bool arm_files_current()
{
    std::string v;
    FILE *f = fopen((exe_dir() + "\\ARM64.txt").c_str(), "rb");
    if (!f) return false;
    char b[64] = {};
    size_t n = fread(b, 1, sizeof b - 1, f);
    fclose(f);
    v.assign(b, n);
    while (!v.empty() && (v.back() == '\r' || v.back() == '\n' || v.back() == ' ')) v.pop_back();
    return v == LAUNCHER_VERSION;
}

static std::string arm64_twin(const std::string &exe)
{
    if (!native_arm64() || exe.size() < 4) return exe;
    std::string t = exe.substr(0, exe.size() - 4) + "-arm64.exe";
    // (one the launcher built on this PC from the ARM64 kit carries its .build stamp)
    return file_there(t) && (arm_files_current() || file_there(t + ".build")) ? t : exe;
}

// The Return of the King on Xbox read the PC version's ROTKFix.ini up to Athelas 1.5. The first time its own page
// looks for the port, the port brings that file's values (and button layout) into its settings.toml and exits;
// [Xbox] ROTKSettingsImported in Athelas.ini says it's done. No PC game, or no ROTKFix.ini: nothing to bring.
static void rx_import(App &a)
{
    if (tp().kind != GK_ROTK_XBOX || a.tt.exe.empty()) return;
    if (GetPrivateProfileIntA("Xbox", "ROTKSettingsImported", 0, ports_ini().c_str())) return;
    std::string ini = a.dir.empty() ? std::string() : a.dir + "\\ROTKFix.ini";
    if (!ini.empty() && file_there(ini)) {
        SHCreateDirectoryExA(NULL, tt_data_dir().c_str(), NULL);
        std::string out, args = "--import-ini \"" + ini + "\" --config \"" + tt_settings_path() + "\" --log \"" +
                                tt_data_dir() + "\\rotkx-import.log\" --no-dialogs --launcher";
        if (!run_capture(a.tt.exe, args, out, 30000).ok()) return;   // tried again the next time
    }
    WritePrivateProfileStringA("Xbox", "ROTKSettingsImported", "1", ports_ini().c_str());
}

void tt_find(App &a)
{
    a.ttLooked = true;
    a.tt = Port();
    // [Ports] first (a program the player chose, e.g. a development build), then the TT-Xbox
    // folder next to the launcher (the release copy; TwoTowers in earlier test builds)
    std::string cand[3] = { port_override(tp().iniKey), exe_dir() + "\\" + tp().dir + "\\" + tp().exe,
                            tp().oldDir ? exe_dir() + "\\" + tp().oldDir + "\\" + tp().exe : std::string() };
    for (int i = 0; i < 3; i++)
        if (!cand[i].empty() && file_there(cand[i])) { a.tt.exe = i ? arm64_twin(cand[i]) : cand[i]; break; }
    if (a.tt.exe.empty()) return;
    rx_import(a);
    SHCreateDirectoryExA(NULL, tt_data_dir().c_str(), NULL);
    port_query(a.tt, tt_data_dir() + "\\port-query.log");
    // movies "fit" (the film filling the width) for a new settings file, as ROTK's MovieDisplay = auto; the port's
    // own default is the console's 4:3
    for (auto &ps : a.tt.settings)
        if (ps.section == "graphics" && ps.key == "movie_display") ps.def = "\"fit\"";
    // Frame rate is the player's own choice on the Display tab: only the Original preset
    // (the game as it was, 30 fps) sets it. Other presets are picture quality only, as in ROTK.
    for (auto &pr : a.tt.presets) {
        if (pr.name == "Original") continue;
        for (size_t i = 0; i < pr.values.size(); )
            if (pr.values[i].first == "graphics.fps") pr.values.erase(pr.values.begin() + i); else i++;
    }
    a.ttLoaded = false;
}

bool tt_ready(const App &a) { return !a.tt.exe.empty() && a.tt.err.empty() && !a.tt.settings.empty(); }

// The value of a setting: from the file, else its default
std::string tt_val(const App &a, const PortSetting &ps)
{
    std::string v = a.ttFile.get(ps.section, ps.key, ps.def);
    if (ps.type == "choice" && !ps.choices.empty()) {   // a choice the port no longer offers (an old "unlimited"): its default, as the port does
        std::string u = toml_unquote(v);
        for (auto &c : ps.choices) if (c == u) return v;
        return ps.def;
    }
    return v;
}

const PortSetting *tt_setting(const App &a, const char *sec, const char *key)
{
    for (auto &ps : a.tt.settings) if (ps.section == sec && ps.key == key) return &ps;
    return nullptr;
}

void tt_load_settings(App &a)
{
    a.ttLoaded = true;
    a.ttFile = PortSettingsFile();
    settings_file_load(tt_settings_path(), a.ttFile);   // missing: every setting at its default
}

bool tt_save(App &a)
{
    SHCreateDirectoryExA(NULL, tt_data_dir().c_str(), NULL);
    if (a.ttFile.unreadable) {   // read it now, or leave it alone: saving over it would reset every setting
        settings_file_load(tt_settings_path(), a.ttFile);
        if (a.ttFile.unreadable) {
            set_message(a, "Couldn't read " + tt_settings_path() + " (another program has it open), so it wasn't changed. Try again in a moment.", true);
            return false;
        }
    }
    tt_apply_refresh(a);   // fullscreen: the refresh rate that suits the frame rate, as ROTK does
    // the old frame limit is gone from the port: take it out of the file
    if (!tt_setting(a, "display", "fps_cap")) a.ttFile.remove("display", "fps_cap");
    // every setting is written, so the file is complete even before the first run
    for (auto &ps : a.tt.settings) a.ttFile.set(ps.section, ps.key, tt_val(a, ps));
    if (!settings_file_save(tt_settings_path(), a.ttFile)) { set_message(a, "Could not save " + tt_settings_path(), true); return false; }
    set_message(a, "Settings saved", false);
    return true;
}

// One saves folder for the four Xbox games (GitHub #117), "Xbox saves" beside Athelas, laid out as the console's hard
// disk: each game keeps its saves under E\UDATA\<its title ID>, so they share it as on an Xbox and a sync tool
// (RecompLauncher) needs one path. Earlier versions kept a hard disk per game (<game>\saves); those are moved in
// (xbox_saves_move), file by file, never over a file already there, and the old folder is then renamed, not deleted.
std::string xbox_saves_dir() { return exe_dir() + "\\Xbox saves"; }

static const char *title_id(int who)   // k_tomlPorts order: TT, Fellowship, ROTK, Third Age
{
    static const char *ids[] = { "45410010", "56550004", "4541003e", "4541005f" };
    return ids[who >= 0 && who < 4 ? who : 0];
}

// this game's own saves in the shared folder (the About page's Back up, Restore and Saves)
std::string tt_saves_dir() { return xbox_saves_dir() + "\\E\\UDATA\\" + title_id(g_ttWho); }

// The move into Xbox saves (review, 28 Nov): only the save data (E\UDATA and E\TDATA), one save at a time and each in
// one step (a folder renamed on the same disk: a save is never split between two places); a save the shared folder
// already has under that name stays where it was. The caches (C, X, Y, Z) aren't moved: they are per title now
// (Xbox saves\cache\<title ID>) and are made again. A folder that is a link (a sync tool's) is never emptied.
struct MoveTally { int moved = 0, kept = 0, failed = 0, links = 0; DWORD err = 0; };

static int count_files(const std::string &dir, long long &bytes)
{
    int n = 0;
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA((dir + "\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        std::string name = fd.cFileName;
        if (name == "." || name == "..") continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) n += count_files(dir + "\\" + name, bytes);
        else { n++; bytes += ((long long)fd.nFileSizeHigh << 32) | fd.nFileSizeLow; }
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    return n;
}

// two files the same, byte for byte (the cross-disk copy's check, to-do 1.9.5: count and size alone passed a copy
// with the same length and other contents)
static bool same_bytes(const std::string &a, const std::string &b)
{
    FILE *x = fopen(a.c_str(), "rb"), *y = fopen(b.c_str(), "rb");
    bool same = x && y;
    static char p[16384], q[16384];
    while (same) {
        size_t n = fread(p, 1, sizeof p, x), m = fread(q, 1, sizeof q, y);
        if (n != m || memcmp(p, q, n) || ferror(x) || ferror(y)) same = false;
        else if (n < sizeof p) { same = feof(x) && feof(y); break; }
    }
    if (x) fclose(x);
    if (y) fclose(y);
    return same;
}

// every file under a, compared with the same path under b; false at the first one missing, different or unreadable
static bool same_tree(const std::string &a, const std::string &b)
{
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA((a + "\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND;
    bool same = true;
    do {
        std::string name = fd.cFileName;
        if (name == "." || name == "..") continue;
        std::string x = a + "\\" + name, y = b + "\\" + name;
        same = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ? same_tree(x, y) : same_bytes(x, y);
    } while (same && FindNextFileA(h, &fd));
    if (same && GetLastError() != ERROR_NO_MORE_FILES) same = false;   // the listing stopped early
    FindClose(h);
    return same;
}

// a save folder onto another disk (Xbox saves made a link to one): copied under another name, checked file by file
// against the original, then given its name in one step; the old one stays in the renamed old folder
static bool copy_folder_across(const std::string &from, const std::string &to)
{
    // a name of its own per attempt, so two launchers never share a half-made copy
    char suffix[48];
    snprintf(suffix, sizeof suffix, ".copying-%lu-%llu", (unsigned long)GetCurrentProcessId(), (unsigned long long)GetTickCount64());
    std::string tmp = to + suffix;
    std::string f = from; f.push_back('\0');
    std::string t = tmp; t.push_back('\0');
    SHFILEOPSTRUCTA op; memset(&op, 0, sizeof op);
    op.wFunc = FO_COPY; op.pFrom = f.c_str(); op.pTo = t.c_str();
    op.fFlags = FOF_NOCONFIRMATION | FOF_NOCONFIRMMKDIR | FOF_NOERRORUI | FOF_SILENT;
    long long b1 = 0, b2 = 0;
    bool ok = SHFileOperationA(&op) == 0 && !op.fAnyOperationsAborted;
    ok = ok && count_files(from, b1) == count_files(tmp, b2) && b1 == b2 && same_tree(from, tmp) && same_tree(tmp, from) &&
         MoveFileA(tmp.c_str(), to.c_str());
    if (!ok && GetFileAttributesA(tmp.c_str()) != INVALID_FILE_ATTRIBUTES) {
        std::string d = tmp; d.push_back('\0');
        SHFILEOPSTRUCTA del; memset(&del, 0, sizeof del);
        del.wFunc = FO_DELETE; del.pFrom = d.c_str();
        del.fFlags = FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_SILENT;
        SHFileOperationA(&del);
    }
    return ok;
}

static bool is_link(const std::string &p)
{
    DWORD at = GetFileAttributesA(p.c_str());
    return at != INVALID_FILE_ATTRIBUTES && (at & FILE_ATTRIBUTE_REPARSE_POINT);
}

// A folder listing that ends before its last entry (access denied, a read error) is a failure, never "done": the old
// folder then stays under its name and is tried again, rather than being renamed with saves still unlisted in it
// (to-do 1.9.5). A folder that isn't there is nothing to move.
static void list_failed(MoveTally &n)
{
    DWORD e = GetLastError();
    if (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) return;
    n.failed++;
    n.err = e;
}

static void list_done(HANDLE h, MoveTally &n)
{
    DWORD e = GetLastError();
    FindClose(h);
    if (e != ERROR_NO_MORE_FILES) {
        n.failed++;
        n.err = e;
    }
}

// every entry of from (a title's folder: its saves are folders, its title pictures files) moved into to in one step
static void move_entries(const std::string &from, const std::string &to, MoveTally &n)
{
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA((from + "\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) { list_failed(n); return; }
    SHCreateDirectoryExA(NULL, to.c_str(), NULL);
    do {
        std::string name = fd.cFileName;
        if (name == "." || name == "..") continue;
        std::string f = from + "\\" + name, d = to + "\\" + name;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) { n.links++; continue; }
        bool dir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        if (GetFileAttributesA(d.c_str()) != INVALID_FILE_ATTRIBUTES) { n.kept++; continue; }   // there already: that one stays
        if (MoveFileExA(f.c_str(), d.c_str(), MOVEFILE_WRITE_THROUGH | (dir ? 0 : MOVEFILE_COPY_ALLOWED))) { n.moved++; continue; }
        DWORD e = GetLastError();
        if (dir && e == ERROR_NOT_SAME_DEVICE && copy_folder_across(f, d)) { n.moved++; continue; }
        n.failed++;
        n.err = e;
    } while (FindNextFileA(h, &fd));
    list_done(h, n);
}

static bool port_exe_running()   // any of the four ports' programs open (from an earlier launcher, a shortcut)
{
    HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (s == INVALID_HANDLE_VALUE) return true;   // can't tell: as if one were
    PROCESSENTRY32 e;
    e.dwSize = sizeof e;
    bool found = false;
    for (BOOL more = Process32First(s, &e); more && !found; more = Process32Next(s, &e))
        for (const TomlPortId &p : k_tomlPorts) {
            std::string x = p.exe, arm = x.substr(0, x.size() - 4) + "-arm64.exe";
            if (!_stricmp(e.szExeFile, x.c_str()) || !_stricmp(e.szExeFile, arm.c_str())) found = true;
        }
    CloseHandle(s);
    return found;
}

bool xbox_port_running()   // looked at once a second at most (the About page asks every frame)
{
    static ULONGLONG at = 0;
    static bool last = false;
    ULONGLONG now = GetTickCount64();
    if (!at || now - at >= 1000) { last = port_exe_running(); at = now; }
    return last;
}

// Each Xbox game's own saves folder from an earlier version moved into Xbox saves: at the launcher's start (who -1,
// every game, never stopping anything) and before a game's Play (who: that game). False only when that game's saves
// couldn't all be moved (Play then waits); msg gathers what the player should know, failures first.
bool xbox_saves_move(int who, std::string &msg)
{
    std::string bad, info;
    if (port_exe_running()) {   // never from under a running game: a save it then wrote would land in the old folder
        bool mine = false, any = false;
        for (int i = 0; i < 4; i++)
            if (GetFileAttributesA((port_data_dir(k_tomlPorts[i].dir, k_tomlPorts[i].oldDir) + "\\saves").c_str()) != INVALID_FILE_ATTRIBUTES) {
                any = true;
                if (i == who) mine = true;
            }
        if (mine) msg = "Close the game first: this game's saves are moved into the shared Xbox saves folder before it starts.";
        else if (any && who < 0) msg = "Some saves are moved into the shared Xbox saves folder once the game that is open is closed.";
        return !mine;
    }
    bool ok = true;
    for (int i = 0; i < 4; i++) {
        const TomlPortId &p = k_tomlPorts[i];
        std::string old = port_data_dir(p.dir, p.oldDir) + "\\saves";
        DWORD at = GetFileAttributesA(old.c_str());
        if (at == INVALID_FILE_ATTRIBUTES || !(at & FILE_ATTRIBUTE_DIRECTORY)) continue;
        if (is_link(old) || is_link(old + "\\E") || is_link(old + "\\E\\UDATA") || is_link(old + "\\E\\TDATA")) {   // a sync tool's: never emptied
            info += std::string(p.game) + "'s saves folder is a link, so it wasn't moved. Since 1.9.5 the Xbox games keep "
                    "their saves in " + xbox_saves_dir() + ": point the link there instead. ";
            continue;
        }
        MoveTally n;
        for (const char *part : { "UDATA", "TDATA" }) {
            std::string from = old + "\\E\\" + part, to = xbox_saves_dir() + "\\E\\" + part;
            WIN32_FIND_DATAA fd;
            HANDLE h = FindFirstFileA((from + "\\*").c_str(), &fd);
            if (h == INVALID_HANDLE_VALUE) { list_failed(n); continue; }
            do {   // each title's folder
                std::string tid = fd.cFileName;
                if (tid == "." || tid == "..") continue;
                if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) { n.links++; continue; }
                move_entries(from + "\\" + tid, to + "\\" + tid, n);
            } while (FindNextFileA(h, &fd));
            list_done(h, n);
        }
        if (n.failed) {   // the rest stays; it is moved next time (a save is whole in one place or the other)
            char code[32];
            snprintf(code, sizeof code, "Windows error %lu", (unsigned long)n.err);
            std::string m = std::to_string(n.failed) + " of " + std::string(p.game) + "'s saves couldn't be moved to " +
                            xbox_saves_dir() + " yet (" + code + (n.err == ERROR_SHARING_VIOLATION || n.err == ERROR_ACCESS_DENIED
                                                                    ? ", a file in use?" : "") +
                            "). They are still in " + old + " and are moved next time. ";
            bad += m;
            if (i == who) ok = false;
            continue;
        }
        std::string to = old + " (moved to Xbox saves)";
        for (int k = 2; GetFileAttributesA(to.c_str()) != INVALID_FILE_ATTRIBUTES && k < 100; k++)
            to = old + " (moved to Xbox saves " + std::to_string(k) + ")";
        if (!MoveFileA(old.c_str(), to.c_str())) {
            bad += std::string(p.game) + "'s old saves folder couldn't be renamed (" + old + "); its saves are in Xbox saves. ";
        } else {
            if (n.kept)
                info += std::to_string(n.kept) + " of " + std::string(p.game) + "'s old saves had the same name as one already in "
                        "Xbox saves, which was kept; the old copies are in " + to + ". ";
            if (n.links)
                info += std::to_string(n.links) + " of " + std::string(p.game) + "'s saves are links, so they weren't moved: they "
                        "are in " + to + "; point them at " + xbox_saves_dir() + " instead. ";
        }
    }
    msg = bad + info;
    while (!msg.empty() && msg.back() == ' ') msg.pop_back();
    return ok;
}

// "Play with compatibility settings" (to-do 1.9.5): the player's settings with the safest choices for one play, in a
// file of its own, so their own settings are never changed. The Original preset (the console's frame rate and look),
// then no frame generation, upscaler, SMAA, HDR or colour look, and no texture packs. Only keys this game has, each
// written as its kind is (a choice quoted, and only a choice the game offers); the renderer stays the player's.
std::string tt_compat_settings_path() { return tt_data_dir() + "\\settings (compatibility).toml"; }

static bool tt_write_compat(App &a)
{
    PortSettingsFile f = a.ttFile;
    for (auto &ps : a.tt.settings) f.set(ps.section, ps.key, tt_val(a, ps));
    auto put = [&](const char *sec, const char *key, const std::string &v) {   // v unquoted
        const PortSetting *ps = tt_setting(a, sec, key);
        if (!ps) return;
        if (ps->type == "choice") {
            bool offered = false;
            for (auto &c : ps->choices) offered = offered || c == v;
            if (offered) f.set(sec, key, "\"" + v + "\"");
        } else f.set(sec, key, v);
    };
    for (auto &pr : a.tt.presets)
        if (pr.name == "Original")
            for (auto &kv : pr.values) {
                size_t dot = kv.first.find('.');
                if (dot != std::string::npos && tt_setting(a, kv.first.substr(0, dot).c_str(), kv.first.substr(dot + 1).c_str()))
                    f.set(kv.first.substr(0, dot), kv.first.substr(dot + 1), kv.second);
            }
    put("graphics", "frame_generation", "off");
    put("graphics", "upscaler", "0");
    put("graphics", "smaa", "false");
    put("graphics", "hdr", "false");
    put("graphics", "colour_look", "original");
    put("textures", "replace", "false");
    put("textures", "dump", "false");
    return settings_file_save(tt_compat_settings_path(), f);
}

void tt_play(App &a, const LibGame &g, bool compat)
{
    if (update_busy()) { set_message(a, "Wait for the update to finish installing, then press Play.", true); return; }
    if (!tt_save(a)) return;
    if (compat && !tt_write_compat(a)) { set_message(a, "Could not write " + tt_compat_settings_path(), true); return; }
    std::string tex = tt_data_dir() + "\\textures";
    SHCreateDirectoryExA(NULL, (tex + "\\replace").c_str(), NULL);
    // save games: kept with the launcher. While that folder has no saves yet, any the port has in its own folder
    // (hdd\ beside TwoTowers.exe) are brought over first, so no progress is lost. "No saves yet" and not "no folder":
    // the About page's Saves button makes the folder, and the old saves then stayed out of the game's sight (to-do
    // 1.9.3). Copied to a folder beside it first and moved in only when the copy is whole: a failed copy stops Play
    // with a message (the old saves stay where they are); the next Play starts without them.
    std::string saves = tt_data_dir() + "\\saves";
    {
        auto has_saves = [](const std::string &d) {   // a folder that can't be read counts as having saves
            DWORD at = GetFileAttributesA(d.c_str());
            return at != INVALID_FILE_ATTRIBUTES && (at & FILE_ATTRIBUTE_DIRECTORY) && folder_has_files(d);
        };
        auto shell = [](UINT func, const std::string &from, const std::string &to) {
            std::string f = from; f.push_back('\0');   // SHFileOperation lists end with two zeros
            std::string t = to; t.push_back('\0');
            SHFILEOPSTRUCTA op; memset(&op, 0, sizeof op);
            op.wFunc = func; op.pFrom = f.c_str(); op.pTo = t.c_str();
            op.fFlags = FOF_NOCONFIRMATION | FOF_NOCONFIRMMKDIR | FOF_NOERRORUI | FOF_SILENT;
            return SHFileOperationA(&op) == 0 && !op.fAnyOperationsAborted;
        };
        std::string old = a.tt.exe.substr(0, a.tt.exe.find_last_of('\\')) + "\\hdd";
        // being copied (never used: what is there after a crash is part of a copy) and copied whole (renamed to it in
        // one step once the copy checked out); the mark beside the saves folder, not in it: the game reads that folder
        std::string copying = saves + ".importing", ready = saves + ".import-ready", mark = saves + ".imported.txt";
        // a whole copy moved in file by file, never over a file already there (a save made since is newer)
        std::function<bool(const std::string &, const std::string &)> move_in = [&](const std::string &from, const std::string &to) {
            SHCreateDirectoryExA(NULL, to.c_str(), NULL);
            WIN32_FIND_DATAA fd;
            HANDLE h = FindFirstFileA((from + "\\*").c_str(), &fd);
            if (h == INVALID_HANDLE_VALUE) return false;
            bool all = true;
            do {
                std::string n = fd.cFileName;
                if (n == "." || n == "..") continue;
                std::string f = from + "\\" + n, t = to + "\\" + n;
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) all = move_in(f, t) && all;
                else if (!MoveFileExA(f.c_str(), t.c_str(), 0) && GetFileAttributesA(t.c_str()) == INVALID_FILE_ATTRIBUTES) all = false;
            } while (FindNextFileA(h, &fd));
            FindClose(h);
            return all;
        };
        auto finish = [&]() {   // a file the saves folder already has keeps its newer copy (the old one is still in hdd\\)
            bool ok = move_in(ready, saves);
            if (ok) shell(FO_DELETE, ready, "");
            return ok;
        };
        if (GetFileAttributesA(copying.c_str()) != INVALID_FILE_ATTRIBUTES) shell(FO_DELETE, copying, "");
        if (GetFileAttributesA(ready.c_str()) != INVALID_FILE_ATTRIBUTES) finish();   // cut short last time
        static std::string warned;   // a copy that failed once: the second Play starts the game anyway
        bool imported = GetFileAttributesA(mark.c_str()) != INVALID_FILE_ATTRIBUTES;
        // old\\'s saves, not its caches: a port started on its own writes hdd\\cache since 1.9.5 (review, 28 Nov)
        if (!imported && !has_saves(saves) && !has_saves(tt_saves_dir()) &&
            has_saves(old + "\\E\\UDATA\\" + title_id(g_ttWho)) && warned != old) {
            SHCreateDirectoryExA(NULL, copying.c_str(), NULL);
            bool ok = shell(FO_COPY, old + "\\*", copying) && has_saves(copying) && MoveFileA(copying.c_str(), ready.c_str());
            if (!ok) shell(FO_DELETE, copying, "");
            ok = ok && finish() && has_saves(saves);
            if (!ok) {
                warned = old;
                set_message(a, "Could not bring your earlier saves over from " + old + " to " + saves +
                               ". They are still in " + old + ". Press Play again to start without them.", true);
                return;
            }
        }
        // once only: saves deleted in the game later (to start afresh) don't come back from hdd\ (review); also for
        // saves brought over by an earlier version
        if (!imported && (has_saves(saves) || has_saves(tt_saves_dir())))
            if (FILE *f = fopen(mark.c_str(), "wb")) { fputs("Saves brought over from the game's hdd folder (or not needed).\r\n", f); fclose(f); }
    }
    // the game's own folder (and saves just brought over from hdd\\) into the shared Xbox saves (#117); only this
    // game's saves not moving stops its Play
    {
        std::string msg;
        int who = g_ttWho;
        bool ok = xbox_saves_move(who, msg);
        if (!ok) { set_message(a, msg, true); return; }
        if (!msg.empty()) set_message(a, msg, msg.find("couldn't") != std::string::npos);
    }
    std::string shots = exe_dir() + "\\Screenshots";   // with ROTK's; the names start TT_
    // a folder at the top of a drive ("E:\"): its closing backslash would escape the closing quote, so it is doubled
    std::string gp = g.path;
    if (!gp.empty() && gp.back() == '\\') gp += '\\';
    std::string args = "--game \"" + gp + "\" --config \"" + (compat ? tt_compat_settings_path() : tt_settings_path()) + "\" --textures \"" + tex +
                       "\" --log \"" + tt_log_path() + "\" --saves \"" + xbox_saves_dir() + "\" --shader-cache \"" + tt_data_dir() +
                       "\\shadercache\" --screenshots \"" + shots + "\" --no-dialogs --launcher";
    // The Return of the King: the PC version's folder, whose Data its Sharper text reads (beside its ROTKFix.ini)
    if (tp().kind == GK_ROTK_XBOX && !a.dir.empty()) args += " --ini \"" + a.dir + "\\ROTKFix.ini\"";
    // an untested release the player said works: no question at start
    if (release_confirmed(tp().dir, g)) args += " --any-release";
    std::string err;
    HANDLE h = port_start(a.tt.exe, args, err);
    if (!h) { set_message(a, err, true); return; }
    a.running = h;
    a.runningSince = GetTickCount64();
    a.runningKey = tp().kind == GK_FOTR_XBOX ? "fotr" : tp().kind == GK_TA_XBOX ? "ta" : tp().kind == GK_TT_XBOX ? "tt" : "rotk-xbox";
    a.runningExe = a.tt.exe; a.runningArgs = args;
    a.runningLog = tt_log_path();
    a.runningGame = tp().game;
    a.runningPc = false;
    a.session = Session();
    a.session.game = tp().game; a.session.exe = a.tt.exe; a.session.args = args; a.session.log = a.runningLog;
    a.session.dumpDir = tt_data_dir() + "\\CrashDumps";
    a.session.startedMs = a.runningSince; a.session.startedUnix = (long long)time(nullptr);
    SDL_HideWindow(a.win);
}

// The PC game has closed (the launcher waited, hidden, to time it): its play time and its folder in Logs, then the
// launcher closes as it always did after ROTK - unless the game crashed (an exception code), when it says so.
static void pc_finished(App &a, DWORD code)
{
    a.running = NULL;
    play_time_add("rotk-pc", (GetTickCount64() - a.runningSince) / 1000);
    bool crashed = code >= 0xC0000000;
    char c[16]; snprintf(c, sizeof c, "0x%08lX", (unsigned long)code);
    std::string m = crashed ? std::string("The Return of the King closed unexpectedly (") + c + "). Details are in ROTKFix.log in " + a.dir + "." : "";
    session_save(logs_dir(), a.session, code, crashed ? m : "closed");
    if (!crashed) { a.quit = true; return; }
    SDL_ShowWindow(a.win);
    SDL_RaiseWindow(a.win);
    set_message(a, m, true);
    crash_box(a, m, std::string("The Return of the King (PC): closed (") + c + ") - Athelas " LAUNCHER_VERSION);
}

void port_finished(App &a, DWORD code)
{
    if (a.runningPc) { pc_finished(a, code); return; }
    // (not when it didn't start: it couldn't boot, wrong files, another release, no Direct3D 12, a damaged settings
    // file, or Windows couldn't load it)
    if (!a.runningKey.empty() && !(code >= 1 && code <= 5) && code != 0xC0000135) play_time_add(a.runningKey, (GetTickCount64() - a.runningSince) / 1000);
    std::string why = port_log_reason(a.runningLog);
    std::string logDir = a.runningLog.substr(0, a.runningLog.find_last_of('\\'));
    std::string logName = a.runningLog.substr(a.runningLog.find_last_of('\\') + 1);
    std::string m;
    switch (code) {
    case 0: break;
    case 1: m = "The game couldn't start" + (why.empty() ? std::string(".") : ": " + why + ".") + " Details are in " + logName + " in " + logDir + "."; break;
    case 2:   // the port says what is wrong with the files (not found, another game, incomplete) when its log has it
        m = why.empty() ? "The game files couldn't be found there, or they aren't " + a.runningGame + ". Check the game's location in the About tab."
                        : why + (why.back() == '.' ? "" : ".");
        break;
    case 3: m = "This copy isn't the US release. Only the US version is supported for now."; break;
    case 4:   // neither renderer started (the port tries Direct3D 12, then Vulkan); its own message is not shown under
              // --no-dialogs, so the launcher says it, Wine's advice under Wine (review)
        m = running_on_wine()
                ? "Neither Direct3D 12 nor Vulkan could start under Wine. On Linux and the Steam Deck, use Proton, or Wine "
                  "with vkd3d-proton and a Vulkan graphics driver; on a Mac (CrossOver), turn on D3DMetal for the bottle."
                : "Neither Direct3D 12 nor Vulkan could start. Update your graphics driver; the game needs a graphics card "
                  "with Direct3D 12 or Vulkan 1.2.";
        if (!why.empty()) m += " (" + why + ")";
        break;
    case 6: m = "The graphics driver stopped responding during play" + (why.empty() ? std::string("") : " (" + why + ")") +
                ". Try a lower Render resolution, Anti-aliasing off or a lower frame rate on the Display and Graphics tabs, "
                "or update your graphics driver."; break;
    case 5: m = "The settings file is damaged" + (why.empty() ? std::string("") : " (" + why + ")") + ". Use \"Reset to defaults\" below, then Play again."; break;
    case 0xC0000135:   // a DLL is missing, before the port could write its log (older builds need the VC++ runtime)
        m = "The game couldn't start because a Windows component is missing. Installing the \"Microsoft Visual C++ "
            "Redistributable (x64)\" from Microsoft usually fixes this.";
        break;
    default: {
        char b[32]; snprintf(b, sizeof b, "0x%08lX", (unsigned long)code);
        m = std::string("The game closed unexpectedly (") + b + "). Details are in " + logName + " in " + logDir + ".";
    }
    }
    a.running = NULL;
    session_save(logs_dir(), a.session, code, code == 0 ? "closed normally" : code == 7 ? "closed normally, back to Athelas" : m);
    if (code == 0) { a.quit = true; return; }       // played and quit: close, as after ROTK
    if (code == 7) {                                // "Quit to Athelas" in the game's menu: back here, nothing to say
        a.ttLoaded = false;
        SDL_ShowWindow(a.win);
        SDL_RaiseWindow(a.win);
        return;
    }
    if (code == 3 && std::find(g_untested.begin(), g_untested.end(), std::string(tp().dir)) == g_untested.end())
        g_untested.push_back(tp().dir);
    if (code == 3 && a.runningArgs.find("--any-release") == std::string::npos) {
        // another release of the game (another revision, or a modified copy): the player decides, as the port asks
        // when started on its own
        const SDL_MessageBoxButtonData buttons[] = {
            { SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 0, "Cancel" },
            { 0, 1, "Start anyway" },
        };
        std::string text = "This copy of " + a.runningGame + " is an untested and unsupported version (the port was made "
                           "from the US release). Proceed with caution: it may not start, or may have problems.\n\nStart it "
                           "anyway? Afterwards, press \"It worked\" or \"It didn't work\" on the game's page to let us know.";
        SDL_MessageBoxData box = { SDL_MESSAGEBOX_WARNING, NULL, "Athelas", text.c_str(), 2, buttons, NULL };
        int pressed = 0;
        if (SDL_ShowMessageBox(&box, &pressed) && pressed == 1) {
            std::string err;
            HANDLE h = port_start(a.runningExe, a.runningArgs + " --any-release", err);
            if (h) {
                a.running = h;
                a.runningSince = GetTickCount64();   // (not the time the question was up)
                a.runningArgs += " --any-release";
                return;
            }
            m = err;
        } else {
            m = "Not started: this copy of " + a.runningGame + " isn't the US release the port was made from.";
        }
    }
    a.ttLoaded = false;                              // the port may have rewritten its settings
    SDL_ShowWindow(a.win);
    SDL_RaiseWindow(a.win);
    set_message(a, m, true);
    // a crash or a failed start (not a setting or a game file the player can put right from the message)
    if (code == 1 || code == 6 || code > 0xFF) {
        const Port &p = a.tt;   // the port that ran (the launcher was hidden meanwhile, the page unchanged)
        std::string arch = exe_machine(a.runningExe);
        char c[16]; snprintf(c, sizeof c, "0x%08lX", (unsigned long)code);
        std::string title = a.runningGame + ": " + (code == 1 ? "doesn't start" : code == 6 ? "graphics driver stopped"
                                                                                           : std::string("closed (") + c + ")") +
                            " - Athelas " LAUNCHER_VERSION + (p.version.empty() ? "" : ", " + p.version) +
                            (arch.empty() ? "" : " " + arch);
        crash_box(a, m, title);
    }
}

// The Return of the King (Xbox) data folder (ROTK-Xbox beside Athelas; ROTKXbox in earlier test builds), for the PC
// page's Xbox-only parts (g_xboxPage, no longer set: the Xbox version has its own page, the tt_ functions')
std::string rx_data_dir() { return port_data_dir(DIR_ROTK_XBOX, "ROTKXbox"); }

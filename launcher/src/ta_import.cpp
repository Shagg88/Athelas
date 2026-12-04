// Athelas - The Third Age: a PS2 save brought into an Xbox save slot (ta_import.h, GitHub #129).
#include "ta_import.h"

#include <windows.h>
#include <bcrypt.h>
#include <cstdio>
#include <cstring>

static unsigned le32(const unsigned char *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((unsigned)p[3] << 24); }

// The block (as the reporter's real saves have it, #129): a version byte (2) and the block's own size (0xDDD0) in three
// bytes, four zero bytes, the save point's name at +8 ("Save_loadpoint52_nm", up to 36 characters), the play time in
// seconds at +44
bool ta_block_info(const unsigned char *block, std::string &place, unsigned &seconds)
{
    place.clear();
    if (block[1] != 0xD0 || block[2] != 0xDD || block[3] != 0x00 || block[0] == 0 || block[0] > 16) return false;
    for (int i = 8; i < 44 && block[i]; i++) {
        if (block[i] < 0x20 || block[i] > 0x7E) return false;
        place += char(block[i]);
    }
    seconds = le32(block + 44);
    if (place.empty() || seconds >= 10000u * 3600u) return false;   // a save point's name and under 10,000 hours
    // "Save_loadpoint52_nm" shown as "Save point 52"
    unsigned n = 0;
    char tail[8] = "";
    if (sscanf(place.c_str(), "Save_loadpoint%u%7s", &n, tail) == 2 && !strcmp(tail, "_nm")) place = "Save point " + std::to_string(n);
    return true;
}

std::string ta_play_time(unsigned seconds)
{
    char b[32];
    snprintf(b, sizeof b, "%u:%02u", seconds / 3600, seconds / 60 % 60);
    return b;
}

static bool read_file(const std::string &path, std::vector<unsigned char> &out, size_t most)
{
    out.clear();
    FILE *f = fopen(path.c_str(), "rb");
    if (!f) return false;
    unsigned char buf[16384];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) {
        out.insert(out.end(), buf, buf + n);
        if (out.size() > most) break;
    }
    bool ok = !ferror(f) && out.size() <= most;
    fclose(f);
    return ok;
}

bool ta_ps2_block(const std::string &path, std::vector<unsigned char> &block, std::string &err)
{
    std::vector<unsigned char> f;
    if (!read_file(path, f, 16u << 20)) {
        err = "that file couldn't be read (or is over 16 MB, too big to be one save)";
        return false;
    }
    for (size_t i = 0; i + 12 + k_taBlock <= f.size(); i++) {
        if (memcmp(&f[i], "DAV\0", 4) != 0 || le32(&f[i + 4]) != k_taBlock) continue;
        std::string place;
        unsigned s;
        if (!ta_block_info(&f[i + 12], place, s)) continue;
        block.assign(f.begin() + long(i + 12), f.begin() + long(i + 12 + k_taBlock));
        return true;
    }
    err = "no Third Age PS2 save was found in that file (it needs the save file itself, taken off the memory card)";
    return false;
}

// HMAC-SHA1 with the roamable signature key: 16 zero bytes in Athelas' kernel
static bool hmac(const std::vector<unsigned char> &data, unsigned char out[20])
{
    BCRYPT_ALG_HANDLE alg = NULL;
    BCRYPT_HASH_HANDLE h = NULL;
    unsigned char key[16] = {};
    bool ok = BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA1_ALGORITHM, NULL, BCRYPT_ALG_HANDLE_HMAC_FLAG) == 0 &&
              BCryptCreateHash(alg, &h, NULL, 0, key, sizeof key, 0) == 0 &&
              BCryptHashData(h, (PUCHAR)data.data(), (ULONG)data.size(), 0) == 0 &&
              BCryptFinishHash(h, out, 20, 0) == 0;
    if (h) BCryptDestroyHash(h);
    if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    return ok;
}

static bool signature(const std::vector<unsigned char> &xsv, unsigned char out[20])
{
    std::vector<unsigned char> d = xsv;
    memset(&d[4], 0, 20);
    return hmac(d, out);
}

bool ta_xsv_sign(std::vector<unsigned char> &xsv)
{
    unsigned char s[20];
    if (xsv.size() != k_taXsvSize || !signature(xsv, s)) return false;
    memcpy(&xsv[4], s, 20);
    return true;
}

bool ta_xsv_signed(const std::vector<unsigned char> &xsv)
{
    unsigned char s[20];
    return xsv.size() == k_taXsvSize && le32(&xsv[0]) == k_taXsvSize && signature(xsv, s) && memcmp(s, &xsv[4], 20) == 0;
}

std::vector<TaSlot> ta_slots(const std::string &savesDir)
{
    std::vector<TaSlot> out;
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA((savesDir + "\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return out;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == '.') continue;
        TaSlot s;
        s.id = fd.cFileName;
        s.file = savesDir + "\\" + s.id + "\\game01.xsv";
        std::vector<unsigned char> x;
        if (!read_file(s.file, x, k_taXsvSize) || !ta_xsv_signed(x)) continue;
        if (!ta_block_info(&x[k_taXsvBlockAt], s.place, s.seconds)) continue;
        out.push_back(s);
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    return out;
}

// The play time the header shows, as text in one or two-byte characters: found by the slot's own play time and put
// in its place when it is there just once (the new one zero-padded, never longer than the room the old one had)
static bool find_time(const std::vector<unsigned char> &x, const std::string &t, bool wide, size_t &at)
{
    std::vector<unsigned char> pat;
    for (char c : t) { pat.push_back((unsigned char)c); if (wide) pat.push_back(0); }
    int found = 0;
    for (size_t i = 0x18; i + pat.size() <= k_taXsvBlockAt; i++)
        if (memcmp(&x[i], pat.data(), pat.size()) == 0) { found++; at = i; }
    return found == 1;
}

static bool update_time(std::vector<unsigned char> &x, unsigned oldS, unsigned newS)
{
    char f[2][2][32];
    snprintf(f[0][0], 32, "%u:%02u:%02u", oldS / 3600, oldS / 60 % 60, oldS % 60);
    snprintf(f[0][1], 32, "%u:%02u:%02u", newS / 3600, newS / 60 % 60, newS % 60);
    snprintf(f[1][0], 32, "%u:%02u", oldS / 3600, oldS / 60 % 60);
    snprintf(f[1][1], 32, "%u:%02u", newS / 3600, newS / 60 % 60);
    for (auto &p : f)
        for (int wide = 0; wide < 2; wide++) {
            std::string o = p[0], n = p[1];
            size_t at, w = wide ? 2 : 1;
            if (!find_time(x, o, wide != 0, at)) continue;
            // the room: the old text and the zero bytes after it (to the next text or the header's end)
            size_t room = o.size() * w;
            while (at + room + w <= k_taXsvBlockAt && x[at + room] == 0 && (!wide || x[at + room + 1] == 0) &&
                   room < 24 * w)
                room += w;
            if (at + room == k_taXsvBlockAt || (n.size() + 1) * w > room) return false;   // no end mark room
            memset(&x[at], 0, room);
            for (size_t i = 0; i < n.size(); i++) x[at + i * w] = (unsigned char)n[i];
            return true;
        }
    return false;
}

bool ta_build(const std::vector<unsigned char> &xsv, const std::vector<unsigned char> &block, std::vector<unsigned char> &out,
              bool &timeShown, std::string &err)
{
    std::string place;
    unsigned oldS, newS;
    if (!ta_xsv_signed(xsv) || !ta_block_info(&xsv[k_taXsvBlockAt], place, oldS)) {
        err = "that slot's save isn't one the game made (or is damaged), so it was left alone";
        return false;
    }
    if (block.size() != k_taBlock || !ta_block_info(block.data(), place, newS)) {
        err = "the PS2 save doesn't look like The Third Age's";
        return false;
    }
    out = xsv;
    memcpy(&out[k_taXsvBlockAt], block.data(), k_taBlock);
    timeShown = update_time(out, oldS, newS);
    if (!ta_xsv_sign(out) || !ta_xsv_signed(out)) {
        err = "the save couldn't be signed (Windows' cryptography failed)";
        return false;
    }
    return true;
}

static bool write_checked(const std::string &path, const std::vector<unsigned char> &data, size_t most)
{
    std::string tmp = path + ".importing";
    FILE *f = fopen(tmp.c_str(), "wb");
    bool ok = f && fwrite(data.data(), 1, data.size(), f) == data.size();
    if (f && fflush(f) != 0) ok = false;
    if (f && fclose(f) != 0) ok = false;
    std::vector<unsigned char> back;
    ok = ok && read_file(tmp, back, most) && back == data;
    if (ok && !MoveFileExA(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) ok = false;
    if (!ok) DeleteFileA(tmp.c_str());   // our own half-written copy; the file is untouched
    return ok;
}

// SaveMeta.xbx, the slot's name in the save list: UTF-16 with its byte-order mark, "Name=Play Time: 0:08:27\r\n".
// The old play time in it put in place of the new, the rest left as it is; false (and the file left) when it isn't
// there just so
bool ta_meta_update(const std::vector<unsigned char> &meta, unsigned oldS, unsigned newS, std::vector<unsigned char> &out)
{
    char o[32], n[32];
    snprintf(o, sizeof o, "Play Time: %u:%02u:%02u", oldS / 3600, oldS / 60 % 60, oldS % 60);
    snprintf(n, sizeof n, "Play Time: %u:%02u:%02u", newS / 3600, newS / 60 % 60, newS % 60);
    if (meta.size() < 2 || meta[0] != 0xFF || meta[1] != 0xFE || meta.size() > 4096) return false;
    std::vector<unsigned char> pat;
    for (const char *c = o; *c; c++) { pat.push_back((unsigned char)*c); pat.push_back(0); }
    size_t at = std::string::npos;
    int found = 0;
    for (size_t i = 2; i + pat.size() <= meta.size(); i += 2)
        if (memcmp(&meta[i], pat.data(), pat.size()) == 0) { found++; at = i; }
    if (found != 1) return false;
    out.assign(meta.begin(), meta.begin() + long(at));
    for (const char *c = n; *c; c++) { out.push_back((unsigned char)*c); out.push_back(0); }
    out.insert(out.end(), meta.begin() + long(at + pat.size()), meta.end());
    return true;
}

bool ta_import(const TaSlot &slot, const std::vector<unsigned char> &block, bool &timeShown, std::string &err)
{
    std::vector<unsigned char> xsv, out, back;
    if (!read_file(slot.file, xsv, k_taXsvSize)) {
        err = "the slot's save couldn't be read";
        return false;
    }
    if (!ta_build(xsv, block, out, timeShown, err)) return false;
    if (!write_checked(slot.file, out, k_taXsvSize)) {
        err = "the new save couldn't be written (the slot's save is untouched)";
        return false;
    }
    // the save list's name, as the reporter's converted slot has it; a SaveMeta.xbx not as expected is left (the
    // save still loads: the game reads game01.xsv)
    std::string place;
    unsigned oldS = 0, newS = 0;
    ta_block_info(&xsv[k_taXsvBlockAt], place, oldS);
    ta_block_info(block.data(), place, newS);
    std::string meta = slot.file.substr(0, slot.file.find_last_of('\\')) + "\\SaveMeta.xbx";
    std::vector<unsigned char> m, m2;
    if (read_file(meta, m, 4096) && ta_meta_update(m, oldS, newS, m2)) write_checked(meta, m2, 4096);
    return true;
}

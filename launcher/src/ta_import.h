// Athelas - The Third Age: a save from the PS2 version brought into an Xbox save slot (GitHub #129).
//
// The two versions keep the same 0xDDD0-byte block of game data (place, play time in seconds at +44, party, items),
// little-endian in both. The PS2 file (as taken off a PCSX2 memory card) is "DAV\0", the block's size and a checksum,
// then the block. The Xbox slot's game01.xsv (0xDF84 bytes) is its size, a 20-byte signature, a 412-byte header (the
// play time shown on the load screen, the slot's "U:\<id>\" path) and then the block at 0x1B4. The signature is
// HMAC-SHA1 with the game's roamable key (16 zero bytes in Athelas' kernel) over the whole file with the signature's
// own 20 bytes counted as zeros. Confirmed by the reporter on a save Athelas wrote, and his 24-hour PAL save loaded,
// played and saved again after the swap.
//
// The import only replaces the block of a slot the game made itself (so its header and the slot's other files stay
// the game's own), updates the play time shown in the header and signs the file again.
#pragma once
#include <string>
#include <vector>

constexpr size_t k_taBlock = 0xDDD0;          // the game data, the same in both versions
constexpr size_t k_taXsvSize = 0xDF84;        // game01.xsv
constexpr size_t k_taXsvBlockAt = 0x1B4;      // where the block starts in it

struct TaSlot {
    std::string file;                         // ...\E\UDATA\4541005f\<id>\game01.xsv
    std::string id;                           // the slot folder's name
    std::string place;                        // where it was saved
    unsigned seconds = 0;                     // play time
};

// the block's save point ("Save point 52") and play time (false when it doesn't look like the game's data)
bool ta_block_info(const unsigned char *block, std::string &place, unsigned &seconds);
// "24:25" (hours:minutes) for the launcher's lists
std::string ta_play_time(unsigned seconds);
// The game data from a PS2 save file: found by its "DAV\0" header with the block's size, so the raw file and an
// export that holds it whole (such as .psu) both work
bool ta_ps2_block(const std::string &path, std::vector<unsigned char> &block, std::string &err);
// The Xbox file's signature (HMAC-SHA1, roamable key) worked out and checked / written
bool ta_xsv_sign(std::vector<unsigned char> &xsv);
bool ta_xsv_signed(const std::vector<unsigned char> &xsv);
// The saves the game made in savesDir (E\UDATA\4541005f): each slot's game01.xsv that is whole and signed
std::vector<TaSlot> ta_slots(const std::string &savesDir);
// The new file: the slot's own header, the PS2 block, the header's play time updated (timeShown: whether it was
// found to update), signed again
bool ta_build(const std::vector<unsigned char> &xsv, const std::vector<unsigned char> &block, std::vector<unsigned char> &out,
              bool &timeShown, std::string &err);
// SaveMeta.xbx's "Play Time: h:mm:ss" (UTF-16) from old to new; false when it isn't there just once
bool ta_meta_update(const std::vector<unsigned char> &meta, unsigned oldS, unsigned newS, std::vector<unsigned char> &out);
// ta_build into the slot's file: written beside it, read back and checked, then put in its place in one step
bool ta_import(const TaSlot &slot, const std::vector<unsigned char> &block, bool &timeShown, std::string &err);

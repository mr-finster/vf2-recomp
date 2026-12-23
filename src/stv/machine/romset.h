// The player's own ST-V files, read straight from their zips: every ROM found by CRC and laid out as the SH-2s see
// it (bytes in the CPU's big-endian address order), as MAME 0.289 lays out its "bios" and "cart" regions.
#pragma once
#include "game.h"
#include <cstdint>
#include <string>
#include <vector>

namespace stv::romset {

using game = stv::game;

struct result
{
	bool ok = false;
	std::string error;            // what's missing or wrong, in plain words
	std::vector<uint8_t> bios;    // 512 KB at 0x00000000
	std::vector<uint8_t> cart;    // 48 MB at 0x02000000 (the A-bus cartridge area)
	std::string bios_name;        // which BIOS revision was used
	std::vector<uint8_t> bios_japan;   // a Japanese BIOS, if the zips have one: VF Kids is in Japanese on it (empty: none)
	std::string bios_japan_name;
	bool bios_is_japan = false;   // (the one used is Japan's itself: no other there)
	std::vector<uint8_t> eeprom;  // the 93C46's "eeprom" region, if the set has one (VF Remix, VF Kids and Die Hard don't)
};

// zips: the folder holding stvbios.zip and the game's zip. bios: a revision's file name ("epr-17952a.ic8", the US
// BIOS every reference run used), or empty for that default.
result load(const std::string &folder, game g, const std::string &bios = "");

// What a zip holds, by its ROMs' CRCs, whatever the file is called: the game's cart (all its chips, or a set that
// carries the BIOS too), an ST-V BIOS, or neither (not a zip, another game's)
enum class holds { neither, bios, cart };
holds identify(const std::string &zip, game g);
// Whether a zip has an ST-V BIOS inside (a game's zip may carry it too)
bool has_bios(const std::string &zip);

} // namespace stv::romset

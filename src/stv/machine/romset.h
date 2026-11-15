// The player's own ST-V files, read straight from their zips: every ROM found by CRC and laid out as the SH-2s see
// it (bytes in the CPU's big-endian address order), as MAME 0.289 lays out its "bios" and "cart" regions.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace stv::romset {

enum class game { vfremix, vfkids };

struct result
{
	bool ok = false;
	std::string error;            // what's missing or wrong, in plain words
	std::vector<uint8_t> bios;    // 512 KB at 0x00000000
	std::vector<uint8_t> cart;    // 48 MB at 0x02000000 (the A-bus cartridge area)
	std::string bios_name;        // which BIOS revision was used
	std::vector<uint8_t> eeprom;  // the 93C46's "eeprom" region, if the set has one (VF Remix and VF Kids don't)
};

// zips: the folder holding stvbios.zip and the game's zip. bios: a revision's file name ("epr-17952a.ic8", the US
// BIOS every reference run used), or empty for that default.
result load(const std::string &folder, game g, const std::string &bios = "");

} // namespace stv::romset

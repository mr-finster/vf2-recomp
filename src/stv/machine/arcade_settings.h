// Arcade settings: the games' own test-menu settings (GAME ASSIGNMENTS) and the BIOS's Advertise Sound, read from and
// written into an nvram image (board::save_nvram's layout: the 93C46's 64 words big-endian, then backup RAM), with
// the BIOS's checksum and second copy fixed up. Ours. docs/cheats.md has the layout and how it was found.
//
// Where they live: the 93C46. The BIOS keeps 0x00-0x3F (from "SEGA"): its own settings at 0x0C-0x1B, then a record of
// 10 bytes per cartridge slot from 0x1C (2 bytes of the BIOS's, then the game's 8), a CRC-16 of 0x0C-0x43 at 0x08,
// and a copy of 0x04-0x3F at 0x40-0x7B. A game reads and writes its 8 bytes through the BIOS (0x4DC0 get, 0x4D90
// set: slot 0's at 0x1E-0x25 on our one-cart board); the BIOS writes the chip when its test menu is left.
//
// Use: with the board stopped, image = b.save_nvram(); settings_write(...); then b.load_nvram(image) and restart the
// game (the games read their record once, at boot). The image must already hold the BIOS's data (any image saved
// after the BIOS's first ~20 frames); an all-ones image is refused, since the BIOS would overwrite it at boot.
#pragma once
#include "patches.h"
#include "stv.h"
#include <cstdint>
#include <string>
#include <vector>

namespace stv {

struct arcade_setting
{
	const char *id;                    // "difficulty", "rounds_cpu", "rounds_vs", "time", "ring", "language", ...
	const char *label;                 // as the test menu has it
	std::vector<const char *> values;  // the test menu's names, in our order (index = what the API takes and gives)
	int def;                           // the game's default (Remix's language: the BIOS region's, English on ours)
	// where: an EEPROM byte offset in the image, a mask within it, and the code stored for each value
	int offset;
	uint8_t mask;
	std::vector<uint8_t> codes;
};

// the settings game g has (empty if none)
const std::vector<arcade_setting> &arcade_settings(game g);
// index of setting id in arcade_settings(g), or -1
int arcade_setting_index(game g, const std::string &id);

// the image's EEPROM is the BIOS's (its "SEGA" header, a good checksum)
bool settings_valid(const std::vector<uint8_t> &nvram);
// each setting's value index (arcade_settings(g) order). A code the test menu doesn't offer reads as the default (as
// the games do: they put their defaults back for an out-of-range code). False if the image isn't valid.
bool settings_read(game g, const std::vector<uint8_t> &nvram, std::vector<int> &values);
// writes every setting from values (arcade_settings(g) order; -1 leaves one as it is), fixes the checksum and the
// second copy. region: the BIOS's region code (4 on the USA BIOS the players use, 1 Japan): VF Remix keeps it beside
// its record and, finding another at boot, puts its language back to that region's (English, or Japanese in Japan),
// so it is written with the language. False (image untouched) if the image isn't valid or a value is out of range.
bool settings_write(game g, std::vector<uint8_t> &nvram, const std::vector<int> &values, int region = 4);
// the BIOS's region code, from work RAM (the BIOS sets 0x06000248 at start-up; bits 12-19)
int bios_region(const board &b);
// the BIOS's checksum of an EEPROM image's bytes 0x0C-0x43 (stored at 0x08, big-endian)
uint16_t eeprom_checksum(const uint8_t *eeprom128);

// The games' FREE PLAY notices blanked (patches.h: CRC-checked, applied at each frame update), for a host that plays
// the PC way: free play set in the settings and nothing said about it. Apply only while free_play is on; with coins the
// games show CREDIT and INSERT COIN wording in the same places, which these leave alone. PRESS START BUTTON stays:
// it is true on a PC too. docs/cheats.md has where each notice is drawn.
//   VF Remix: the title's and attract's FREE PLAY, a 10 x 2 image (record 25 of the table at 0x0602B8BC, drawn by
//   0x0602B6B8 from 0x06048A44 at VDP2 VRAM 0x11A04): the record's cell list moved to 40 zero bytes at 0x060EA000
//   and its tile base to 0x40, so every cell is the blank (0x00400040) the layer has around it.
//   VF Kids: the fight's string "FREE PLAY" at 0x0603C664 (in turn with PRESS START BUTTON) made spaces, and the
//   attract's FREE PLAY image (0x95 of the table at 0x0609CF68, its cells listed at 0x00239C7C) drawn with blank cells,
//   and the "WINNERS DON'T USE DRUGS" notice skipped (boot and attract): the two tests that pick it (0x060342DE in the
//   next screen's setup, 0x060344A8 in the frame loop) made never true, so the SEGA logo goes straight to the title.
patch_set free_play_notices(game g);

} // namespace stv

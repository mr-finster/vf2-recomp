// Virtua Fighter Kids (Sega ST-V, 1996), the second game in Virtua Fighter 2 Recomp: Game > Version, or --game kids
// for one run. It runs on a board of its own (the ST-V's, src/stv, behind board.h), with a host of its own here
// (kids.cpp): the same window, menu, controls and sound as VF2's, with what doesn't apply to it left out (online play
// is VF2's only for now, as are the cheats, the 3D's settings and the screen filters).
//
// Its settings are VF2's settings.ini, shared as VF3's Team Battle shares VF3's (Kids' own rows and its Window size
// under their own keys there); its saves are its own: nvram.sav (the arcade settings too) and arcade_coins in the data
// folder's kids/. The player's files are stvbios.zip and vfkids.zip, in the ROM folder beside vf2.zip.
// Not on Android (its build has no ST-V board).
#pragma once
#include <string>
#include <vector>

namespace kids {

struct start
{
	std::string data;        // the data folder (VF2's: its settings.ini, log.txt; Kids' in kids/ under it)
	std::string roms;        // the ROM folder chosen (--roms, VF2_ROMS, settings.ini's roms_folder), or "" (data's roms/)
	std::string assets;      // the menu's files (main.cpp's find_assets)
	int argc = 0;
	char **argv = nullptr;   // (for the restart into Virtua Fighter 2)
	int arg_scale = 0, arg_aspect = -1, arg_full = -1;   // the command line's, over the settings (main.cpp's)
	bool show_boot = false;  // --show-boot: the BIOS's boot shown in Play style PC too
	bool arg_arcade = false; // --arcade: Play style Arcade, kept (main.cpp's, as VF2's)
	int arg_volume = -1;     // --volume N (0-100)
	int arg_music = -1, arg_effects = -1;   // --music N, --effects N (0-100), as VF2's
	bool sound = true;       // --no-sound: none for the run
	bool interp = false;     // --interp (or VF2_INTERP=1): the ST-V's SH-2s on the interpreter, not the recompiled code
	std::string old_roms;    // portable's first starts: the user data folder's roms, read there (data_folder's old_roms, as VF2's vf2.zip)
};

// What run() ended with
enum result { QUIT = 0, FAILED = 1, PLAY_VF2 = 2 };   // PLAY_VF2: Kids' files aren't there: VF2 this time

// The folders Kids' files are looked for in, in order: the ROM folder (or the data folder's roms/), then the data
// folder's roms/
std::vector<std::string> rom_folders(const start &s);
// The first of them holding both zips (empty: none), and where a picked pair is copied to
std::string find_files(const start &s, std::string *why = nullptr);
std::string copy_to(const start &s);
// Game > Add Virtua Fighter Kids: the zips chosen (one or both; a stvbios.zip beside a chosen vfkids.zip comes too)
// copied into copy_to(s) and checked. Empty if they're in and whole, else what's wrong, in the menus' language.
std::string add_files(const start &s, const std::vector<std::string> &picked);

// Runs Virtua Fighter Kids until the player quits (or switches to Virtua Fighter 2: then it starts again, as VF2).
int run(const start &s);

} // namespace kids

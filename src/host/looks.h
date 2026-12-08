// Game > Customize's saved looks (VF4 Recomp's looks.h, in one family: docs/CUSTOMIZE-FAMILY.md in the private repo):
// profiles (one each for the players at this machine, more to choose from), each with 6 named looks per fighter, one
// of them worn; and share codes, a look as a short code to type or paste. Kept in looks.ini in the data folder. A look
// is fighter_look::Look (src/machine/fighter_look.h): parts, moves, voice and colours taken from the cast.
#pragma once
#include "../machine/fighter_look.h"

#include <array>
#include <cstdint>
#include <string>

namespace looks {

using fighter_look::Look;
inline constexpr const fighter_look::game_cast &GAME = fighter_look::VF2;
constexpr int FIGHTERS = GAME.n;   // (by the cast's index: VF2's fighter numbers, Akira 0 ... Lion 10)
constexpr int SLOTS = 6;           // looks per fighter in a profile
constexpr int PROFILES = 4;
constexpr size_t MAX_NAME = 12;    // (a look's or a profile's name: online_menu's name letters)

struct Slot
{
	std::string name;   // (empty: unnamed, shown by its number)
	Look look;
	bool operator==(const Slot &o) const { return name == o.name && look == o.look; }
};

struct Profile
{
	std::string name;
	std::array<std::array<Slot, SLOTS>, FIGHTERS> slots{};
	std::array<uint8_t, FIGHTERS> active{};   // (the look each fighter wears: an index into slots)
	// Online: one look a side (VF1's way: the handshake's extra holds one), the one this fighter wears (Customize's
	// Options: Online look); -1 the first fighter, by number, whose look shows (not moves only), else wearing one
	int online = -1;
	uint8_t random_lock = 0;   // Random (Y / R) changes: 0 everything, 1 the looks only, 2 the moves only (Options)
	Look &worn(int fighter) { return slots[size_t(fighter)][active[size_t(fighter)]].look; }
	const Look &worn(int fighter) const { return slots[size_t(fighter)][active[size_t(fighter)]].look; }
	int online_fighter() const;   // (the fighter whose look goes online, -1 none: every one as made)
};

struct Book
{
	std::array<Profile, PROFILES> profiles;
	std::array<int, 2> player{0, 1};   // (each player's profile)
	Book();
	// looks.ini; false if there was none (the book as it was: the defaults)
	bool load(const std::string &path);
	bool save(const std::string &path) const;   // (to path.new, through to the disk, then over it; false: not saved, the old file kept)
	// What player 0 or 1 wears, by fighter (model2a::set_custom_looks'); and whether anything's set at all (none: the
	// game's code left as it was)
	std::array<Look, FIGHTERS> worn_by(int player) const;
	bool any() const;
};

// The colours' chips (VF4's 16 a row): the skin's and the main colour's, each on the code's grid (fighter_look::rgb15);
// the hues' (hair, details) chip k is hue 8 k
const std::array<uint32_t, 16> &skin_chips();
const std::array<uint32_t, 16> &main_chips();

// A look as a share code keeps it, so its code is the same look again: colours on the 15-bit grid, a custom hue on 32
// steps (the 16 chips' 8th steps as they are), the outfit dropped when the main colour's its own, a one-costume
// fighter's (Dural's) first costume, the moves as rows (fighter_look::ROWS: an older code's one fighter's or three
// mixed made rows; a row's fighter one whose moves are offered), a carrier's number or a book fighter's flag gone
Look normalise(const Look &l);
// A look as looks.ini's slot line's numbers (VF4's shape), and back (false: not that line's numbers); name: the rest
std::string slot_fields(const Look &l);
bool read_fields(const char *text, Look &l, std::string &name);

// A look as a share code, e.g. "WO-CR92-8324": the base fighter's two letters (fighter_look::VF2's tags), then
// Crockford's base 32 in groups of 4: version 1 (2 bits), the look's fields (as long as they need: a head, the upper and
// lower body (own, one source, or each part), the moves (own, one's, or three mixed by move group), stance, voice, win
// pose, sizes, fit, then the colours: skin, main colour, outfit, details, hair, as chips or their own), zeros to the
// group's end, and a 10-bit check of the fighter and all before it, seeded per game (VF2 0x2F2: a VF1, VF3 or VF4 code
// fails it). 8 letters for a head or a body, 36 at most. Typed in any case; I and L read as 1, O as 0; dashes and spaces
// ignored. "" for no fighter
std::string share_code(int fighter, const Look &look);
bool read_code(const std::string &code, int &fighter, Look &look);

// Online (Identity::extra, MAX_EXTRA 32): "C" then the base fighter (4 bits) and the look's fields without the check
// (the link's own is enough), at most 31 letters for any look. "" for a look as made (nothing to send); read: false
// for anything not one
std::string online_code(int fighter, const Look &look);
bool read_online_code(const std::string &extra, int &fighter, Look &look);
constexpr size_t MAX_ONLINE = 32;
// The look a player takes online (vf2_netplay.h's look forms): "C" alone for none (every fighter as made), else
// online_code's; read back (fighter -1 for "C"), false for anything else (a release's extras: "", "R", "S..")
std::string online_extra(int fighter, const Look &look);
bool read_online_extra(const std::string &extra, int &fighter, Look &look);

} // namespace looks

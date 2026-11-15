// Cheats > Fight switches for VF Remix and VF Kids, as VF1 Recomp's and VF2 Recomp's: written into the fight's work
// RAM by the host at each frame update, offline only (never on an online match's board: both sides would have to
// agree on them, and they change what the game does). Ours. docs/cheats.md has the addresses and how they were found.
//
// Nothing is written outside a round being fought (attract, select, the test menu, a round already decided, its
// replay): in_fight() is false there. With every switch off, fight_cheats writes nothing, except to put the game's
// own ring width back once if a Tiny or Huge ring is turned off mid-round.
#pragma once
#include "stv.h"
#include <cstdint>

namespace stv {

struct cheat_options
{
	int infinite = 0;          // Infinite energy: bit 0 player 1, bit 1 player 2 (3 both): energy kept full
	bool one_hit = false;      // One-hit KO: every fighter not on infinite energy is kept at 1 (any hit ends the round)
	bool no_time = false;      // No time limit: the round's clock is held at its start
	int ring = 0;              // Ring: 0 the game's, 1 Tiny (half the smallest ring: ring outs everywhere), 2 Huge (none)

	// the host keeps this with the options (fight_cheats updates it; reading only): the clock's start, seen as it's set
	mutable struct { int32_t clock_full = 0, clock_last = -1; } seen;
	bool any() const { return infinite || one_hit || no_time || ring; }
};

// a round being fought: the clock running and the round not yet decided
bool in_fight(const board &b);
// call once per frame update (where patches are applied, before the frame is captured)
void fight_cheats(board &b, const cheat_options &o);

// what the cheats read, for tools and logs: each fighter's energy, the round's full energy for each, the clock, the
// ring's half width (16.16 fixed point, in the games' units)
struct fight_view { bool fight; int energy[2], full[2]; int32_t clock; int32_t ring; };
fight_view read_fight(const board &b);

} // namespace stv

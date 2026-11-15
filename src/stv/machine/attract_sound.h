// Sound effects in attract mode: tried and switched off (attract_effects returns no patches). See docs/fixes.md: the
// requests it let through are refused by the sound driver, so it never made an effect heard. Ours.
//
// VF Remix: the routine that queues a sound effect for the sound CPU (0x06032FEC) drops it unless the game's mode
// long at 0x06074990 is 2 (a match being played). In attract it is 0, so the intro's fighters show their moves to
// music but in silence, on the board and in MAME alike (measured: ours matches MAME's sound sample for sample). The
// patch lets every request through. Music is untouched; with the BIOS's Advertise Sound off the game still sends
// nothing. docs/fixes.md has the measurements.
#pragma once
#include "patches.h"
#include "stv.h"

namespace stv {

// the patches for game g (empty if it needs none)
patch_set attract_effects(game g);

} // namespace stv

// See attract_sound.h. Ours: only addresses, lengths and the CRC-32 of the bytes replaced come from the game.
#include "attract_sound.h"

namespace stv {

patch_set attract_effects(game g)
{
	patch_set s;
	// Off: the requests this let through are refused by the 68000's driver. The intro plays under sound map 0, whose
	// only sequence bank is the intro's song, and the song lookup refuses any number past it, so no effect voice ever
	// started (1,062 music voices and 0 effects over 3,600 attract frames, with and without the patch: docs/fixes.md).
	// Kept, switched off, as the record of what was tried.
	const bool enabled = false;
	if (g == game::vfremix && enabled)
	{
		// 0x06032FEC: MOV.L @(PC),R0 [0x06074990]; MOV.L @R0,R0; CMP/EQ #2,R0; BT queue; RTS
		// CMP/EQ #2,R0 (0x8802) at 0x06032FF0 becomes SETT (0x0018), so the BT is always taken.
		code_patch p;
		p.what = "VF Remix: sound effects queued in every mode, not only in a match";
		p.addr = 0x06032ff0;
		p.len = 2;
		p.crc = 0x5c8d6190u;
		p.code = { 0x00, 0x18 };
		s.patches.push_back(p);
	}
	return s;
}

} // namespace stv

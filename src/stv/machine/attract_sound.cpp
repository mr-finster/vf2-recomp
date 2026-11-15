// See attract_sound.h. Ours: only addresses, lengths and the CRC-32 of the bytes replaced come from the game.
#include "attract_sound.h"

namespace stv {

patch_set attract_effects(game g)
{
	patch_set s;
	if (g == game::vfremix)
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

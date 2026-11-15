// See fixes.h and docs/fixes.md. Ours: only addresses, lengths and the CRC-32 of the bytes replaced come from the
// game.
#include "fixes.h"

namespace stv {

namespace {

code_patch literal(const char *what, uint32_t addr, uint32_t crc, uint32_t value)
{
	code_patch p;
	p.what = what;
	p.addr = addr;
	p.len = 4;
	p.crc = crc;
	p.code = { uint8_t(value >> 24), uint8_t(value >> 16), uint8_t(value >> 8), uint8_t(value) };
	return p;
}

void vfremix(patch_set &s)
{
	// The busy flag's address 0x0609EF84 is a literal in three places; all three move to 0x060E8000, inside a
	// 38 KB stretch of work RAM (0x060E42A4-0x060EDB7F) that no instruction or DMA of either CPU touches after the
	// game's own clear at start-up (frame 526, which zeroes 0x06085000 up, so the flag starts at 0 as before) in
	// attract, play, versus and test runs. The palette DMA queue keeps 0x0609EF84 for itself.
	//  0x0602454C: the reader (both CPUs) at 0x0602453E: MOV.L @(PC),R0; MOV.L @R0,R0; CMP/EQ #1,R0
	//  0x0602EAD4: the master routine's MOV.L R0,@R1 at 0x0602EA30 (flag = 1)
	//  0x0602EB58: the same routine's MOV.L R0,@R1 at 0x0602EB3E (flag = 0)
	const uint32_t crc_0609ef84 = 0x38cd1355u, moved = 0x060e8000u;
	for (uint32_t at : { 0x0602454cu, 0x0602ead4u, 0x0602eb58u })
		s.patches.push_back(literal("VF Remix: busy flag moved off the palette DMA queue", at, crc_0609ef84, moved));
}

} // namespace

patch_set game_fixes(game g)
{
	patch_set s;
	if (g == game::vfremix) vfremix(s);
	return s;
}

} // namespace stv

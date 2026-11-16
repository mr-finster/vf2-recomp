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

	// The depth window of the polygon sort (docs/fixes.md). Once per game update, in the frame before the polygons are
	// made, the slave sets the window's far end (0x0609F0B0) from the two fighters' depths, each through 0x0600EFF6:
	// depth = the third row of the matrix on top of the matrix stack times the fighter's position (fighter + 0x360),
	// plus the row's translation. Every polygon outside the window is left out of the picture. Two things the master
	// does at the same time can spoil that read:
	// - it uses fighter + 0x360 as scratch for another vector (0x06030C20) until the next frame puts the position back
	//   from fighter + 0xFA4 (0x060265EC);
	// - it pushes and pops the matrix stack, whose pointer (0x0604F8A8) the slave shares: the slave has just copied the
	//   camera (0x0609D810) to the top, but may then read one of the master's model matrices.
	// Then the window lands far from the fighters, and one fighter or both are gone for one update. Ours: the window's
	// two depth reads take the position from fighter + 0xFA4 (literals 0x06023CA4 and 0x06023D2C, 0x360, used only
	// there) and the camera from 0x0609D810 itself, through a copy of 0x0600EFF6 at 0x060E8080 in the unused stretch
	// (above; literals 0x06023CA8 and 0x06023D30, used only there).
	//   060E8080 MOV.L @(0x060E809C),R3; MOV R3,R7; ADD #0x18,R3; ADD #0x2C,R7; CLRMAC; MAC.L @R3+,@R4+ (x3);
	//   STS MACH,R1; STS MACL,R0; XTRCT R1,R0; MOV.L @R7,R1; RTS; ADD R1,R0; .long 0x0609D810
	code_patch depth;
	depth.what = "VF Remix: the sort's depth window from the camera itself, not the shared matrix stack";
	depth.addr = 0x060e8080u;
	depth.code = { 0xd3, 0x06, 0x67, 0x33, 0x73, 0x18, 0x77, 0x2c, 0x00, 0x28, 0x04, 0x3f, 0x04, 0x3f, 0x04, 0x3f,
		0x01, 0x0a, 0x00, 0x1a, 0x20, 0x1d, 0x61, 0x72, 0x00, 0x0b, 0x30, 0x1c, 0x06, 0x09, 0xd8, 0x10 };
	depth.len = uint32_t(depth.code.size());
	const std::vector<uint8_t> zeros(depth.len, 0);
	depth.crc = crc32_of(zeros.data(), zeros.size());
	s.patches.push_back(depth);
	const uint32_t crc_0600eff6 = 0x891738cau, own = 0x060e8080u;
	for (uint32_t at : { 0x06023ca8u, 0x06023d30u })
		s.patches.push_back(literal("VF Remix: the sort's depth window from the camera itself", at, crc_0600eff6, own));
	const uint32_t crc_360 = 0x47dbed87u;
	for (uint32_t at : { 0x06023ca4u, 0x06023d2cu })
		s.patches.push_back(literal("VF Remix: the sort's depth window from the fighter's kept position", at, crc_360, 0x00000fa4u));
}

} // namespace

patch_set game_fixes(game g)
{
	patch_set s;
	if (g == game::vfremix) vfremix(s);
	return s;
}

} // namespace stv

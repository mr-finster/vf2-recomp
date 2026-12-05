// See widescreen.h and docs/widescreen.md. Ours: the replacement code below is written here, instruction by
// instruction; the only things taken from the games are addresses, lengths and the CRC-32 of the bytes replaced.
//
// VF Remix: the fighters' 3D path (master 0x060247D8, slave 0x06024C88) projects every model of both fighters every
// frame and keeps every front-facing polygon whatever its screen x; the only tests are depth range and facing.
// Polygons already reach x = -691 and 953 in the 4:3 game (docs/widescreen.md). The stage's own models (the slave's
// third copy, 0x0602508C, the fights; its fourth, 0x060253F8, the round intros and replays: the ring's edge strips)
// do have a screen box: a polygon whose four corners all have x 9 or less, or all 687 or more, is dropped
// (0x0602527C-0x060252CC, its two bounds the words at 0x060252A6/A8; the fourth copy's 17 and 671 at 0x060255FE/600).
// In the 16:9 sides that left the ring's edge cut off where it leaves the 4:3 picture, the floor's own edge showing in
// steps below it. We move the bounds out past the wider picture's edges (by its extra half-width and 10 dots).
//
// VF Kids: polygons are dropped after projection when any corner is past a box around the screen centre. The box
// comes from a table of 7 (x, y) half-sizes, picked by a setter (0x0602A98C) that copies the chosen pair into the
// literal pools of the two main polygon routines; two more routines carry a fixed box. In fights the setter picks
// entry 0 (no test); the close-ups after a round and the attract demo pick 1, 2 or 6 (x 382 = 352 + 30). We move the
// x bound out by the wider picture's extra half-width plus one more of its half-widths as a guard (the 4:3 game itself
// lost partly visible polygons at its edges), and y by the same (a ring wall near the camera in a close-up has a
// corner far below the picture and was dropped whole: stage 5's wall cut off at the 4:3 edge); the projection is unchanged.
#include "widescreen.h"
#include <cmath>

namespace stv {

namespace {

// a few SH-2 encodings (big-endian words), enough for the replacement code here
struct sh2_asm
{
	uint32_t at;                     // address of the next word
	std::vector<uint8_t> out;
	void w16(uint16_t v) { out.push_back(uint8_t(v >> 8)); out.push_back(uint8_t(v)); at += 2; }
	void w32(uint32_t v) { w16(uint16_t(v >> 16)); w16(uint16_t(v)); }
	// PC-relative loads: the displacement is checked against where the literal really is
	void mov_l_pc(uint32_t lit, int rn) { uint32_t d = (lit - ((at & ~3u) + 4)) / 4; w16(uint16_t(0xd000 | rn << 8 | (d & 0xff))); }
	void mov_w_pc(uint32_t lit, int rn) { uint32_t d = (lit - (at + 4)) / 2; w16(uint16_t(0x9000 | rn << 8 | (d & 0xff))); }
	void mova(uint32_t target) { uint32_t d = (target - ((at & ~3u) + 4)) / 4; w16(uint16_t(0xc700 | (d & 0xff))); }
	void mov_b_store(int rm, int rn) { w16(uint16_t(0x2000 | rn << 8 | rm << 4)); }        // MOV.B Rm,@Rn
	void mov_l_store(int rm, int rn) { w16(uint16_t(0x2002 | rn << 8 | rm << 4)); }        // MOV.L Rm,@Rn
	void mov_l_r0_index(int rm, int rn) { w16(uint16_t(0x000e | rn << 8 | rm << 4)); }     // MOV.L @(R0,Rm),Rn
	void add_imm(int imm, int rn) { w16(uint16_t(0x7000 | rn << 8 | (imm & 0xff))); }
	void add(int rm, int rn) { w16(uint16_t(0x300c | rn << 8 | rm << 4)); }
	void shll2(int rn) { w16(uint16_t(0x4008 | rn << 8)); }
	void shll16(int rn) { w16(uint16_t(0x4028 | rn << 8)); }
	void rts() { w16(0x000b); }
	void nop() { w16(0x0009); }
};

// len is the span the CRC was taken over; patch_set::apply skips a patch whose code isn't that long
code_patch make(const char *what, uint32_t addr, uint32_t len, uint32_t crc, std::vector<uint8_t> code)
{
	code_patch p;
	p.what = what;
	p.addr = addr;
	p.len = len;
	p.crc = crc;
	p.code = std::move(code);
	return p;
}

void vfkids(patch_set &s, int add)
{
	// 1. The box setter, 0x0602A98C-0x0602A9B7 (44 bytes: code and its literals; the table follows at 0x0602A9B8).
	//    The game's: store the index in the two flag bytes 0x06097A94/95, then copy table[index] (x in the high
	//    half-word, y in the low) to 0x0602A900 and 0x0602AB84. Ours does the same with x + add and y + add (one
	//    long literal, add << 16 | add: no carry, y stays under 1,000), in 14 instructions to the game's 15.
	//    y too: a ring or wall polygon near the camera in the close-ups has a corner far below the picture, and the
	//    test drops it whole; in the 16:9 sides that cut VF Kids' stage 5 ring wall off at the 4:3 edge.
	{
		const uint32_t at = 0x0602a98c, lit_add = 0x0602a9a8, lit_flags = 0x0602a9ac, lit_pool_a = 0x0602a9b0,
			lit_pool_b = 0x0602a9b4, table = 0x0602a9b8;
		sh2_asm a{ at, {} };
		a.mov_l_pc(lit_flags, 1);         // R1 = 0x06097A94
		a.mov_b_store(4, 1);              // flag byte for routine 0x0602A734 = index
		a.add_imm(1, 1);
		a.mov_b_store(4, 1);              // flag byte for routine 0x0602A9D4 = index
		a.mova(table);                    // R0 = table
		a.shll2(4);
		a.mov_l_r0_index(4, 0);           // R0 = table[index]: x << 16 | y
		a.mov_l_pc(lit_add, 1);           // R1 = add << 16 | add
		a.add(1, 0);                      // x += add, y += add
		a.mov_l_pc(lit_pool_a, 3);
		a.mov_l_store(0, 3);              // into the literal of routine 0x0602A734
		a.mov_l_pc(lit_pool_b, 3);
		a.rts();
		a.mov_l_store(0, 3);              // (delay slot) into the literal of routine 0x0602A9D4
		a.w32(uint32_t(add) << 16 | uint32_t(add));   // 0x0602A9A8
		a.w32(0x06097a94);                // 0x0602A9AC
		a.w32(0x0602a900);                // 0x0602A9B0
		a.w32(0x0602ab84);                // 0x0602A9B4
		s.patches.push_back(make("VF Kids: polygon box setter widens x and y", at, 44, 0xde756981u, std::move(a.out)));
	}
	// 2. The two routines with a fixed box (x 382, y 256): 0x0602E4B0 (its x at 0x0602E668) and 0x0602E66C (its x
	//    at 0x0602E84A). Each patch covers the delay-slot NOP before the literal and the literal.
	for (uint32_t lit : { 0x0602e668u, 0x0602e84au })
	{
		sh2_asm a{ lit - 2, {} };
		a.nop();
		a.w16(uint16_t(382 + add));
		s.patches.push_back(make("VF Kids: fixed polygon box x widened", lit - 2, 4, 0x803389e9u, std::move(a.out)));
		sh2_asm y{ lit + 2, {} };
		y.w16(uint16_t(256 + add));       // its y, 256 (CRC-32 of 01 00)
		s.patches.push_back(make("VF Kids: fixed polygon box y widened", lit + 2, 2, 0x58c223beu, std::move(y.out)));
	}
}

void vfremix(patch_set &s, int extra)
{
	// the stage models' screen boxes, x bounds (words): the third copy's (the literals of 0x06025282/84: 9 and 687, the
	// fights) and the fourth's (0x060255DA/DC: 17 and 671, the round intros and replays)
	const struct { uint32_t at, crc; } boxes[] = { { 0x060252a6, 0x5aca3868u }, { 0x060255fe, 0x6e26fa0cu } };
	for (const auto &b : boxes)
	{
		sh2_asm a{ b.at, {} };
		a.w16(uint16_t(int16_t(-extra - 10)));
		a.w16(uint16_t(int16_t(703 + extra + 10)));
		s.patches.push_back(make("VF Remix: a stage models' screen box widened in x", b.at, 4, b.crc, std::move(a.out)));
	}
	// The floor at every update: the VBLANK handler (0x060078C0) puts the floor's new rotation and coefficient tables
	// in (0x060061BE: flips 0x0604EFD8, copies them to VDP2, clears the pending word 0x06077208) only when the SCU DSP
	// isn't running (byte 0x0609C80D 0). When a camera keeps the master's DSP jobs running into that VBLANK every
	// update (0x0602FB0C: two programs, then a wait on the byte), the table stays pending, the routine that writes the
	// next one (0x06005E9C) skips while one is pending, and the floor stands still while the 3D moves (20 updates, then
	// a jump of up to 50 plane dots and 13% in scale). At 4:3 the ring's far corner is off the picture; in the sides it
	// is the floor's ring corner left behind, then jumping away. Ours: the test's branch (0x0600793C BF) a NOP, so the
	// tables go in at that VBLANK whatever the DSP is doing (the copy reads only the floor's own buffers, 0x06076430 up).
	sh2_asm f{ 0x0600793a, {} };
	f.w16(0x2338);   // TST R3,R3 (the game's)
	f.nop();         // was BF 0x0600794C: past the tables when the DSP runs
	s.patches.push_back(make("VF Remix: the floor's tables go in at every update, the SCU DSP running or not", 0x0600793a, 4, 0x88af8f51u, std::move(f.out)));
	// The writer then also runs where it used to skip, and its divisions (0x0607D56C: the master's divide unit, its
	// result read after the call's RTS) can take another routine's quotient when an interrupt that divides comes in
	// between: a table with the wrong scale (the matrix at half size, M far off) for one list. Ours: the division with
	// interrupts masked, a copy at 0x060E8100 (in the stretch no code or DMA touches, fixes.h; past fixes.cpp's
	// 0x060E8000-0x060E809F), and 0x0607D56C a jump there.
	//   060E8100 STC.L SR,@-R15; STC SR,R2; MOV #-16,R0; EXTU.B R0,R0; OR R0,R2; LDC R2,SR (I = 15)
	//            MOV.L @(0x060E8124),R0; SWAP.W R4,R2; MOV.L R5,@R0; EXTS.W R2,R2; MOV.L R2,@(0x10,R0); SHLL16 R4;
	//            MOV.L R4,@(0x14,R0); MOV.L @(0x14,R0),R0; LDC.L @R15+,SR; RTS; NOP; NOP; .long 0xFFFFFF00
	//   0607D56C MOV.L @(0x0607D574),R0; JMP @R0; NOP; NOP; .long 0x060E8100
	std::vector<uint8_t> div = { 0x4f, 0x03, 0x02, 0x02, 0xe0, 0xf0, 0x60, 0x0c, 0x22, 0x0b, 0x42, 0x0e, 0xd0, 0x05, 0x62, 0x49,
		0x20, 0x52, 0x62, 0x2f, 0x10, 0x24, 0x44, 0x28, 0x10, 0x45, 0x50, 0x05, 0x4f, 0x07, 0x00, 0x0b, 0x00, 0x09, 0x00, 0x09,
		0xff, 0xff, 0xff, 0x00 };
	const std::vector<uint8_t> zeros(div.size(), 0);
	s.patches.push_back(make("VF Remix: the master's divide with interrupts masked (copy)", 0x060e8100, uint32_t(div.size()),
		crc32_of(zeros.data(), zeros.size()), std::move(div)));
	s.patches.push_back(make("VF Remix: the master's divide with interrupts masked (jump)", 0x0607d56c, 12, 0x82eb54ceu,
		{ 0xd0, 0x01, 0x40, 0x2b, 0x00, 0x09, 0x00, 0x09, 0x06, 0x0e, 0x81, 0x00 }));
}

} // namespace

patch_set widescreen_patches(game g, double aspect)
{
	patch_set s;
	// both games draw 704 pixels across the 4:3 picture: half is the wider picture's half-width in those pixels
	// (469.3 at 16:9). VF Kids' x bound moves out by (half - 352) to reach the new edge, plus half as a guard: 587 at
	// 16:9, so its 382 becomes 969.
	const double half = 352.0 * aspect / (4.0 / 3.0);
	if (half <= 352.0) return s;
	const int add = int(std::ceil(2.0 * half - 352.0));
	if (add > 0x7fff - 500) return s;
	if (g == game::vfkids) vfkids(s, add);
	// VF Remix's stage box: out to the wider picture's edges (118 dots each side at 16:9) and 10 more
	if (g == game::vfremix) vfremix(s, int(std::ceil(half - 352.0)));
	return s;
}

} // namespace stv

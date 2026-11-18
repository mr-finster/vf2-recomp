// See cheats.h and docs/cheats.md. Ours: only work-RAM addresses and the games' own numbers (energies, widths) are
// used here, found with stvrun --dump/--dasm/--pc-watch and stvwatch.
#include "cheats.h"

namespace stv {

namespace {

struct ram
{
	const board &b;
	bool ok(uint32_t a, uint32_t n) const { return (a & 0xfff00000u) == 0x06000000u && (a & 0xfffff) + n <= b.wram_h.size(); }
	uint32_t r8(uint32_t a) const { return ok(a, 1) ? b.wram_h[a & 0xfffff] : 0; }
	uint32_t r16(uint32_t a) const { return ok(a, 2) ? uint32_t(b.wram_h[a & 0xfffff] << 8 | b.wram_h[(a & 0xfffff) + 1]) : 0; }
	uint32_t r32(uint32_t a) const { return r16(a) << 16 | r16(a + 2); }
};
void w16(board &b, uint32_t a, uint32_t v)
{
	if ((a & 0xfff00000u) != 0x06000000u) return;
	b.wram_h[a & 0xfffff] = uint8_t(v >> 8); b.wram_h[(a & 0xfffff) + 1] = uint8_t(v);
}
void w32(board &b, uint32_t a, uint32_t v) { w16(b, a, v >> 16); w16(b, a + 2, v); }

// Where each game keeps them
struct places
{
	uint32_t energy[2];      // each fighter's energy (16 bits)
	uint32_t full[2];        // the round's full energy for each (16 bits), as the game set it at the round's start
	uint32_t clock;          // the round's clock (32 bits, counting down)
	uint32_t ring;           // the ring's half width (16.16), checked for ring outs
	int32_t tiny, huge;      // Tiny: half the smallest ring the game has; Huge: far past any stage's floor
	int32_t own;             // the width the game set (what it computes at the round's start), for Ring back to Normal
};

// VF Remix. The round's setup (0x06012A86-0x06012D54, master): the clock 0x0609EA2C from the round time 0x0609F818
// (900 for 30 s: it counts at 30 Hz); each fighter's record from 0x0609EE00 (P1) and 0x0609EE04 (P2), energy the long
// at +0x4EC (its low 16 bits) set from 0x0609ED8C / 0x0609ED90 (160 on Normal); the ring's half width 0x0609EA3C:
// 7.0, or 2.0 when 0x0609EA10 has 0x10, or 21.0 on stage 9 (byte 0x0609EA91). The round runs while 0x0609EA10 has
// 0x10000 (0x8000 once decided, 0 between rounds; never set in attract); the game's mode long 0x06074990 is 2 in a
// game (0 in the attract intro).
places remix(const ram &m)
{
	places p{};
	for (int i = 0; i < 2; i++)
	{
		const uint32_t rec = m.r32(0x0609ee00 + 4 * i);
		p.energy[i] = m.ok(rec + 0x4ec, 4) ? rec + 0x4ee : 0;
		p.full[i] = 0x0609ed8e + 4 * i;
	}
	p.clock = 0x0609ea2c;
	p.ring = 0x0609ea3c;
	p.tiny = 0x38000;     // 3.5: half the normal ring (1.0 in the 2.0 ring, below)
	p.huge = 0x640000;    // 100.0
	p.own = (m.r32(0x0609ea10) & 0x10) ? 0x20000 : m.r8(0x0609ea91) == 9 ? 0x150000 : 0x70000;
	return p;
}
bool remix_fight(const ram &m) { return m.r32(0x06074990) == 2 && (m.r32(0x0609ea10) & 0x10000); }

// VF Kids. The round's setup (0x06016B88-0x06016BF0 and 0x060168B0, master): energy (16 bits) at 0x06062564 (P1)
// and 0x06063664 (P2), the fighters' records' +0x130, from 0x060995D8 / 0x060995DA (COM LIFE or VS LIFE: 160 by
// default against the computer); the clock 0x060E0038 in 64ths of a second (1920 for 30 s), taken down at
// 0x06005AD4 while byte 0x060E0014 has bit 0; the ring's half width 0x060E0070: STAGE WIDTH's (0x0605F948) halved
// (9.0 for 18), 9.0 in one mode (0x060E0001 2, 0x060E0000 not 3), 4.0 when 0x060E0043 has 0x10 (the deciding round after a draw). Byte 0x060E000A
// goes from 0 to 2 when the round is decided (a knockout, a ring out, time).
places kids(const ram &m)
{
	places p{};
	p.energy[0] = 0x06062564; p.energy[1] = 0x06063664;
	p.full[0] = 0x060995d8; p.full[1] = 0x060995da;
	p.clock = 0x060e0038;
	p.ring = 0x060e0070;
	p.tiny = 0x20000;     // 2.0: half of STAGE WIDTH 8's (and the deciding round's) 4.0
	p.huge = 0x640000;    // 100.0
	int32_t w = int32_t(m.r32(0x0605f948));
	if (m.r8(0x060e0001) == 2 && m.r8(0x060e0000) != 3) w = 0x120000;
	w >>= 1;
	if (m.r8(0x060e0043) & 0x10) w = 0x40000;
	p.own = w;
	return p;
}
bool kids_fight(const ram &m) { return (m.r8(0x060e0014) & 1) && m.r8(0x060e000a) == 0; }

places where(const board &b) { ram m{ b }; return b.which_game == game::vfkids ? kids(m) : remix(m); }

} // namespace

bool in_fight(const board &b)
{
	if (b.which_game == game::diehard) return false;   // (VF Remix's and VF Kids' only)
	ram m{ b };
	return b.which_game == game::vfkids ? kids_fight(m) : remix_fight(m);
}

fight_view read_fight(const board &b)
{
	if (b.which_game == game::diehard) return fight_view{ false, { -1, -1 }, { 0, 0 }, 0, 0 };
	ram m{ b };
	const places p = where(b);
	fight_view v{};
	v.fight = in_fight(b);
	for (int i = 0; i < 2; i++) { v.energy[i] = p.energy[i] ? int(int16_t(m.r16(p.energy[i]))) : -1; v.full[i] = int(int16_t(m.r16(p.full[i]))); }
	v.clock = int32_t(m.r32(p.clock));
	v.ring = int32_t(m.r32(p.ring));
	return v;
}

void fight_cheats(board &b, const cheat_options &o)
{
	if (b.which_game == game::diehard) return;
	ram m{ b };
	places p = where(b);
	// the clock's start: whenever it goes up, a round has been set up (read only; kept even with No time limit off,
	// so turning it on mid-round holds the round's own start)
	const int32_t clock = int32_t(m.r32(p.clock));
	if (clock > o.seen.clock_last) o.seen.clock_full = clock;
	o.seen.clock_last = clock;
	if (!in_fight(b)) return;
	// Ring: Tiny or Huge each frame of a round (the game sets the width once, at the round's start); Normal again puts
	// back the width the game set, if a cheat's is there
	const int32_t width = int32_t(m.r32(p.ring));
	if (p.own / 2 < p.tiny) p.tiny = p.own / 2;   // (Tiny never wider than half the round's own ring)
	if (o.ring == 1 || o.ring == 2) { const int32_t want = o.ring == 1 ? p.tiny : p.huge; if (width != want) w32(b, p.ring, uint32_t(want)); }
	else if (width == p.tiny || width == p.huge) w32(b, p.ring, uint32_t(p.own));
	// No time limit: the clock back to the round's start, before the frame shows it
	if (o.no_time && clock > 0 && clock < o.seen.clock_full) { w32(b, p.clock, uint32_t(o.seen.clock_full)); o.seen.clock_last = o.seen.clock_full; }
	if (!o.infinite && !o.one_hit) return;
	for (int i = 0; i < 2; i++)
	{
		if (!p.energy[i]) continue;
		const int full = int(int16_t(m.r16(p.full[i])));
		const int e = int(int16_t(m.r16(p.energy[i])));
		if (full <= 0 || full > 1000) continue;
		if (o.infinite >> i & 1) { if (e != full && e > 0) w16(b, p.energy[i], uint32_t(full)); }
		else if (o.one_hit && e > 1) w16(b, p.energy[i], 1);
	}
}

} // namespace stv

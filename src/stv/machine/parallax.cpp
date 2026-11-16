// See parallax.h and docs/parallax.md. Ours: the replacement code below is written here, instruction by instruction;
// the only things taken from the games are addresses, lengths, and the CRC-32 of the bytes replaced or checked.
//
// Where each game turns the camera into a scenery scroll (found with tools/stvwatch and stvrun --dasm):
//
// VF Remix, slave CPU, 0x060282AC-0x0602831B, once per 30 Hz step (then the same for the vertical scroll, left
// alone): the camera's yaw (a 16-bit angle) goes through a three-step delay (0x0609EF04 -> EF18 -> EF20), the oldest
// becomes a target of -(yaw >> 6) map pixels (1024 per turn), and the scroll (kept at 0x060FF510, 16.16) moves
// halfway to the target each time unless it is 32 or more pixels away, when it jumps there; it is written to NBG1's
// horizontal scroll register (0x25F80080, integer and fraction together).
//
// VF Kids, master CPU, in the routine at 0x060339F0, every frame: with the camera's angles at the top of its stack
// (yaw at sp+2, copied from 0x0605FB4E), 0x06033AA2-0x06033AB5 makes -(yaw << 10) (16.16: 1024 pixels per turn) for
// NBG0, to which it later adds a sideways-travel term (0x060AA708) and a zoom centring, and keeps -(yaw << 9) at
// sp+8 for NBG1, which in most stages scrolls on its own (half the rate, plus 256 pixels, with a fixed zoom); in
// stages 2, 13 and 14 (0x060E0003) NBG1 follows NBG0. Everything goes to the VDP2 through the game's register copy
// at 0x060FFBC0, sent by DMA at VBLANK.
//
// Both games are timing-sensitive: a change of a few cycles in a CPU's work per frame changes what the game does
// next (VF Kids' computer opponent, VF Remix's buffers), so nothing here adds or removes a cycle. The arithmetic is
// done by the host at each frame update, on the VDP2 registers the game has just set and before the frame is drawn:
// the game's yaw term is swapped for a running sum that adds (previous yaw - yaw) times K at each step, K being the
// map pixels per unit of angle for a backdrop at infinity: focal length (output dots per radian) times zoom (map
// pixels per dot) times 2 pi / 65536. A step of 2048 units or more (11.25 degrees: a camera cut) restarts the sum
// from the game's own value, so after each cut the panorama is where the game put it. VF Remix's halfway easing is
// left out (at the new rate it would let the scenery trail the floor); VF Kids' travel and zoom terms are kept.
// The game's RAM is left as it was, except one long VF Kids never uses (below).
#include "parallax.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <map>
#include <memory>
#include <string>

namespace stv {

namespace {

// enough of an SH-2 assembler for the code below: big-endian words, labels, PC-relative long loads fixed up at the end
struct sh2_code
{
	uint32_t base;
	std::vector<uint16_t> w;
	std::map<std::string, uint32_t> labels;
	struct fix { size_t at; std::string label; };
	std::vector<fix> fixes;

	explicit sh2_code(uint32_t at) : base(at) {}
	uint32_t pc() const { return base + uint32_t(w.size()) * 2; }
	void op(uint16_t v) { w.push_back(v); }
	void movl_pc(const std::string &l, int n) { fixes.push_back({ w.size(), l }); op(uint16_t(0xd000 | n << 8)); }   // MOV.L @(disp,PC),Rn
	void mov(int m, int n) { op(uint16_t(0x6003 | n << 8 | m << 4)); }
	void movl_store_disp(int m, int d, int n) { op(uint16_t(0x1000 | n << 8 | m << 4 | (d / 4))); } // MOV.L Rm,@(d,Rn)
	void movw_load_r0(int d, int m) { op(uint16_t(0x8500 | m << 4 | (d / 2))); }                // MOV.W @(d,Rm),R0
	void add(int m, int n) { op(uint16_t(0x300c | n << 8 | m << 4)); }
	void neg(int m, int n) { op(uint16_t(0x600b | n << 8 | m << 4)); }
	void shll8(int n) { op(uint16_t(0x4018 | n << 8)); }

	// the bytes, exactly `len` of them, or nothing if anything doesn't fit
	std::vector<uint8_t> finish(uint32_t len)
	{
		bool bad = pc() != base + len;
		for (const fix &f : fixes)
		{
			auto it = labels.find(f.label);
			const uint32_t at = base + uint32_t(f.at) * 2;
			if (it == labels.end() || (it->second & 3)) { bad = true; continue; }
			const int32_t d = int32_t(it->second - ((at & ~3u) + 4)) / 4;
			if (d < 0 || d > 255) bad = true;
			w[f.at] = uint16_t(w[f.at] | (d & 0xff));
		}
		std::vector<uint8_t> out;
		if (bad) return out;
		for (uint16_t v : w) { out.push_back(uint8_t(v >> 8)); out.push_back(uint8_t(v)); }
		return out;
	}
};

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

constexpr double two_pi = 6.283185307179586;

uint32_t rd32(const std::vector<uint8_t> &m, uint32_t a) { a &= 0xffffc; return uint32_t(m[a]) << 24 | uint32_t(m[a + 1]) << 16 | uint32_t(m[a + 2]) << 8 | m[a + 3]; }
void wr32(std::vector<uint8_t> &m, uint32_t a, uint32_t v) { a &= 0xffffc; m[a] = uint8_t(v >> 24); m[a + 1] = uint8_t(v >> 16); m[a + 2] = uint8_t(v >> 8); m[a + 3] = uint8_t(v); }
uint32_t reg32(const board &b, int o) { return uint32_t(b.vdp2_regs[size_t(o / 2)]) << 16 | b.vdp2_regs[size_t(o / 2 + 1)]; }
void set_reg32(board &b, int o, uint32_t v) { b.vdp2_regs[size_t(o / 2)] = uint16_t(v >> 16); b.vdp2_regs[size_t(o / 2 + 1)] = uint16_t(v); }
bool is_cut(int16_t step) { return step >= 2048 || step <= -2048; }

// The floor (RBG0, rotation parameter A with its coefficient table) as the VDP2 registers and VRAM have it now:
// the plane point an output dot shows (vdp2_draw's rot_begin and coefficient read, in floating point), and the
// floor's turn between two frames, h: where the floor at the horizon (infinitely far) moved on screen, in output
// dots, from two lines' motion (a line's point moves h + c / k, k its coefficient: tools/parallax.cpp).
struct floor_view
{
	double xst = 0, yst = 0, zst = 0, dxst = 0, dyst = 0, dx = 0, dy = 0, M[6] = {}, px = 0, py = 0, pz = 0, cx = 0, cy = 0, cz = 0;
	double mx = 0, my = 0, kx = 1, ky = 1, kast = 0, dkast = 0;
	bool ok = false, use_k = false;
	int kmode = 0, ksize = 0, vs = 0, hs = 0, height = 224;
	uint32_t kbase = 0;
	std::vector<double> k;      // each line's coefficient (NaN: the line is off)

	static double sx(uint32_t v, uint32_t keep, uint32_t sign, uint32_t ext) { return double(int32_t((v & keep) | ((v & sign) ? ext : 0))) / 65536.0; }
	explicit floor_view(const board &b)
	{
		auto R = [&](int o) { return b.vdp2_regs[size_t(o / 2)]; };
		auto v32 = [&](uint32_t a) { a &= 0x7fffc; return uint32_t(b.vdp2_vram[a]) << 24 | uint32_t(b.vdp2_vram[a + 1]) << 16 | uint32_t(b.vdp2_vram[a + 2]) << 8 | b.vdp2_vram[a + 3]; };
		if (!(R(0x020) & 0x10)) return;   // RBG0 on (rotation parameter A: the floor, whatever window picks B)
		const uint16_t tvmd = R(0x000);
		vs = ((tvmd >> 6) & 3) == 3 ? 1 : 0;
		hs = (tvmd & 2) ? 1 : 0;
		height = (((tvmd >> 4) & 1) ? 240 : 224) << vs;
		const uint32_t ta = ((((uint32_t(R(0x0bc) & 7) << 16) | R(0x0be)) << 1) & ~0x80u);
		auto v = [&](int j) { return v32(ta + uint32_t(j) * 4); };
		xst = sx(v(0), 0x1fffffc0, 0x10000000, 0xe0000000); yst = sx(v(1), 0x1fffffc0, 0x10000000, 0xe0000000);
		zst = sx(v(2), 0x1fffffc0, 0x10000000, 0xe0000000);
		dxst = sx(v(3), 0x0007ffc0, 0x00040000, 0xfff80000); dyst = sx(v(4), 0x0007ffc0, 0x00040000, 0xfff80000);
		dx = sx(v(5), 0x0007ffc0, 0x00040000, 0xfff80000); dy = sx(v(6), 0x0007ffc0, 0x00040000, 0xfff80000);
		for (int j = 0; j < 6; j++) M[j] = sx(v(7 + j), 0x000fffc0, 0x00080000, 0xfff00000);
		auto s14 = [](uint32_t x) { return double(int16_t(uint16_t(x << 2)) >> 2); };
		px = s14(v(13) >> 16); py = s14(v(13) & 0xffff); pz = s14(v(14) >> 16);
		cx = s14(v(15) >> 16); cy = s14(v(15) & 0xffff); cz = s14(v(16) >> 16);
		mx = sx(v(17), 0x3fffffc0, 0x20000000, 0xc0000000); my = sx(v(18), 0x3fffffc0, 0x20000000, 0xc0000000);
		kx = sx(v(19), 0x00ffffff, 0x00800000, 0xff000000); ky = sx(v(20), 0x00ffffff, 0x00800000, 0xff000000);
		kast = double(v(21) & 0xffffffc0) / 65536.0; dkast = sx(v(22), 0x03ffffc0, 0x02000000, 0xfc000000);
		const uint16_t ktctl = R(0x0b4), ktaof = R(0x0b6);
		use_k = ktctl & 1;
		kmode = (ktctl >> 2) & 3;
		ksize = (ktctl >> 1) & 1;
		kbase = ksize == 0 ? (ktaof & 3) * 0x40000 : (ktaof & 7) * 0x20000;
		k.assign(size_t(height), std::nan(""));
		for (int line = 0; line < height; line++)
		{
			if (!use_k) { k[size_t(line)] = 1; continue; }
			const uint32_t idx = uint32_t(int64_t((kast + dkast * double(line >> vs)) * 65536.0) >> 16);
			if (ksize == 0)
			{
				const uint32_t c = v32(kbase + idx * 4);
				if (!(c >> 31)) k[size_t(line)] = double(int32_t((c & 0x00ffffff) | ((c & 0x00800000) ? 0xff000000 : 0))) / 65536.0;
			}
			else
			{
				const uint32_t a = kbase + idx * 2;
				uint32_t c = v32(a & ~3u);
				c = (a & 2) ? (c & 0xffff) : (c >> 16);
				if (!(c & 0x8000)) k[size_t(line)] = double(int16_t(uint16_t(c << 1)) >> 1) / 1024.0;
			}
		}
		ok = true;
	}
	bool point(double x, int line, double &X, double &Y) const
	{
		if (line < 0 || line >= height || std::isnan(k[size_t(line)])) return false;
		const double vv = double(line >> vs);
		const double ax = xst + dxst * vv - px, ay = yst + dyst * vv - py, az = zst - pz;
		const double xsp = M[0] * ax + M[1] * ay + M[2] * az, ysp = M[3] * ax + M[4] * ay + M[5] * az;
		double kxx = kx, kyy = ky;
		if (use_k) { const double c = k[size_t(line)]; if (kmode == 0) kxx = kyy = c; else if (kmode == 1) kxx = c; else if (kmode == 2) kyy = c; }
		const double xp = M[0] * (px - cx) + M[1] * (py - cy) + M[2] * (pz - cz) + cx + mx;
		const double yp = M[3] * (px - cx) + M[4] * (py - cy) + M[5] * (pz - cz) + cy + my;
		const double h = x / double(1 << hs);
		X = kxx * (xsp + (M[0] * dx + M[1] * dy) * h) + xp;
		Y = kyy * (ysp + (M[3] * dx + M[4] * dy) * h) + yp;
		return true;
	}
	// where plane point (X, Y) is on screen, among lines y0..y1: the dot (fractional) and line nearest it
	bool find(double X, double Y, int y0, int y1, double &bx, int &by) const
	{
		double best = 1e30;
		for (int y = std::max(y0, 0); y <= std::min(y1, height - 1); y++)
		{
			double X0, Y0, X1, Y1;
			if (!point(0, y, X0, Y0) || !point(1000, y, X1, Y1)) continue;
			const double ux = (X1 - X0) / 1000, uy = (Y1 - Y0) / 1000, uu = ux * ux + uy * uy;
			if (uu <= 0) continue;
			const double t = ((X - X0) * ux + (Y - Y0) * uy) / uu;
			const double ex = X0 + ux * t - X, ey = Y0 + uy * t - Y, e = ex * ex + ey * ey;
			if (e < best) { best = e; bx = t; by = y; }
		}
		return best < 1e29;
	}
	// the floor's first line on (the horizon side), or -1
	int first_line() const
	{
		for (int y = 0; y < int(k.size()); y++) if (!std::isnan(k[size_t(y)]) && k[size_t(y)] > 0) return y;
		return -1;
	}
};

// the floor's turn from view a to view b (output dots; false when it can't be told, as at a cut)
bool floor_turn(const floor_view &a, const floor_view &b, double &h)
{
	if (!a.ok || !b.ok || a.height != b.height) return false;
	const int top = a.first_line();
	if (top < 0) return false;
	const int span = a.height - top;
	const int l1 = top + span / 6, l2 = top + span * 3 / 4;   // a far line and a near one
	const double x0 = 176.0 * (1 << a.hs);                   // the middle of the screen
	double X1, Y1, X2, Y2, b1, b2;
	int y1, y2;
	if (!a.point(x0, l1, X1, Y1) || !a.point(x0, l2, X2, Y2)) return false;
	if (!b.find(X1, Y1, l1 - 40, l1 + 40, b1, y1) || !b.find(X2, Y2, l2 - 40, l2 + 40, b2, y2)) return false;
	const double k1 = a.use_k ? a.k[size_t(l1)] : 1, k2 = a.use_k ? a.k[size_t(l2)] : 1;
	if (!(k1 > 0) || !(k2 > 0) || std::fabs(1 / k1 - 1 / k2) < 1e-9) return false;
	const double f1 = b1 - x0, f2 = b2 - x0;
	const double c = (f1 - f2) / (1 / k1 - 1 / k2);
	h = f1 - c / k1;
	return std::isfinite(h);
}

// The floor's rotation parameter table A (24 longs) as VRAM has it now: compared from frame to frame, it tells whether
// the game moved its floor (it writes the table when it runs, not when it runs late)
std::array<uint32_t, 24> floor_table(const board &b)
{
	std::array<uint32_t, 24> t{};
	const uint32_t ta = ((((uint32_t(b.vdp2_regs[0x0bc / 2] & 7) << 16) | b.vdp2_regs[0x0be / 2]) << 1) & ~0x80u);
	for (size_t j = 0; j < t.size(); j++)
	{
		const uint32_t a = (ta + uint32_t(j) * 4) & 0x7fffc;
		t[j] = uint32_t(b.vdp2_vram[a]) << 24 | uint32_t(b.vdp2_vram[a + 1]) << 16 | uint32_t(b.vdp2_vram[a + 2]) << 8 | b.vdp2_vram[a + 3];
	}
	return t;
}

// VF Remix. The focal length is the floor's (rotation parameter A: screen distance Zst - Pz = -854.5 counter units,
// one unit per two output dots across, tilted by the camera's pitch): 1,709 output dots per radian, the median over
// play (1,642-1,723). NBG1's zoom is a constant 0x74 / 256 = 0.453 map pixels per dot.
//
// No code is changed. At each frame update, when NBG1's scroll register holds what the game's routine last wrote
// (0x060FF510), the host writes its own value there instead, from the yaw the routine took (the middle of the delay,
// now at 0x0609EF20: one step newer than the oldest the game uses, since with the easing gone the oldest would trail
// the floor by one 30 Hz step). The game's own variables are untouched.
struct remix_state
{
	bool have = false;
	uint16_t prev = 0;
	int32_t sum = 0;
	uint32_t ours = 0;               // what we last put in the register
	int since = 0;                   // frame updates since then
};

void vfremix(patch_set &s)
{
	const double focal = 1709.0, zoom = 116.0 / 256.0;
	const int32_t K = int32_t(std::lround(focal * zoom * two_pi));   // 16.16 map pixels per angle unit: 4866 (the game: 1024)
	auto st = std::make_shared<remix_state>();
	s.each_frame.push_back([st, K](board &b) {
		// only with the game's routine loaded (its 112 bytes, as the game has them)
		if (crc32_of(b.wram_h.data() + 0x0282ac, 0x70) != 0x69550b61u) { st->have = false; return; }
		const uint32_t reg = reg32(b, 0x080);
		if (reg != rd32(b.wram_h, 0x060ff510))   // not the routine's
		{
			// Already ours: kept until the routine writes again. Or the master CPU's copy of its register table
			// (0x20 bytes from 0x060763D0 to 0x25F80080, code at 0x0600A2D6; NBG1's scroll is 0 there), which the
			// routine undoes at its next step: with board timing it comes every 2-5 frames in some fights. Ours goes
			// back in, or the scenery jumps to scroll 0 for a frame. Only that copy's value, and only within 30 frame
			// updates of our last write (half a second; past that the routine has stopped, as at a scene change):
			// the game's other writes (a scroll of a pixel a frame early in attract, say) are left as the game made them.
			if (st->have && ++st->since <= 30 && reg != st->ours && reg == rd32(b.wram_h, 0x060763d0)) set_reg32(b, 0x080, st->ours);
			return;
		}
		st->since = 0;
		const uint16_t yaw = uint16_t(rd32(b.wram_h, 0x0609ef20));
		const int16_t step = int16_t(uint16_t(st->prev - yaw));
		st->prev = yaw;
		if (!st->have || is_cut(step))
		{
			st->have = true;
			st->sum = -int32_t(uint32_t(yaw >> 6) << 16);   // the game's target
		}
		else st->sum = int32_t(uint32_t(st->sum) + uint32_t(int32_t(step) * K));
		// kept in -1024..0 pixels, the part of the map the game shows (the panorama repeats every 1024)
		st->ours = uint32_t(st->sum) | 0xfc000000u;
		set_reg32(b, 0x080, st->ours);
	});
}

// VF Kids. The code patch rewrites 0x06033AA2-0x06033AB5 as ten instructions of the same kinds as the game's ten (one
// cycle each), computing the same values in the same registers, with one of them storing the game's -(yaw << 9) also
// into 0x060AA70C (R6 + 4: R6 is 0x060AA708 there), a long the game zeroes when it loads and never uses afterwards.
// Checked: with the patch and the host step on, work RAM, VDP1 and VDP2 memory and every VDP2 register but the two
// scrolls are identical, frame for frame, to a run without them, in attract, play, versus and the test mode.
//
// At each frame update the host takes that value (and puts back an odd value, which -(yaw << 9) never is, so a frame
// where the routine didn't run is left alone), and swaps the yaw term in the scrolls the game set for its own sums.
// The focal length is the floor's: Zst - Pz = -350 counter units at 0.821 units per counter step, one step per two
// output dots: 853-856 output dots per radian over play (855 used). The zoom is each layer's, from its register.
struct kids_state
{
	bool have = false;
	uint16_t prev = 0;
	int32_t sum0 = 0, sum1 = 0;
	uint32_t game70 = 0, game80 = 0;   // NBG0's and NBG1's horizontal scrolls as the game last set them
	uint32_t ours70 = 0, ours80 = 0;   // and as we put them in their place
};

void vfkids(patch_set &s)
{
	const uint32_t slot = 0x060aa70c;
	{
		const uint32_t at = 0x06033aa2, len = 0x14;
		sh2_code a(at);
		a.movw_load_r0(2, 15);        // R0 = yaw (sp+2), sign-extended as the game's MOV.W
		a.mov(0, 1);
		a.labels["game_lit"] = 0x06033bf8;
		a.movl_pc("game_lit", 0);     // R0 = the game's literal (0x060502C4), as the game
		a.shll8(1);
		a.add(1, 1);
		a.neg(1, 1);                  // R1 = -(yaw << 9)
		a.movl_store_disp(1, 8, 15);  // to sp+8, as the game
		a.movl_store_disp(1, int(slot - 0x060aa708), 6);   // and for the host
		a.mov(1, 7);
		a.add(7, 7);                  // R7 = -(yaw << 10), as the game
		auto code = a.finish(len);
		if (code.empty()) return;
		s.patches.push_back(make("VF Kids: the scenery's yaw term kept for the host (same timing)", at, len, 0x1e9aef79u, std::move(code)));
	}
	if (s.patches.empty()) return;
	const std::vector<uint8_t> ours = s.patches.back().code;
	const int64_t C = std::lround(855.0 * two_pi);   // K = C * zoom: 2420..3490 for zooms 0.45..0.65 (the game: 1024)
	auto st = std::make_shared<kids_state>();
	s.each_frame.push_back([st, C, ours](board &b) {
		// only with our code in place (so never before the game is loaded, nor after it is replaced)
		if (!std::equal(ours.begin(), ours.end(), b.wram_h.begin() + 0x033aa2)) { st->have = false; return; }
		// What the scroll registers hold. The game sends them with the rest of its register copy (0x060FFBC0) by DMA
		// at VBLANK, but not at every frame: when it runs late, a frame can go by with no DMA (the registers still
		// hold what we wrote), or with its copy sent again although its routine didn't run (the registers hold the
		// game's own scroll again). Ours must stay in place in both cases, or the picture jumps to the game's
		// panorama for a frame (docs/parallax.md).
		const uint32_t r70 = reg32(b, 0x070), r80 = reg32(b, 0x080);
		if (st->have && r70 == st->ours70 && r80 == st->ours80) return;   // nothing sent since our write: the yaw waits for the game's copy
		const uint32_t v = rd32(b.wram_h, slot);
		if (v & 1)                                    // the routine didn't run since the last frame
		{
			if (st->have)
			{
				if (r70 == st->game70) set_reg32(b, 0x070, st->ours70);   // the game's copy sent again
				if (r80 == st->game80) set_reg32(b, 0x080, st->ours80);
			}
			return;
		}
		wr32(b.wram_h, slot, 1);
		const int32_t game1 = int32_t(v), game0 = int32_t(uint32_t(v) << 1);   // the game's -(yaw << 9), -(yaw << 10)
		const uint16_t yaw = uint16_t((0u - uint32_t(game1)) >> 9);
		const int16_t step = int16_t(uint16_t(st->prev - yaw));
		st->prev = yaw;
		int32_t out0 = game0, out1 = game1;
		if (!st->have || is_cut(step))
		{
			st->have = true;
			st->sum0 = game0;
			st->sum1 = game1;
		}
		else
		{
			// last frame's sums (the floor follows the camera a frame after the game's scenery does), then this step
			out0 = st->sum0;
			out1 = st->sum1;
			const int64_t k0 = (int64_t(reg32(b, 0x078) & 0x7ffff) * C) >> 16, k1 = (int64_t(reg32(b, 0x088) & 0x7ffff) * C) >> 16;
			st->sum0 = int32_t(uint32_t(st->sum0) + uint32_t(int64_t(step) * k0));
			st->sum1 = int32_t(uint32_t(st->sum1) + uint32_t(int64_t(step) * k1));
		}
		st->game70 = r70;
		st->game80 = r80;
		st->ours70 = st->game70 - uint32_t(game0) + uint32_t(out0);
		const uint8_t stage = b.wram_h[0x0e0003];
		if (stage == 2 || stage == 13 || stage == 14) st->ours80 = st->game80 - uint32_t(game0) + uint32_t(out0);
		else st->ours80 = st->game80 - uint32_t(game1) + uint32_t(out1);
		set_reg32(b, 0x070, st->ours70);
		set_reg32(b, 0x080, st->ours80);
	});
}

} // namespace

namespace {

// STV_PARALLAX_LOG=1 (tests): after the host step, a line per frame update on stderr: the VBLANK count, NBG0's and
// NBG1's horizontal scroll registers (hex, 16.16), the floor's turn since the last frame update in output dots
// ("-" when it can't be told), and 1 when the floor's rotation table changed since then. tools/parallax_check.py reads it: stalls (scenery still while the floor turns) and
// jumps (scenery out and back).
void add_log(patch_set &s)
{
	auto prev = std::make_shared<std::unique_ptr<floor_view>>();
	auto table = std::make_shared<std::array<uint32_t, 24>>();
	s.each_frame.push_back([prev, table](board &b) {
		auto fv = std::make_unique<floor_view>(b);
		double h = 0;
		const bool ok = *prev && floor_turn(**prev, *fv, h);
		*prev = std::move(fv);
		const std::array<uint32_t, 24> t = floor_table(b);
		const bool moved = t != *table;
		*table = t;
		char hs[32] = "-";
		if (ok) std::snprintf(hs, sizeof hs, "%.3f", h);
		std::fprintf(stderr, "PL %llu %08x %08x %s %d\n", (unsigned long long)b.frame, reg32(b, 0x070), reg32(b, 0x080), hs, int(moved));
	});
}

} // namespace

patch_set parallax_patches(game g)
{
	patch_set s;
	if (g == game::vfremix) vfremix(s);
	else vfkids(s);
	if (std::getenv("STV_PARALLAX_LOG")) add_log(s);
	return s;
}

} // namespace stv

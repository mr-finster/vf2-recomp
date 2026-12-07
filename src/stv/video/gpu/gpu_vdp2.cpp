// See gpu_vdp2.h. Each function names the vdp2_draw.cpp function it follows (that file says which MAME 0.289 behaviour
// each one reproduces, and what the hardware does where a quirk flag differs).
#include "gpu_vdp2.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace stv {

using namespace gpu;

namespace {

inline uint32_t rgb(int r, int g, int b) { return uint32_t(r) << 16 | uint32_t(g) << 8 | uint32_t(b); }
inline int pal5(int v) { return (v << 3) | (v >> 2); }
inline uint32_t from555(uint32_t d) { return rgb(pal5(d & 0x1f), pal5((d >> 5) & 0x1f), pal5((d >> 10) & 0x1f)); }
inline int32_t mul16(int32_t a, int32_t b) { return int32_t((int64_t(a) * int64_t(b)) >> 16); }
inline int32_t wadd(int32_t a, int32_t b) { return int32_t(uint32_t(a) + uint32_t(b)); }
inline int32_t wadd(int32_t a, int32_t b, int32_t c) { return wadd(wadd(a, b), c); }
inline int32_t wsub(int32_t a, int32_t b) { return int32_t(uint32_t(a) - uint32_t(b)); }
inline int32_t sext(uint32_t v, int bits) { return int32_t(v << (32 - bits)) >> (32 - bits); }

enum blend_t { blend_none, blend_alpha, blend_add };
enum : uint32_t { dot_spr = 1u << 28, dot_scc = 1u << 29 };
enum : uint16_t { f_cce = 1, f_coe = 2, f_cosel = 4, f_shaden = 8, f_doshad = 16, f_selfshad = 32, f_isrgb = 64, f_lce = 128, f_layercce = 256 };

struct window_ctl { int logic = 0; bool en[3] = {}, area[3] = {}; };
window_ctl window_of(uint16_t wc, bool sprite_window)
{
	window_ctl w;
	w.logic = (wc >> 7) & 1;
	w.en[0] = (wc >> 1) & 1; w.area[0] = wc & 1;
	w.en[1] = (wc >> 3) & 1; w.area[1] = (wc >> 2) & 1;
	if (sprite_window) { w.en[2] = (wc >> 5) & 1; w.area[2] = (wc >> 4) & 1; }
	return w;
}
uint32_t pack(const window_ctl &w)
{
	uint32_t v = uint32_t(w.logic & 1);
	for (int i = 0; i < 3; i++) { if (w.en[i]) v |= 2u << i; if (w.area[i]) v |= 16u << i; }
	return v;
}

struct tile_layer
{
	int name = 0;
	bool enabled = false, opaque = false;
	bool hud = false;
	int blend = blend_none, alpha = 0;
	bool cc = false;
	int depth = 0, tile_size = 0, bitmap = 0;
	uint16_t map_offset[16] = {};
	int map_count = 4;
	int pnd = 0, cnsm = 0, splt = 0, spcn = 0;
	int16_t scrollx = 0, scrolly = 0;
	uint32_t fracx = 0, fracy = 0;
	uint32_t incx = 0x10000, incy = 0x10000;
	int ls_x = 0, ls_y = 0, ls_zoom = 0, vcs = 0, ls_interval = 0;
	uint32_t ls_table = 0;
	int plane_size = 0, caos = 0, fade = 0;
	bool pal_fade = true;
	window_ctl win;
	int prio = 0, ratio = 0, priomode = 0, ccmode = 0;
	uint8_t sfcode = 0;
	uint32_t pattern_bits = 0;
	uint16_t flags = 0;
	int pgtiles = 64, pgsize_dwords = 0, mapw = 512, maph = 512, mptiles_x = 0, mptiles_y = 0, plsize_bytes = 0;
	int32_t base[16] = {};
};

struct pattern { uint32_t code = 0, pal = 0, pen_base = 0, bits = 0; int flip = 0; };

struct rot_table
{
	int32_t xst, yst, zst, dxst, dyst, dx, dy, A, B, C, D, E, F, px, py, pz, cx, cy, cz, mx, my, kx, ky;
	uint32_t kast;
	int32_t dkast, dkax;
};

struct line_scroll { std::vector<int16_t> sx, sy; std::vector<uint32_t> ix; std::vector<int64_t> x16, y16; };

struct rot_layer
{
	tile_layer L;
	int rp = 1;
	rot_table t{};
	bool rotated = true, mode3 = false;
	int planex = 0, planey = 0, prx = 0, pry = 0;
	int32_t clipxmask = 0, clipymask = 0;
	bool use_coeff = false;
	int coeff_mode = 0, coeff_size = 0;
	uint32_t coeff_offset = 0;
	bool coeff_cram = false;
	int32_t dx = 0, dy = 0, xp = 0, yp = 0;
	int blend = blend_none;
	int plane = -1;
	line_scroll flat;
	int win_x0 = -(1 << 30), win_x1 = 1 << 30, win_y0 = 0, win_y1 = 1 << 30;
	bool skip = false;
	int fallback = -1;
	window_ctl roz_win, rp_win;
	bool mixed = false;   // smooth motion: its table blended between two packets (gpu_vdp2::mix_from, mix_to), its coefficients too
	// the floor as one plane (gpu_vdp2::floor_plane, fit_floor): the coefficient as 1 / (fit_a + fit_b * entry), entry
	// the table's (16.16, between its lines too), in place of the table's own rounded entries
	bool fit = false;
	double fit_a = 0, fit_b = 0;
};

} // namespace

struct gpu_vdp2::frame
{
	const mame_quirks &q;
	const uint16_t *regs = nullptr;
	const uint8_t *vram = nullptr, *cram = nullptr;
	int n = 1, width = 0, height = 0;
	int ml = 0, mr = 0;                        // widescreen: native dots drawn left of 0 and right of width-1
	int lsmd = 0, hres = 0;
	bool hw_mix = false;
	// a window edge at the 4:3 picture's edge moves out to the widescreen picture's edge (vdp2_draw: extend)
	void extend(int &sx, int &ex) const
	{
		if (!ml && !mr) return;
		if (sx <= 0) sx = -ml;
		if (ex >= width - 1) ex = width - 1 + mr;
	}

	explicit frame(const mame_quirks &quirks) : q(quirks) {}

	uint16_t R(int byte) const { return regs[(byte >> 1) & 0xff]; }
	uint32_t vram32(uint32_t dword) const { const uint8_t *m = vram + ((dword * 4) & 0xffffc); return uint32_t(m[0]) << 24 | uint32_t(m[1]) << 16 | uint32_t(m[2]) << 8 | m[3]; }
	uint16_t vram16(uint32_t byte) const { byte &= 0xffffe; return uint16_t(vram[byte] << 8 | vram[byte + 1]); }
	uint32_t cram32(uint32_t dword) const
	{
		if (dword >= 0x400) return 0;
		const uint8_t *m = cram + dword * 4;
		return uint32_t(m[0]) << 24 | uint32_t(m[1]) << 16 | uint32_t(m[2]) << 8 | m[3];
	}
	bool vram8mbit() const { return R(0x006) & 0x8000; }

	// vdp2_draw: offset
	uint32_t offset(uint32_t c, int sel) const
	{
		const uint16_t cr = R(sel ? 0x11a : 0x114), cg = R(sel ? 0x11c : 0x116), cb = R(sel ? 0x11e : 0x118);
		const int neg = (sel && q.offset_b_off_by_one) ? 0xff : 0x100;
		auto ch = [&](int v, uint16_t reg) { v = (reg & 0x100) ? v - (neg - (reg & 0xff)) : (reg & 0xff) + v; return std::clamp(v, 0, 0xff); };
		return rgb(ch(int((c >> 16) & 0xff), cr), ch(int((c >> 8) & 0xff), cg), ch(int(c & 0xff), cb));
	}

	// vdp2_draw: palette
	void palette(std::vector<uint32_t> &pens) const
	{
		pens.assign(2048 * 3, 0);
		const int crmd = (R(0x00e) >> 12) & 3;
		for (int i = 0; i < 2048; i++)
		{
			uint32_t c, msb;
			if (crmd >= 2)
			{
				const uint32_t d = cram32(uint32_t(i & 0x3ff));
				c = rgb(int(d & 0xff), int((d >> 8) & 0xff), int((d >> 16) & 0xff));
				msb = d >> 31;
			}
			else
			{
				const int w = crmd == 0 ? (i & 0x3ff) : (i & 0x7ff);
				const uint32_t d = uint32_t(cram[w * 2] << 8 | cram[w * 2 + 1]);
				c = from555(d);
				msb = (d >> 15) & 1;
			}
			pens[size_t(i)] = c | (msb << 24);
			pens[size_t(i) + 2048] = offset(c, 0);
			pens[size_t(i) + 4096] = offset(c, 1);
		}
	}

	// vdp2_draw: window_coords
	void window_coords(int w, int y, int &sx, int &ex, int &sy, int &ey) const
	{
		const int b = w ? 8 : 0;
		const bool dd = (lsmd & 3) == 3;
		sy = R(0x0c2 + b) & (dd ? 0x7ff : 0x3ff);
		ey = R(0x0c6 + b) & (dd ? 0x7ff : 0x3ff);
		const uint16_t lw = R(w ? 0x0dc : 0x0d8);
		if (lw & 0x8000)
		{
			const uint32_t mask = vram8mbit() ? 0x7ffff : 0x3ffff;
			const uint32_t table = (uint32_t(lw & 7) << 16 | (R(w ? 0x0de : 0x0da) & 0xfffe));
			const uint32_t d = vram32((((table & mask) * 2) >> 2) + uint32_t(y >> (lsmd == 3 ? 1 : 0)));
			sx = int((d >> 16) & 0x3ff);
			ex = int(d & 0x3ff);
			return;
		}
		const int rsx = R(0x0c0 + b), rex = R(0x0c4 + b);
		switch (hres & 6)
		{
		case 0: sx = (rsx & 0x3fe) >> 1; ex = (rex & 0x3fe) >> 1; break;
		case 2: sx = rsx & 0x3ff; ex = rex & 0x3ff; break;
		case 4: sx = rsx & 0x1ff; ex = rex & 0x1ff; sy = R(0x0c2 + b) & 0x3ff; ey = R(0x0c6 + b) & 0x3ff; break;
		case 6: sx = (rsx & 0x1ff) << 1; ex = (rex & 0x1ff) << 1; sy = R(0x0c2 + b) & 0x3ff; ey = R(0x0c6 + b) & 0x3ff; break;
		}
	}

	// vdp2_draw: cycle_ok, fade_control, cc_alpha, mixer_setup, nbg, blend_of, prepare
	bool cycle_ok(int pnmdr, int cpdr, int bitmap) const
	{
		int ok = bitmap ? 1 : 0;
		for (int i = 0; i < 8; i++)
		{
			const uint16_t r = R(0x010 + i * 2);
			for (int s = 0; s < 16; s += 4)
			{
				if (((r >> s) & 0xf) == pnmdr) ok |= 1;
				if (((r >> s) & 0xf) == cpdr) ok |= 2;
			}
		}
		return ok == 3;
	}
	int fade_control(int en, int sel) const
	{
		int f = en | (sel << 1);
		if (f & 1)
		{
			const int b = (f & 2) ? 0x11a : 0x114;
			if ((R(b) & 0x1ff) == 0 && (R(b + 2) & 0x1ff) == 0 && (R(b + 4) & 0x1ff) == 0) f = 0;
		}
		return f;
	}
	static int cc_alpha(int ccrt) { return ((0x1f - ccrt) * 0xff) / 0x1f; }

	void mixer_setup(tile_layer &L, int k, int prio, int ccrt, uint16_t pncn) const
	{
		const uint16_t cccr = R(0x0ec), sfprmd = R(0x0ea), sfccmd = R(0x0ee), sfsel = R(0x024), sfcode = R(0x026);
		L.prio = prio;
		L.ratio = ccrt & 0x1f;
		L.priomode = (sfprmd >> (k * 2)) & 3;
		if (L.priomode == 3) L.priomode = 0;
		const bool ccen = (cccr >> k) & 1;
		L.ccmode = ccen ? (sfccmd >> (k * 2)) & 3 : 0;
		L.sfcode = uint8_t(((sfsel >> k) & 1) ? sfcode >> 8 : sfcode);
		L.pattern_bits = ((pncn >> 9) & 1 ? dot_spr : 0) | ((pncn >> 8) & 1 ? dot_scc : 0);
		L.flags = 0;
		if ((R(0x110) >> k) & 1) L.flags |= f_coe;
		if ((R(0x112) >> k) & 1) L.flags |= f_cosel;
		if ((R(0x0e2) >> k) & 1) L.flags |= f_shaden;
		if ((R(0x0e8) >> k) & 1) L.flags |= f_lce;
		if (ccen) L.flags |= f_layercce;
		if (ccen && L.ccmode == 0) L.flags |= f_cce;
		L.pal_fade = !hw_mix;
	}

	tile_layer nbg(int k) const
	{
		tile_layer L;
		const uint16_t bgon = R(0x020), chcta = R(0x028), chctb = R(0x02a), cccr = R(0x0ec), clofen = R(0x110), clofsl = R(0x112);
		const uint16_t mpofn = R(0x03c), plsz = R(0x03a), cra = R(0x0e4);
		L.name = k;
		const uint16_t pncn = R(0x030 + k * 2);
		const uint16_t wctl = R(k < 2 ? 0x0d0 : 0x0d2) >> ((k & 1) * 8);
		const uint16_t ccr = R(k < 2 ? 0x108 : 0x10a) >> ((k & 1) * 8);
		L.cc = (cccr >> k) & 1;
		L.alpha = cc_alpha(ccr & 0x1f);
		L.opaque = (bgon >> (8 + k)) & 1;
		L.pnd = pncn >> 15;
		L.cnsm = (pncn >> 14) & 1;
		L.splt = (pncn >> 5) & 7;
		L.spcn = pncn & 0x1f;
		const int mp = (mpofn >> (k * 4)) & 3;
		const uint16_t ab = R(0x040 + k * 4), cd = R(0x042 + k * 4);
		L.map_offset[0] = uint16_t((ab & 0x3f) | mp << 6);
		L.map_offset[1] = uint16_t(((ab >> 8) & 0x3f) | mp << 6);
		L.map_offset[2] = uint16_t((cd & 0x3f) | mp << 6);
		L.map_offset[3] = uint16_t(((cd >> 8) & 0x3f) | mp << 6);
		L.map_count = 4;
		L.caos = (cra >> (k * 4)) & 7;
		L.fade = fade_control((clofen >> k) & 1, (clofsl >> k) & 1);
		L.win = window_of(wctl, hw_mix);
		L.plane_size = (plsz >> (k * 2)) & 3;
		const uint16_t scr = R(0x09a) >> ((k & 1) * 8);
		const uint32_t mask = vram8mbit() ? 0x7ffff : 0x3ffff;
		if (k < 2)
		{
			const int b = 0x070 + k * 0x10;
			L.enabled = (bgon >> k) & 1;
			if (k == 0 && (bgon & 0x20)) L.enabled = true;
			L.depth = k == 0 ? (chcta >> 4) & 7 : (chcta >> 12) & 3;
			L.tile_size = (chcta >> (k * 8)) & 1;
			L.bitmap = (chcta >> (1 + k * 8)) & 1;
			L.scrollx = int16_t(R(b + 0));
			L.fracx = uint32_t(R(b + 2) >> 8) << 8;
			L.scrolly = int16_t(R(b + 4));
			L.fracy = uint32_t(R(b + 6) >> 8) << 8;
			L.incx = (uint32_t(R(b + 8) & 7) << 16 | uint32_t(R(b + 0xa) >> 8) << 8) & 0x7ff00;
			L.incy = (uint32_t(R(b + 0xc) & 7) << 16 | uint32_t(R(b + 0xe) >> 8) << 8) & 0x7ff00;
			L.ls_x = (scr >> 1) & 1;
			L.ls_y = (scr >> 2) & 1;
			L.ls_zoom = (scr >> 3) & 1;
			L.vcs = scr & 1;
			L.ls_interval = ((lsmd & 3) == 2 ? 2 : 1) << ((scr >> 4) & 3);
			L.ls_table = ((uint32_t(R(0x0a0 + k * 4) & 7) << 16 | R(0x0a2 + k * 4)) & mask) * 2;
			if (k == 0 && (bgon & 0x20)) L.plane_size = (plsz >> 12) & 3;
			if (L.enabled && !(k == 0 && (bgon & 0x20))) L.enabled = cycle_ok(k, k + 4, L.bitmap);
		}
		else
		{
			L.enabled = (bgon >> k) & 1;
			const int other = k == 2 ? (chcta >> 4) & 7 : (chcta >> 12) & 3;
			if (other == 3 || other == 4) L.enabled = false;
			L.depth = k == 2 ? (chctb >> 1) & 1 : (chctb >> 5) & 1;
			L.tile_size = k == 2 ? chctb & 1 : (chctb >> 4) & 1;
			L.scrollx = int16_t(R(k == 2 ? 0x090 : 0x094));
			L.scrolly = int16_t(R(k == 2 ? 0x092 : 0x096));
			if (L.enabled) L.enabled = cycle_ok(k, k + 4, 0);
		}
		const int prin = (R(k < 2 ? 0x0f8 : 0x0fa) >> ((k & 1) * 8)) & 7;
		mixer_setup(L, k, prin, ccr & 0x1f, pncn);
		blend_of(L);
		return L;
	}
	void blend_of(tile_layer &L) const
	{
		L.blend = blend_none;
		if (L.cc) L.blend = (R(0x0ec) & 0x100) ? blend_add : blend_alpha;
	}
	void prepare(tile_layer &L) const
	{
		L.pgtiles = (2 - L.tile_size) << 5;
		const int entry = (2 - L.pnd) * 2;
		const int pgsize = L.pgtiles * L.pgtiles * entry;
		int plx = L.pgtiles, ply = L.pgtiles, plpx = 512, plpy = 512;
		switch (L.plane_size & 3)
		{
		case 0: break;
		case 1: plx *= 2; plpx *= 2; break;
		case 3: plx *= 2; plpx *= 2; ply *= 2; plpy *= 2; break;
		default: ply *= 2; plpy *= 2; break;
		}
		const int plsize = plx * ply * entry;
		const int mul = L.map_count == 4 ? 2 : 4;
		L.mptiles_x = plx * mul;
		L.mptiles_y = ply * mul;
		L.mapw = plpx * mul;
		L.maph = plpy * mul;
		static const int shifttable[4] = { 0, 1, 2, 2 };
		const int upper = 0x1ff >> ((1 - L.pnd) | ((1 - L.tile_size) << 1));
		for (int i = 0; i < L.map_count; i++)
			L.base[i] = (((L.map_offset[i] & upper) >> shifttable[L.plane_size & 3]) * plsize & 0x7ffff) / 4;
		L.pgsize_dwords = pgsize / 4;
		L.plsize_bytes = plsize;
	}

	// vdp2_draw: map_page and fetch (here only for the codes a pre-drawn plane reads, MAME's watched range)
	static void map_page(const tile_layer &L, int x, int y, int &map, int &page)
	{
		page = 0;
		const int s = L.tile_size ? 5 : 6;
		if (L.map_count == 4)
		{
			if (L.plane_size & 1) { page = (x >> s) & 1; map = (x >> (s + 1)) & 1; }
			else map = (x >> s) & 1;
			if (L.plane_size & 2) { page |= (y >> (s - 1)) & 2; map |= (y >> s) & 2; }
			else map |= (y >> (s - 1)) & 2;
		}
		else
		{
			if (L.plane_size & 1) { page = (x >> s) & 1; map = (x >> (s + 1)) & 3; }
			else map = (x >> s) & 3;
			if (L.plane_size & 2) { page |= (y >> (s - 1)) & 2; map |= (y >> (s - 1)) & 12; }
			else map |= (y >> (s - 2)) & 12;
		}
	}
	uint32_t pattern_code(const tile_layer &L, int x, int y) const
	{
		int map, page;
		map_page(L, x, y, map, page);
		const int32_t nb = L.base[map] + page * L.pgsize_dwords;
		const int offs = (y & (L.pgtiles - 1)) * L.pgtiles + (x & (L.pgtiles - 1));
		uint32_t code;
		if (L.pnd == 1)
		{
			uint32_t d = vram32(uint32_t(nb + offs / 2));
			d = (offs & 1) ? (d & 0xffff) : (d >> 16);
			if (L.cnsm == 1)
			{
				if (L.tile_size == 0) code = (d & 0x0fff) + (uint32_t(L.spcn & 0x1c) << 10);
				else code = ((d & 0x0fff) << 2) + uint32_t(L.spcn & 3) + (uint32_t(L.spcn & 0x10) << 10);
			}
			else
			{
				if (L.tile_size == 0) code = (d & 0x03ff) + (uint32_t(L.spcn) << 10);
				else code = ((d & 0x03ff) << 2) + uint32_t(L.spcn & 3) + (uint32_t(L.spcn & 0x1c) << 10);
			}
		}
		else code = vram32(uint32_t(nb + offs)) & 0x7fff;
		if (L.depth == 1)
		{
			code &= 0x7fff;
			if (code == 0x7fff) code--;
		}
		else if (L.depth == 0) code &= 0x7fff;
		if (!vram8mbit()) code &= 0x3fff;
		return code;
	}

	// vdp2_draw: scrolls
	line_scroll scrolls(const tile_layer &L) const
	{
		line_scroll s;
		const size_t H = size_t(height);
		s.sx.assign(H, L.scrollx);
		s.sy.assign(H, L.scrolly);
		s.ix.assign(H, L.incx);
		s.x16.assign(H, (int64_t(L.scrollx) << 16) + L.fracx);
		s.y16.resize(H);
		for (size_t y = 0; y < H; y++) s.y16[y] = (int64_t(L.scrolly) << 16) + L.fracy + int64_t(L.incy) * int64_t(y);
		if (!(L.ls_x || L.ls_y || L.ls_zoom) || L.ls_interval <= 0) return s;
		const int funcs = L.ls_x + L.ls_y + L.ls_zoom;
		if (!q.linescroll_integer_only)
		{
			for (int y = 0; y < height; y++)
			{
				const int k = y / L.ls_interval;
				const uint32_t a = L.ls_table / 4 + uint32_t(k * funcs);
				int i = 0;
				if (L.ls_x)
				{
					const int32_t v = sext(vram32(a + uint32_t(i++)) & 0x07ffff00, 27);
					s.x16[size_t(y)] = (int64_t(L.scrollx) << 16) + L.fracx + v;
					s.sx[size_t(y)] = int16_t(s.x16[size_t(y)] >> 16);
				}
				if (L.ls_y)
				{
					const int32_t v = sext(vram32(a + uint32_t(i++)) & 0x07ffff00, 27);
					s.y16[size_t(y)] = (int64_t(L.scrolly) << 16) + L.fracy + v + int64_t(L.incy) * (y - k * L.ls_interval);
					s.sy[size_t(y)] = int16_t(s.y16[size_t(y)] >> 16);
				}
				if (L.ls_zoom) s.ix[size_t(y)] = vram32(a + uint32_t(i++)) & 0x0007ff00;
			}
			return s;
		}
		const int vidx = L.ls_y ? L.ls_x : -1;
		uint32_t addr = L.ls_table;
		auto read = [&](int i, uint32_t a, int line) -> int32_t {
			const uint32_t v = vram32(a / 4 + uint32_t(i));
			if (i == vidx) return sext(v & 0x07ffff00, 27) - line * int32_t(L.incy);
			return int32_t(v);
		};
		int32_t prev[3] = {}, cur_v[3] = {};
		for (int i = 0; i < funcs; i++) prev[i] = read(i, addr, 0);
		uint32_t incx = L.incx;
		int cur = 0;
		const int bottom = height - 1;
		while (cur <= bottom)
		{
			int lines = 0;
			bool equal;
			do
			{
				addr += uint32_t(funcs * 4);
				lines += L.ls_interval;
				for (int i = 0; i < funcs; i++) cur_v[i] = read(i, addr, cur + lines);
				equal = true;
				for (int i = 0; i < funcs; i++) equal = equal && cur_v[i] == prev[i];
			} while (equal && cur + lines <= bottom);
			int i = 0;
			int16_t sx = L.scrollx, sy = L.scrolly;
			int32_t frac = int32_t(L.fracx);
			if (L.ls_x)
			{
				const int32_t v = sext(uint32_t(prev[i]) & 0x07ffff00, 27);
				sx = int16_t(L.scrollx + (v >> 16));
				if (n > 1) frac = v & 0xffff;
				i++;
			}
			if (L.ls_y) { sy = int16_t(L.scrolly + (prev[i] >> 16)); i++; }
			if (L.ls_zoom) { incx = uint32_t(sext(uint32_t(prev[i]) & 0x0007ff00, 19)); i++; }
			for (int l = cur; l < cur + lines && l <= bottom; l++)
			{
				s.sx[size_t(l)] = sx; s.sy[size_t(l)] = sy; s.ix[size_t(l)] = incx;
				s.x16[size_t(l)] = (int64_t(sx) << 16) + frac;
				s.y16[size_t(l)] = (int64_t(sy) << 16) + L.fracy + int64_t(L.incy) * l;
			}
			std::memcpy(prev, cur_v, sizeof prev);
			cur += lines;
		}
		return s;
	}

	// a layer's per-line table: the scroll, and tiles_mame's per-line arithmetic (its row of cells)
	void line_table(const tile_layer &L, const line_scroll &s, std::vector<int32_t> &out) const
	{
		for (int y = 0; y < height; y++)
		{
			int32_t w[V2_LS_WORDS] = {};
			w[0] = s.sx[size_t(y)];
			w[1] = s.sy[size_t(y)];
			w[2] = int32_t(s.ix[size_t(y)]);
			w[3] = int32_t(s.x16[size_t(y)] & ((int64_t(L.mapw) << 16) - 1));
			w[4] = int32_t(s.y16[size_t(y)] & ((int64_t(L.maph) << 16) - 1));
			// tiles_mame's line part (vdp2_draw: tiles_mame), for scale 1
			const uint32_t incx = s.ix[size_t(y)], incy = L.incy;
			w[5] = 1;   // skip
			if (n == 1 && q.nbg_tile_by_tile && incx != 0 && incy != 0)
			{
				const int32_t scalex = int32_t(int64_t(0x100000000LL) / int64_t(incx)), scaley = int32_t(int64_t(0x100000000LL) / int64_t(incy));
				const int32_t tsx = int32_t(uint32_t(scalex) * 8), tsy = int32_t(uint32_t(scaley) * 8);
				const int16_t sx_ = int16_t(s.sx[size_t(y)] & (L.mapw - 1)), sy_ = int16_t(s.sy[size_t(y)] & (L.maph - 1));
				const int64_t dy0 = int32_t(0u - uint32_t(sy_) * uint32_t(scaley));
				const int64_t dx0 = int32_t(0u - uint32_t(sx_) * uint32_t(scalex));
				bool skip = false;
				int64_t r = ((int64_t(y) << 16) - dy0) / tsy;
				if (r < 0) r = 0;
				while (r > 0 && ((dy0 + r * tsy) >> 16) > y) r--;
				while (((dy0 + (r + 1) * tsy) >> 16) <= y) r++;
				{
					const int64_t cstep = int64_t(tsy) << L.tile_size;
					int64_t first = 0;
					while (((dy0 + first * cstep + cstep) >> 16) < 0) first++;
					if ((r >> L.tile_size) >= first + L.mptiles_y) skip = true;
				}
				int64_t first_c = 0;
				{
					const int64_t cstep = int64_t(tsx) << L.tile_size;
					while (((dx0 + first_c * cstep + cstep) >> 16) < 0) first_c++;
				}
				const int ty = int(r >> L.tile_size), suby = int(r & L.tile_size);
				const int sy = int((dy0 + r * tsy) >> 16), hy = int(((dy0 + (r + 1) * tsy) >> 16) - sy), ky = y - sy;
				w[5] = skip ? 1 : 0;
				w[6] = tsx;
				w[7] = int32_t(dx0);
				w[8] = int32_t(first_c);
				w[9] = ty;
				w[10] = suby;
				w[11] = hy;
				w[12] = ky;
			}
			w[13] = int32_t(incy);
			const int64_t step = (int64_t(incx) << 16) / n;
			w[14] = int32_t(uint32_t(uint64_t(step)));
			w[15] = int32_t(uint32_t(uint64_t(step) >> 32));
			out.insert(out.end(), w, w + V2_LS_WORDS);
		}
	}

	// smooth motion: the rotation parameter tables of two packets (gpu_vdp2::mix_from, mix_to) and how far between them
	const frame_packet *rot_from = nullptr, *rot_to = nullptr;
	double rot_t = 0;

	// vdp2_draw: rotation_table (the packet's own, or, in smooth motion, blended between two packets': mixed, and then
	// the coefficient table's entries are blended too, see coeff)
	rot_table rotation_table(int rp, bool &mixed) const
	{
		mixed = false;
		const rot_table own = rotation_table(regs, vram, 0x100000, rp);
		if (!rot_from || !rot_to || !(rot_t > 0 && rot_t < 1)) return own;
		const uint16_t *ra = rot_from->vdp2_regs.data(), *rb = rot_to->vdp2_regs.data();
		// (the same rotation set-up both times: table address, rotation mode, coefficient and parameter read controls)
		for (int r : { 0x0b0, 0x0b2, 0x0b4, 0x0b6, 0x0bc, 0x0be })
			if (ra[r >> 1] != R(r) || rb[r >> 1] != R(r)) return own;
		const rot_table a = rotation_table(ra, rot_from->vdp2_vram.data(), rot_from->vdp2_vram.size(), rp);
		const rot_table b = rotation_table(rb, rot_to->vdp2_vram.data(), rot_to->vdp2_vram.size(), rp);
		// (a turn of more than about 14 degrees in one game update: a cut, not motion)
		for (auto m : { &rot_table::A, &rot_table::B, &rot_table::C, &rot_table::D, &rot_table::E, &rot_table::F })
			if (std::abs(int64_t(a.*m) - int64_t(b.*m)) > 0x4000) return own;
		// with a coefficient table, the same table lines read both times, one value a line, from VRAM: its entries are
		// blended line by line (coeff); a matrix blended under one packet's coefficients put the far floor in the wrong
		// place, its lines past the horizon inside the plane (docs/step4-picture.md)
		const int sh = rp == 1 ? 0 : 8;
		if ((R(0x0b4) >> sh) & 1)
			if (a.kast != b.kast || a.dkast != b.dkast || a.dkax != b.dkax || own.kast != a.kast || own.dkast != a.dkast ||
					own.dkax != 0 || ((R(0x00e) >> 15) & 1)) return own;
		auto mix = [&](int64_t x, int64_t y) { return x + std::llround(double(y - x) * rot_t); };
		rot_table t = a;
		static constexpr int32_t rot_table::*fields[] = { &rot_table::xst, &rot_table::yst, &rot_table::zst, &rot_table::dxst,
			&rot_table::dyst, &rot_table::dx, &rot_table::dy, &rot_table::A, &rot_table::B, &rot_table::C, &rot_table::D,
			&rot_table::E, &rot_table::F, &rot_table::px, &rot_table::py, &rot_table::pz, &rot_table::cx, &rot_table::cy,
			&rot_table::cz, &rot_table::mx, &rot_table::my, &rot_table::kx, &rot_table::ky, &rot_table::dkast, &rot_table::dkax };
		for (auto f : fields) t.*f = int32_t(mix(a.*f, b.*f));
		t.kast = uint32_t(mix(a.kast, b.kast)) & 0xffffffc0;
		mixed = true;
		return t;
	}
	rot_table rotation_table(const uint16_t *rg, const uint8_t *vm, size_t vsize, int rp) const
	{
		auto RR = [&](int byte) { return rg[(byte >> 1) & 0xff]; };
		uint32_t a = ((uint32_t(RR(0x0bc) & 7) << 16) | RR(0x0be)) << 1;
		if (rp == 1) a &= ~0x80u; else a |= 0x80;
		const uint32_t d = a / 4;
		auto v = [&](int i) -> uint32_t {
			const size_t b = ((size_t(d) + size_t(i)) * 4) & 0xffffc;
			if (b + 4 > vsize) return 0;
			const uint8_t *m = vm + b;
			return uint32_t(m[0]) << 24 | uint32_t(m[1]) << 16 | uint32_t(m[2]) << 8 | m[3];
		};
		auto sx = [](uint32_t val, uint32_t keep, uint32_t sign, uint32_t ext) { return int32_t((val & keep) | ((val & sign) ? ext : 0)); };
		rot_table t;
		t.xst = sx(v(0), 0x1fffffc0, 0x10000000, 0xe0000000);
		t.yst = sx(v(1), 0x1fffffc0, 0x10000000, 0xe0000000);
		t.zst = sx(v(2), 0x1fffffc0, 0x10000000, 0xe0000000);
		t.dxst = sx(v(3), 0x0007ffc0, 0x00040000, 0xfff80000);
		t.dyst = sx(v(4), 0x0007ffc0, 0x00040000, 0xfff80000);
		t.dx = sx(v(5), 0x0007ffc0, 0x00040000, 0xfff80000);
		t.dy = sx(v(6), 0x0007ffc0, 0x00040000, 0xfff80000);
		t.A = sx(v(7), 0x000fffc0, 0x00080000, 0xfff00000);
		t.B = sx(v(8), 0x000fffc0, 0x00080000, 0xfff00000);
		t.C = sx(v(9), 0x000fffc0, 0x00080000, 0xfff00000);
		t.D = sx(v(10), 0x000fffc0, 0x00080000, 0xfff00000);
		t.E = sx(v(11), 0x000fffc0, 0x00080000, 0xfff00000);
		t.F = sx(v(12), 0x000fffc0, 0x00080000, 0xfff00000);
		t.px = sx(v(13), 0x3fff0000, 0x30000000, 0xc0000000);
		t.py = int32_t((v(13) & 0x3fff) << 16); if (t.py & 0x20000000) t.py = int32_t(uint32_t(t.py) | 0xc0000000);
		t.pz = sx(v(14), 0x3fff0000, 0x20000000, 0xc0000000);
		t.cx = sx(v(15), 0x3fff0000, 0x20000000, 0xc0000000);
		t.cy = int32_t((v(15) & 0x3fff) << 16); if (t.cy & 0x20000000) t.cy = int32_t(uint32_t(t.cy) | 0xc0000000);
		t.cz = sx(v(16), 0x3fff0000, 0x20000000, 0xc0000000);
		t.mx = sx(v(17), 0x3fffffc0, 0x20000000, 0xc0000000);
		t.my = sx(v(18), 0x3fffffc0, 0x20000000, 0xc0000000);
		t.kx = sx(v(19), 0x00ffffff, 0x00800000, 0xff000000);
		t.ky = sx(v(20), 0x00ffffff, 0x00800000, 0xff000000);
		t.kast = v(21) & 0xffffffc0;
		t.dkast = sx(v(22), 0x03ffffc0, 0x02000000, 0xfc000000);
		t.dkax = sx(v(23), 0x03ffffc0, 0x02000000, 0xfc000000);
		const uint16_t ktctl = RR(0x0b4), rprctl = RR(0x0b2);
		const int sh = rp == 1 ? 0 : 8;
		if (!((ktctl >> (sh + 5)) & 3))
		{
			if (!((rprctl >> sh) & 1)) t.xst = 0;
			if (!((rprctl >> (sh + 1)) & 1)) t.yst = 0;
			if (!((rprctl >> (sh + 2)) & 1)) t.dkax = 0;
		}
		return t;
	}

	// vdp2_draw: rotation
	rot_layer rotation(const tile_layer &base, int rp, bool mode3) const
	{
		rot_layer r;
		r.L = base;
		r.rp = rp;
		r.mode3 = mode3;
		const int mp = rp == 1 ? R(0x03e) & 3 : (R(0x03e) >> 4) & 3;
		const int regs0 = rp == 1 ? 0x050 : 0x060;
		for (int i = 0; i < 8; i++)
		{
			const uint16_t w = R(regs0 + i * 2);
			r.L.map_offset[i * 2] = uint16_t((w & 0x3f) | mp << 6);
			r.L.map_offset[i * 2 + 1] = uint16_t(((w >> 8) & 0x3f) | mp << 6);
		}
		r.L.map_count = 16;
		r.t = rotation_table(rp, r.mixed);
		r.roz_win = window_of(R(0x0d4), hw_mix);
		r.rp_win = window_of(R(0x0d6), hw_mix);
		r.L.plane_size = rp == 1 ? (R(0x03a) >> 8) & 3 : (R(0x03a) >> 12) & 3;
		switch (r.L.plane_size)
		{
		case 0: r.planex = r.planey = 2048; break;
		case 1: r.planex = 4096; r.planey = 2048; break;
		case 2: r.planex = r.planey = 0; break;
		case 3: r.planex = r.planey = 4096; break;
		}
		const rot_table &t = r.t;
		const bool plain = t.A == 0x10000 && t.B == 0 && t.C == 0 && t.D == 0 && t.E == 0x10000 && t.F == 0 && t.dxst == 0 && t.dyst == 0x10000 &&
				t.dx == 0x10000 && t.dy == 0 && t.kx == 0x10000 && t.ky == 0x10000 && (R(0x0b0) & 3) < 2;
		r.rotated = !plain || !q.roz_coefficient_quirks;
		prepare(r.L);
		if (!r.rotated)
		{
			r.L.scrollx = int16_t(t.mx >> 16);
			r.L.scrolly = int16_t(t.my >> 16);
			r.L.fracx = r.L.fracy = 0;
			r.L.incx = r.L.incy = 0x10000;
			const uint16_t wc = R(0x0d4);
			const bool e0 = (wc >> 1) & 1, a0 = wc & 1, e1 = (wc >> 3) & 1, a1 = (wc >> 2) & 1;
			int sx = 0, ex = 0, sy = 0, ey = 0;
			if ((e0 && !a0) || (e1 && !a1))
			{
				window_coords(e0 && !a0 ? 0 : 1, 0, sx, ex, sy, ey);
				extend(sx, ex);
				r.win_x0 = sx; r.win_x1 = ex; r.win_y0 = sy; r.win_y1 = ey;
			}
			r.L.win = window_ctl{};
			r.flat = scrolls(r.L);
			return r;
		}
		const uint16_t ktctl = R(0x0b4), ktaof = R(0x0b6);
		const int sh = rp == 1 ? 0 : 8;
		r.use_coeff = (ktctl >> sh) & 1;
		const int ovr = rp == 1 ? (R(0x03a) >> 10) & 3 : (R(0x03a) >> 14) & 3;
		if (r.use_coeff)
		{
			r.coeff_mode = (ktctl >> (sh + 2)) & 3;
			r.coeff_size = (ktctl >> (sh + 1)) & 1;
			const uint32_t off = (ktaof >> sh) & 7;
			r.coeff_offset = r.coeff_size == 0 ? (off & 3) * 0x40000 : (off & 7) * 0x20000;
			r.coeff_cram = (R(0x00e) >> 15) & 1;
		}
		if (ovr == 3) { r.prx = r.pry = 512; }
		else
		{
			bool equal = true;
			for (int i = 1; i < r.L.map_count; i++) equal = equal && r.L.map_offset[i] == r.L.map_offset[0];
			if (equal && !r.L.bitmap) { r.prx = r.planex / 4; r.pry = r.planey / 4; }
			else { r.prx = r.planex; r.pry = r.planey; }
		}
		switch (ovr)
		{
		case 0: r.clipxmask = r.clipymask = 0; break;
		case 1: case 2: r.clipxmask = ~(r.planex - 1); r.clipymask = ~(r.planey - 1); break;
		case 3: r.clipxmask = r.clipymask = ~511; break;
		}
		r.dx = wadd(mul16(t.A, t.dx), mul16(t.B, t.dy));
		r.dy = wadd(mul16(t.D, t.dx), mul16(t.E, t.dy));
		r.xp = wadd(wadd(mul16(t.A, wsub(t.px, t.cx)), mul16(t.B, wsub(t.py, t.cy)), mul16(t.C, wsub(t.pz, t.cz))), t.cx, t.mx);
		r.yp = wadd(wadd(mul16(t.D, wsub(t.px, t.cx)), mul16(t.E, wsub(t.py, t.cy)), mul16(t.F, wsub(t.pz, t.cz))), t.cy, t.my);
		r.blend = r.L.cc ? (q.roz_coefficient_quirks ? blend_alpha : r.L.blend) : blend_none;
		return r;
	}

	// a coefficient table entry as packet p has it (VRAM only), false when its line is off
	static bool coeff_entry(const frame_packet &p, const rot_layer &r, uint32_t idx, int32_t &v)
	{
		auto rd = [&](uint32_t a) -> uint32_t {
			a &= 0x7fffc;
			if (a + 4 > p.vdp2_vram.size()) return 0x80000000u;
			const uint8_t *m = p.vdp2_vram.data() + a;
			return uint32_t(m[0]) << 24 | uint32_t(m[1]) << 16 | uint32_t(m[2]) << 8 | m[3];
		};
		if (r.coeff_size == 0)
		{
			uint32_t c = rd(r.coeff_offset + idx * 4);
			const bool msb = c & 0x80000000;
			if (c & 0x00800000) c |= 0xff000000; else c &= 0x007fffff;
			v = int32_t(c);
			return !msb;
		}
		const uint32_t a = r.coeff_offset + idx * 2;
		uint32_t c = rd(a);
		if ((a & 2) == 0) c >>= 16;
		c &= 0xffff;
		const bool msb = c & 0x8000;
		if (c & 0x4000) c |= 0xffff8000; else c &= 0x3fff;
		v = int32_t(c << 6);
		return !msb;
	}

	// vdp2_draw: coeff, set_coeff
	bool coeff(const rot_layer &r, uint32_t pos, bool interp, int32_t &val) const
	{
		auto entry = [&](uint32_t idx, int32_t &v) -> bool {
			bool msb;
			if (r.coeff_size == 0)
			{
				const uint32_t a = r.coeff_offset + idx * 4;
				uint32_t c = r.coeff_cram ? cram32(a / 4) : vram32(a / 4);
				msb = c & 0x80000000;
				if (c & 0x00800000) c |= 0xff000000; else c &= 0x007fffff;
				v = int32_t(c);
			}
			else
			{
				const uint32_t a = r.coeff_offset + idx * 2;
				uint32_t c = r.coeff_cram ? cram32(a / 4) : vram32(a / 4);
				if ((a & 2) == 0) c >>= 16;
				c &= 0xffff;
				msb = c & 0x8000;
				if (c & 0x4000) c |= 0xffff8000; else c &= 0x3fff;
				v = int32_t(c << 6);
			}
			// smooth motion: the entry blended between the two packets' (whether the line shows: this packet's)
			if (r.mixed && !msb && rot_from && rot_to)
			{
				int32_t va, vb;
				if (coeff_entry(*rot_from, r, idx, va) && coeff_entry(*rot_to, r, idx, vb))
					v = int32_t(va + std::llround(double(int64_t(vb) - va) * rot_t));
			}
			return !msb;
		};
		const uint32_t idx = pos >> 16;
		int32_t v0;
		const bool ok0 = entry(idx, v0);
		if (!interp) { val = v0; return ok0; }
		const uint32_t frac = pos & 0xffff;
		int32_t v1;
		const bool ok1 = entry(idx + 1, v1);
		if (!ok0 || !ok1)
		{
			if (frac < 0x8000) { val = v0; return ok0; }
			val = v1;
			return ok1;
		}
		val = int32_t(v0 + ((int64_t(v1 - v0) * frac) >> 16));
		return true;
	}
	static void set_coeff(const rot_layer &r, int32_t c, int32_t &kx, int32_t &ky, int32_t &xp)
	{
		switch (r.coeff_mode)
		{
		case 0: kx = ky = c; break;
		case 1: kx = c; break;
		case 2: ky = c; break;
		case 3: xp = c; break;
		}
	}

	// The floor as one plane (gpu_vdp2::floor_plane). A floor drawn with a per-line coefficient table (VF Remix's ring:
	// coefficient mode 0, kx = ky = the entry, the screen-to-plane point fixed, so the entry alone gives each line's
	// distance) holds one value a native line, rounded to the table's step (16-bit entries: 64/65536). A flat floor's
	// coefficient is 1 / (a + b y), and the rounding leaves each line up to half a step off it, each line differently;
	// when the camera moves the plane's point moves under it by that error times its distance, so each native line's
	// band of the picture slid by its own amount: the sand swam in streaks, 6 dots tall at 6x. Here a, b are fitted to
	// the entries on screen (least squares on 1 / entry, weighted by entry^4 so as to weigh each entry's own rounding
	// alike) and the coefficient is taken from the fit, at each fine line's own place in the table. Kept only when every
	// entry lies within 2 steps of the fit (a table that isn't one flat floor keeps its own entries), with at least 16
	// entries; not for a per-dot coefficient (dkax) or one that sets the screen point (mode 3).
	void fit_floor(rot_layer &r) const
	{
		r.fit = false;
		if (!r.use_coeff || r.t.dkax != 0 || r.coeff_mode == 3) return;
		const int vs = (lsmd & 3) == 3 ? 1 : 0;
		const int lines = height > 0 ? height : 224;
		const uint32_t k0 = r.t.kast, k1 = r.t.kast + uint32_t(r.t.dkast * ((lines - 1) >> vs));
		uint32_t i0 = k0 >> 16, i1 = k1 >> 16;
		if (i0 > i1) std::swap(i0, i1);
		if (i1 - i0 > 1024) return;
		std::vector<std::pair<double, double>> pts;
		for (uint32_t i = i0; i <= i1 + 1; i++)
		{
			int32_t c;
			if (coeff(r, i << 16, false, c) && c != 0) pts.push_back({ double(i), double(c) });
		}
		if (pts.size() < 16) return;
		double sw = 0, sx = 0, sy = 0;
		for (const auto &[x, c] : pts) { const double w = std::pow(c / 65536.0, 4); sw += w; sx += w * x; sy += w / c; }
		const double mx = sx / sw, my = sy / sw;
		double sxx = 0, sxy = 0;
		for (const auto &[x, c] : pts) { const double w = std::pow(c / 65536.0, 4); sxx += w * (x - mx) * (x - mx); sxy += w * (x - mx) * (1 / c - my); }
		if (sxx <= 0) return;
		const double b = sxy / sxx, a = my - b * mx;
		const double step = r.coeff_size ? 64 : 1, tol = 2 * std::max(step, 32.0);
		for (const auto &[x, c] : pts)
		{
			const double d = a + b * x;
			if (d == 0 || std::fabs(c - 1 / d) > tol) return;
		}
		r.fit = true; r.fit_a = a; r.fit_b = b;
	}

	// vdp2_draw: rot_begin, recorded for the shader
	v2rotline rot_begin(const rot_layer &r, int fy) const
	{
		v2rotline st{};
		const rot_table &t = r.t;
		const int y = fy / n;
		const int vs = (lsmd & 3) == 3 ? 1 : 0, hs = (hres & 2) ? 1 : 0;
		const int32_t v = n == 1 ? (y << (16 - vs)) : int32_t((int64_t(fy) << (16 - vs)) / n);
		const int32_t ax = wsub(wadd(t.xst, mul16(t.dxst, v)), t.px), ay = wsub(wadd(t.yst, mul16(t.dyst, v)), t.py), az = wsub(t.zst, t.pz);
		st.xsp = wadd(mul16(t.A, ax), mul16(t.B, ay), mul16(t.C, az));
		st.ysp = wadd(mul16(t.D, ax), mul16(t.E, ay), mul16(t.F, az));
		st.kline = int32_t(n == 1 ? t.kast + uint32_t(t.dkast * (y >> vs)) : t.kast + uint32_t(int32_t((int64_t(t.dkast) * fy) / (int64_t(n) << vs))));
		int32_t kx = t.kx, ky = t.ky, xp = r.xp;
		st.per_dot = r.use_coeff && t.dkax != 0;
		if (!st.per_dot)
		{
			if (r.use_coeff)
			{
				int32_t c;
				if (!coeff(r, uint32_t(st.kline), n > 1, c)) { st.line_off = 1; st.kx = kx; st.ky = ky; st.xp = xp; return st; }
				if (r.fit)
				{
					// (the line shows as the table says; its coefficient from the plane, not the entry's rounding)
					const double d = r.fit_a + r.fit_b * (double(uint32_t(st.kline)) / 65536.0);
					if (d != 0) c = int32_t(std::clamp(std::llround(1.0 / d), -(1ll << 30), 1ll << 30));
				}
				set_coeff(r, c, kx, ky, xp);
			}
			st.xs = wadd(mul16(kx, st.xsp), xp);
			st.ys = wadd(mul16(ky, st.ysp), r.yp);
			st.dxs = mul16(kx, mul16(r.dx, 1 << (16 - hs)));
			st.dys = mul16(ky, mul16(r.dy, 1 << (16 - hs)));
			const int64_t sx64 = (int64_t(st.dxs) << 16) / n, sy64 = (int64_t(st.dys) << 16) / n;
			st.sx64_lo = int32_t(uint32_t(uint64_t(sx64))); st.sx64_hi = int32_t(uint32_t(uint64_t(sx64) >> 32));
			st.sy64_lo = int32_t(uint32_t(uint64_t(sy64))); st.sy64_hi = int32_t(uint32_t(uint64_t(sy64) >> 32));
		}
		st.kx = kx; st.ky = ky; st.xp = xp;
		return st;
	}

	// vdp2_draw: sprites
	v2sprite sprites(int fb_mode, int fb_die) const
	{
		static const uint16_t colormask[] = { 0x07ff, 0x07ff, 0x07ff, 0x07ff, 0x03ff, 0x07ff, 0x03ff, 0x01ff, 0x007f, 0x003f, 0x003f, 0x003f, 0x00ff, 0x00ff, 0x00ff, 0x00ff };
		static const uint16_t pshift[] = { 14, 13, 14, 13, 13, 12, 12, 12, 7, 7, 6, 0, 7, 7, 6, 0 };
		static const uint16_t pmask[] = { 3, 7, 1, 3, 3, 7, 7, 7, 1, 1, 3, 0, 1, 1, 3, 0 };
		static const uint16_t cshift[] = { 11, 11, 11, 11, 10, 11, 10, 9, 0, 6, 0, 6, 0, 6, 0, 6 };
		static const uint16_t cmask[] = { 7, 3, 7, 3, 7, 1, 3, 7, 0, 1, 0, 3, 0, 1, 0, 3 };
		static const uint16_t shadow[] = { 0, 0, 0x8000, 0x8000, 0x8000, 0x8000, 0x8000, 0x8000, 0, 0, 0, 0, 0, 0, 0, 0 };
		v2sprite s{};
		for (int i = 0; i < 4; i++)
		{
			s.prio[i * 2] = R(0x0f0 + i * 2) & 7;
			s.prio[i * 2 + 1] = (R(0x0f0 + i * 2) >> 8) & 7;
			s.ccr[i * 2] = R(0x100 + i * 2) & 0x1f;
			s.ccr[i * 2 + 1] = (R(0x100 + i * 2) >> 8) & 0x1f;
		}
		const uint16_t spctl = R(0x0e0);
		s.type = spctl & 0xf;
		s.colormask = colormask[s.type];
		s.pshift = pshift[s.type];
		s.pmask = pmask[s.type];
		s.cshift = cshift[s.type];
		s.cmask = cmask[s.type];
		s.shadow = shadow[s.type];
		s.color_mode = (spctl >> 5) & 1;
		if (R(0x110) & 0x40) s.offset_pal = (R(0x112) & 0x40) ? 4096 : 2048;
		s.interlace_fb = (lsmd == 3 && fb_die == 0) ? 1 : 0;
		s.double_x = (fb_mode == 0 && (hres & 2)) ? 1 : 0;
		s.win = pack(window_of(R(0x0d4) >> 8, hw_mix));
		return s;
	}

	// vdp2_draw: back_colour, line_colour
	uint32_t back_colour(int y, bool with_offset) const
	{
		const uint32_t mask = vram8mbit() ? 0x7ffff : 0x3ffff;
		const uint32_t bkta = (uint32_t(R(0x0ac) & 7) << 16) | R(0x0ae);
		uint32_t a = (bkta & mask) << 1;
		const int interlace = (lsmd == 3) + 1;
		if (R(0x0ac) & 0x8000) a += uint32_t((y / interlace) << 1);
		uint32_t c = from555(vram16(a));
		if (with_offset && (R(0x110) & 0x20)) c = offset(c, (R(0x112) >> 5) & 1);
		return c;
	}
	uint32_t line_colour(int y, const std::vector<uint32_t> &pens) const
	{
		const uint32_t mask = vram8mbit() ? 0x7ffff : 0x3ffff;
		const uint32_t lcta = (uint32_t(R(0x0a8) & 7) << 16) | R(0x0aa);
		uint32_t a = (lcta & mask) << 1;
		if (R(0x0a8) & 0x8000) a += uint32_t((y / ((lsmd == 3) + 1)) << 1);
		return pens[vram16(a) & 0x7ff] & 0xffffff;
	}
};

namespace {

// Smooth motion (gpu_vdp2::mix_from, mix_to, mix_t): NBG0-3's scroll, and NBG0/1's zoom, in regs (the packet's own)
// taken t of the way from a's to b's, as VF1 Recomp moves its sky (model1_interp.cpp: smooth_sky_shift). A layer keeps
// the packet's own values when the three packets set the layers up differently (on/off, character and map set-up,
// plane size, zoom and line scroll controls), when it uses line or cell scroll (their tables are in VRAM), or when a
// step is a jump rather than a move: more than a quarter of the map's repeat after taking the short way round (VF
// Remix's panorama repeats every 1024 dots, wrapping from -1024 to 0, and its camera swoops step up to 107 dots an
// update; a quarter is 256), or a zoom change of more than a quarter.
// The glide (g: its state, carried from picture to picture; null: straight from a to b as above). A scroll that moves
// in small steps with stills between them (VF Kids' sky in a slow turn moves 0.14-0.21 map dots, then stands still
// for 1-5 frames; VF Remix's yaw moves every other 30 Hz step in parts of fights) is drawn moving on through the
// stills: a small step (4 map dots at most, the same way as the step before, 6 frames or less after it) is not drawn
// from the game's last value to its new one in the one update, but from where the layer is drawn at that update's
// moment, over the time the step before it took (from the update that brought it to this one's). The in-between is
// drawn an update behind, so the step is known when its glide starts and nothing is guessed: the layer is always
// drawn between where it was drawn and the game's newest value, and when the game stops the glide finishes there and
// stands. A step every update is drawn as before (the glide is the update's own length). A reversal, a bigger step or
// the first step after more than 6 frames still is drawn from the game's own value, as before; a jump, another
// set-up, line scroll or a gap in the in-betweens starts the layer's glide again. With `edge` (t 0 or 1: the
// in-between at one of the two updates' own moments, regs that update's packet) only the glide's lag is taken off the
// packet's own scroll, and the zoom is the packet's own
void mix_nbg_scroll(uint16_t *regs, const frame_packet &a, const frame_packet &b, double t, gpu_vdp2::scroll_glide *g, bool edge)
{
	const uint16_t *ra = a.vdp2_regs.data(), *rb = b.vdp2_regs.data();
	auto R = [&](const uint16_t *r, int byte) { return r[(byte >> 1) & 0xff]; };
	static const int setup_regs[] = { 0x020, 0x028, 0x02a, 0x03a, 0x03c, 0x040, 0x042, 0x044, 0x046, 0x048, 0x04a, 0x04c, 0x04e, 0x098, 0x09a };
	auto same_setup = [&](const uint16_t *r) {
		for (int byte : setup_regs) if (R(r, byte) != R(regs, byte)) return false;
		return true;
	};
	if (!same_setup(ra) || !same_setup(rb) || b.frame <= a.frame) { if (g) g->clear(); return; }
	if (g)
	{
		bool same = g->setup_known;
		for (size_t i = 0; i < std::size(setup_regs) && same; i++) same = g->setup[i] == R(regs, setup_regs[i]);
		if (!same)
		{
			g->clear();
			for (size_t i = 0; i < std::size(setup_regs); i++) g->setup[i] = R(regs, setup_regs[i]);
			g->setup_known = true;
		}
	}
	static const bool log = std::getenv("STV_SMOOTH_SCROLL_LOG") != nullptr;
	const uint16_t bgon = R(regs, 0x020), plsz = R(regs, 0x03a), scrctl = R(regs, 0x09a);
	// b - a in 1/256 dots, the short way round when the map repeats every `period` dots; false for a jump
	auto step = [&](int64_t va, int64_t vb, int period, int64_t &d) {
		d = vb - va;
		const int64_t w = int64_t(period) * 256;
		d -= w * int64_t(std::floor(double(d) / double(w) + 0.5));
		return std::llabs(d) * 4 <= w;
	};
	auto mixed = [&](int64_t va, int64_t d) { return va + int64_t(std::llround(double(d) * t)); };
	// the glide: how far (1/256 dots) the layer is drawn from the straight a-to-b value at t (va: a's value, d: b - a),
	// the state moved on to this stretch first when it is a new one
	const uint64_t fa = a.frame, fb = b.frame;
	auto glide_off = [&](gpu_vdp2::glide_axis &s, int64_t va, int64_t d, int k, int axis) -> int64_t {
		auto at = [&](double x) {
			const double f = std::clamp((x - s.start) / s.len, 0.0, 1.0);
			return double(s.from) + double(s.target - s.from) * f;
		};
		if (!s.on || fb != s.to)
		{
			if (!s.on || s.to != fa)
			{
				s = gpu_vdp2::glide_axis{};
				s.on = true; s.to = fa; s.target = s.from = va; s.start = double(fa);
			}
			if (d)
			{
				const double drawn = at(double(fa));
				const int dir = d > 0 ? 1 : -1;
				const uint64_t gap = s.stepped_at ? fb - s.stepped_at : 0;
				const bool small = std::llabs(d) <= 4 * 256;
				const bool chase = small && s.stepped_at && s.dir == dir && gap <= 6;
				s.from = chase ? int64_t(std::llround(drawn)) : s.target;
				s.len = chase ? double(gap) : double(fb - fa);
				s.start = double(fa);
				s.target += d;
				s.stepped_at = small ? fb : 0;
				s.dir = dir;
			}
			s.to = fb;
		}
		const double straight = double(s.target - d) + double(d) * t;
		const int64_t off = int64_t(std::llround(at(double(fa) + t * double(fb - fa)) - straight));
		if (log)
			std::fprintf(stderr, "SG %llu %llu %d %d %.3f %.5f %.5f %.5f\n", (unsigned long long)fa, (unsigned long long)fb, k, axis, t,
					double(va + int64_t(std::llround(double(d) * t))) / 256, double(va + int64_t(std::llround(double(d) * t)) + off) / 256, double(d) / 256);
		return off;
	};
	for (int k = 0; k < 4; k++)
	{
		auto reset = [&]() { if (g) g->ax[k][0] = g->ax[k][1] = gpu_vdp2::glide_axis{}; };
		if (!((bgon >> k) & 1) || (k == 0 && (bgon & 0x20))) { reset(); continue; }
		if (k < 2 && ((scrctl >> ((k & 1) * 8)) & 0x0f)) { reset(); continue; }   // (line scroll, line zoom, vertical cell scroll)
		// the map's repeat: a plane is 512 or 1024 dots each way, the map 2 x 2 planes; one plane when its maps match
		const int ps = (plsz >> (k * 2)) & 3;
		const int pw = 512 << (ps == 1 || ps == 3), ph = 512 << (ps == 2 || ps == 3);
		const uint16_t ab = R(regs, 0x040 + k * 4), cd = R(regs, 0x042 + k * 4);
		const int mA = ab & 0x3f, mB = (ab >> 8) & 0x3f, mC = cd & 0x3f, mD = (cd >> 8) & 0x3f;
		const int repx = (mA == mB && mC == mD) ? pw : pw * 2, repy = (mA == mC && mB == mD) ? ph : ph * 2;
		// the value drawn: the straight one (in the in-between; at an update's own moment, the packet's own) and the glide
		auto drawn = [&](int axis, int64_t own, int64_t va, int64_t d) {
			const int64_t straight = edge ? own : mixed(va, d);
			return g ? straight + glide_off(g->ax[k][axis], va, d, k, axis) : straight;
		};
		if (k < 2)
		{
			const int base = 0x070 + k * 0x10;
			auto pos = [&](const uint16_t *r, int at) { return int64_t(int16_t(R(r, at))) * 256 + (R(r, at + 2) >> 8); };
			auto zoom = [&](const uint16_t *r, int at) { return int64_t(R(r, at) & 7) << 8 | (R(r, at + 2) >> 8); };
			int64_t dx, dy;
			if (!step(pos(ra, base), pos(rb, base), repx, dx) || !step(pos(ra, base + 4), pos(rb, base + 4), repy, dy)) { reset(); continue; }
			const int64_t zxa = zoom(ra, base + 8), zxb = zoom(rb, base + 8), zya = zoom(ra, base + 0xc), zyb = zoom(rb, base + 0xc);
			if (std::llabs(zxb - zxa) > 64 || std::llabs(zyb - zya) > 64) { reset(); continue; }
			auto put_pos = [&](int at, int64_t v) {
				const int64_t whole = v >= 0 ? v / 256 : -((-v + 255) / 256);
				regs[at >> 1] = uint16_t(whole);
				regs[(at + 2) >> 1] = uint16_t((uint16_t(v - whole * 256) << 8) | (regs[(at + 2) >> 1] & 0xff));
			};
			auto put_zoom = [&](int at, int64_t z) {
				regs[at >> 1] = uint16_t((regs[at >> 1] & ~7u) | uint16_t((z >> 8) & 7));
				regs[(at + 2) >> 1] = uint16_t((uint16_t(z & 0xff) << 8) | (regs[(at + 2) >> 1] & 0xff));
			};
			const int64_t ox = pos(regs, base), oy = pos(regs, base + 4);
			put_pos(base, drawn(0, ox, pos(ra, base), dx));
			put_pos(base + 4, drawn(1, oy, pos(ra, base + 4), dy));
			if (edge) continue;
			put_zoom(base + 8, mixed(zxa, zxb - zxa));
			put_zoom(base + 0xc, mixed(zya, zyb - zya));
		}
		else
		{
			// (NBG2 and NBG3: whole dots only)
			const int bx = k == 2 ? 0x090 : 0x094;
			int64_t dx, dy;
			const int64_t xa = int64_t(int16_t(R(ra, bx))) * 256, ya = int64_t(int16_t(R(ra, bx + 2))) * 256;
			if (!step(xa, int64_t(int16_t(R(rb, bx))) * 256, repx, dx) || !step(ya, int64_t(int16_t(R(rb, bx + 2))) * 256, repy, dy)) { reset(); continue; }
			const int64_t ox = int64_t(int16_t(R(regs, bx))) * 256, oy = int64_t(int16_t(R(regs, bx + 2))) * 256;
			regs[bx >> 1] = uint16_t(int16_t(std::llround(double(drawn(0, ox, xa, dx)) / 256)));
			regs[(bx + 2) >> 1] = uint16_t(int16_t(std::llround(double(drawn(1, oy, ya, dy)) / 256)));
		}
	}
}

// the wings' own texture (vdp2_draw: lattice, value_noise, wing_factor), the same arithmetic on the same compiler
float lattice(int x, int y, uint32_t seed)
{
	uint32_t h = uint32_t(x) * 0x8da6b343u ^ uint32_t(y) * 0xd8163841u ^ seed * 0xcb1ab31fu;
	h ^= h >> 13; h *= 0x85ebca6bu; h ^= h >> 16;
	return float(h & 0xffff) * (2.0f / 65535.0f) - 1.0f;
}
float value_noise(float x, float y, uint32_t seed)
{
	const float fx = std::floor(x), fy = std::floor(y);
	const int ix = int(fx), iy = int(fy);
	float tx = x - fx, ty = y - fy;
	tx = tx * tx * (3 - 2 * tx);
	ty = ty * ty * (3 - 2 * ty);
	const float a = lattice(ix, iy, seed), b = lattice(ix + 1, iy, seed), c = lattice(ix, iy + 1, seed), d = lattice(ix + 1, iy + 1, seed);
	return (a + (b - a) * tx) + ((c + (d - c) * tx) - (a + (b - a) * tx)) * ty;
}
float wing_factor(int variant, float u, float v, float span, int side)
{
	const uint32_t seed = 0x5a17u + uint32_t(side);
	float k = 1.0f;
	switch (variant)
	{
	case 0: return 1.0f;
	case 1: case 2:
		k += 0.06f * value_noise(u / 40.0f, v / 1.0f, seed) + 0.035f * value_noise(u / 9.0f, v / 2.5f, seed + 7) +
				0.015f * value_noise(u / 2.5f, v / 0.8f, seed + 13);
		break;
	default:
		k += 0.07f * value_noise(u / 24.0f, v / 24.0f, seed) + 0.03f * value_noise(u / 7.0f, v / 7.0f, seed + 7);
		break;
	}
	if (variant >= 2)
	{
		const float t = std::min(1.0f, u / std::max(span, 1.0f));
		k *= 1.0f - 0.22f * t * t;
	}
	return k;
}

v2layer to_gpu(const tile_layer &L)
{
	v2layer g{};
	g.name = L.name; g.enabled = L.enabled; g.opaque = L.opaque; g.blend = L.blend;
	g.alpha = L.alpha; g.cc = L.cc; g.depth = L.depth; g.tile_size = L.tile_size;
	g.bitmap = L.bitmap; g.map_count = L.map_count; g.pnd = L.pnd; g.cnsm = L.cnsm;
	g.splt = L.splt; g.spcn = L.spcn; g.plane_size = L.plane_size; g.caos = L.caos;
	g.fade = L.fade; g.pal_fade = L.pal_fade; g.incy = int32_t(L.incy); g.fracy = int32_t(L.fracy);
	g.win = pack(L.win);
	g.prio = L.prio; g.ratio = L.ratio; g.priomode = L.priomode;
	g.ccmode = L.ccmode; g.sfcode = L.sfcode; g.flags = L.flags;
	g.pattern_bits = L.pattern_bits;
	g.pgtiles = L.pgtiles; g.pgsize_dwords = L.pgsize_dwords; g.mapw = L.mapw; g.maph = L.maph;
	g.mptiles_x = L.mptiles_x; g.mptiles_y = L.mptiles_y; g.plsize_bytes = L.plsize_bytes; g.lines = -1;
	g.hud = L.hud;
	for (int i = 0; i < 16; i++) g.base[i] = L.base[i];
	return g;
}

} // namespace

void gpu_vdp2::note(const std::string &what)
{
	if (std::find(unported.begin(), unported.end(), what) == unported.end()) unported.push_back(what);
}

// vdp2_draw::compose's setup, the layers recorded for the shader
bool gpu_vdp2::setup(const frame_packet &p, int n, const mame_quirks &q, frame_data &out)
{
	out.planes.clear();
	out.lines.clear();
	if (p.vdp2_regs.size() < 0x100) { out.w = out.h = 0; return false; }
	const size_t vn = std::min(p.vdp2_vram.size(), size_t(0x80000));
	std::memcpy(m_vram.data(), p.vdp2_vram.data(), vn);
	std::fill(m_vram.begin() + long(vn), m_vram.end(), 0);
	const size_t cn = std::min(p.vdp2_cram.size(), m_cram.size());
	std::memcpy(m_cram.data(), p.vdp2_cram.data(), cn);
	std::fill(m_cram.begin() + long(cn), m_cram.end(), 0);

	std::copy_n(p.vdp2_regs.data(), 0x100, m_regs.data());
	if (mix_from && mix_to && mix_t > 0 && mix_t < 1 && mix_from->vdp2_regs.size() >= 0x100 && mix_to->vdp2_regs.size() >= 0x100)
		mix_nbg_scroll(m_regs.data(), *mix_from, *mix_to, mix_t, glide, false);
	else if (glide && glide_from && glide_to && glide_from->vdp2_regs.size() >= 0x100 && glide_to->vdp2_regs.size() >= 0x100)
		mix_nbg_scroll(m_regs.data(), *glide_from, *glide_to, glide_t, glide, true);
	// STV_SMOOTH_SCROLL_LOG=1 (tests): a line a picture on stderr, NBG0's and NBG1's scroll as drawn (map dots), with
	// the packet and, in smooth motion's in-betweens, the two updates' packets and how far between them
	static const bool scroll_log = std::getenv("STV_SMOOTH_SCROLL_LOG") != nullptr;
	if (scroll_log)
	{
		auto at = [&](int byte) { return double(int16_t(m_regs[size_t(byte >> 1)])) + double(m_regs[size_t((byte + 2) >> 1)] >> 8) / 256; };
		const bool mixed = mix_from && mix_to && mix_t > 0 && mix_t < 1;
		std::fprintf(stderr, "SS %llu %lld %lld %.3f %.5f %.5f %.5f %.5f\n", (unsigned long long)p.frame,
				mixed ? (long long)mix_from->frame : -1LL, mixed ? (long long)mix_to->frame : -1LL, mixed ? mix_t : 0.0,
				at(0x070), at(0x074), at(0x080), at(0x084));
	}

	frame f(q);
	f.regs = m_regs.data();
	f.vram = m_vram.data();
	f.cram = m_cram.data();
	f.rot_from = mix_from; f.rot_to = mix_to; f.rot_t = mix_t;
	if (floor_from && floor_to) { f.rot_from = floor_from; f.rot_to = floor_to; f.rot_t = floor_t; }
	f.n = n;
	f.hw_mix = !q.painter_order;
	const int fb_which = p.vdp1_display & 1;
	const int fb_mode = p.vdp1_fb_mode == 0xff ? 0 : p.vdp1_fb_mode;
	const int fb_die = p.vdp1_double_interlace == 0xff ? 0 : p.vdp1_double_interlace;
	const uint16_t tvmd = f.R(0x000);
	f.lsmd = (tvmd >> 6) & 3;
	f.hres = tvmd & 7;
	static const int hw[4] = { 320, 352, 640, 704 }, vh[4] = { 224, 240, 256, 256 };
	f.width = hw[f.hres & 3];
	f.height = vh[((tvmd >> 4) & 3) & 1];
	if ((f.lsmd & 3) == 3) f.height *= 2;
	if (f.hres & 4) { f.height = 480; note("VDP2 exclusive monitor mode (HRES 4-7)"); }
	// widescreen (vdp2_draw::compose): extra = round(width * aspect / (4/3)) - width native dots, split left and right
	// (as far as VDP1's framebuffer margin reaches)
	if (aspect > 4.0 / 3.0 + 1e-6 && !(f.hres & 4))
	{
		const int extra = int(std::lround(f.width * aspect * 3.0 / 4.0)) - f.width;
		f.ml = extra / 2;
		f.mr = extra - f.ml;
		const int dbl = (fb_mode == 0 && (f.hres & 2)) ? 2 : 1;
		f.ml = std::min(f.ml, fb_cap * dbl);
	}
	out.w = (f.width + f.ml + f.mr) * n;
	out.h = f.height * n;

	v2frame &F = out.f;
	F = v2frame{};
	F.n = n; F.width = f.width; F.height = f.height; F.out_w = out.w; F.out_h = out.h; F.ml = f.ml; F.mr = f.mr;
	F.lsmd = f.lsmd; F.hres = f.hres; F.hw_mix = f.hw_mix; F.disp = (tvmd & 0x8000) ? 1 : 0;
	F.quirks = gpu_quirk_bits(q);

	// the data the shader reads: VRAM, CRAM, registers
	out.data.resize(data_words);
	std::memcpy(out.data.data(), m_vram.data(), 0x80000);
	std::memcpy(out.data.data() + data_cram, m_cram.data(), 0x1000);
	for (int i = 0; i < 0x100; i++) out.data[data_regs + uint32_t(i)] = m_regs[size_t(i)];
	f.palette(out.pens);

	// windows, back screen and line colour, per native line
	F.wl = uint32_t(out.lines.size());
	for (int y = 0; y < f.height; y++)
	{
		int32_t w[V2_WL_WORDS] = {};
		int yin = 0;
		for (int k = 0; k < 2; k++)
		{
			int sx = 0, ex = 0, sy = 0, ey = 0;
			f.window_coords(k, y, sx, ex, sy, ey);
			f.extend(sx, ex);
			w[k * 2] = sx; w[k * 2 + 1] = ex;
			if (y >= sy && y <= ey) yin |= 1 << k;
		}
		w[4] = yin;
		out.lines.insert(out.lines.end(), w, w + V2_WL_WORDS);
	}
	F.back = uint32_t(out.lines.size());
	for (int y = 0; y < f.height; y++)
	{
		out.lines.push_back(int32_t(f.back_colour(y, true)));
		out.lines.push_back(int32_t(f.back_colour(y, false)));
		out.lines.push_back(int32_t(f.line_colour(y, out.pens)));
	}

	// NBG0-3
	for (int k = 0; k < 4; k++)
	{
		tile_layer L = f.nbg(k);
		f.prepare(L);
		if (L.enabled && L.bitmap) { note("VDP2 bitmap layer (NBG" + std::to_string(k) + ")"); L.enabled = false; }
		if (L.enabled && L.depth >= 2) note("VDP2 tile layer in 2048/RGB colours (NBG" + std::to_string(k) + ")");
		if (L.enabled && L.vcs) note("VDP2 vertical cell scroll");
		if (L.enabled && L.depth >= 3) L.enabled = false;
		// (not one behind the floor: with RBG0 on, an NBG under it in priority is the stage's backdrop, still for a
		// while (VF Remix's night city in Sarah's round intros, its scroll 0): kept in the middle it left the sides to
		// the wing fill, each line's edge dot drawn on, streaks. A HUD is drawn over the floor)
		auto behind_floor = [&](int n) {
			const int pn = (f.R(n < 2 ? 0x0f8 : 0x0fa) >> ((n & 1) * 8)) & 7, pr = f.R(0x0fc) & 7;
			return (f.R(0x020) & 0x10) && pr > 0 && pn > 0 && pn < pr;
		};
		// widescreen: HUD layers stay in the 4:3 middle: the ones named, or else any NBG fixed to the screen across (no
		// horizontal scroll on any line, fraction and line scroll included: a line scroll table of zeros is fixed too,
		// as VF Kids' PLAYER SELECT after a game over; vdp2_draw.cpp's fixed_across)
		const line_scroll ls = L.enabled ? f.scrolls(L) : line_scroll{};
		auto fixed_across = [&] {
			if (L.scrollx != 0 || L.fracx != 0) return false;
			if (!L.ls_x) return true;
			for (const int64_t x : ls.x16)
				if (x != 0) return false;
			return true;
		};
		if (f.ml || f.mr)
			L.hud = hud_layers >= 0 ? bool((hud_layers >> k) & 1) : (fixed_across() && !(k == 0 && (f.R(0x020) & 0x20)) && !behind_floor(k));
		F.layer[k] = to_gpu(L);
		if (L.enabled)
		{
			F.layer[k].lines = int32_t(out.lines.size());
			f.line_table(L, ls, out.lines);
		}
	}
	F.rbg1 = (f.R(0x020) & 0x20) ? 1 : 0;
	if (F.rbg1) note("VDP2 RBG1");
	if (f.hw_mix && (f.R(0x0ec) & 0x8000)) note("VDP2 gradation colour calculation");
	if (f.R(0x022) & 0x1f) note("VDP2 mosaic");

	// RBG0
	std::vector<rot_layer> rot;
	{
		tile_layer r0;
		const uint16_t bgon = f.R(0x020), chctb = f.R(0x02a), pncr = f.R(0x038);
		r0.name = 0x80;
		r0.enabled = bgon & 0x10;
		r0.cc = f.R(0x0ec) & 0x10;
		r0.alpha = frame::cc_alpha(f.R(0x10c) & 0x1f);
		r0.opaque = bgon & 0x1000;
		r0.depth = (chctb >> 12) & 7;
		r0.tile_size = (chctb >> 8) & 1;
		r0.bitmap = (chctb >> 9) & 1;
		r0.pnd = pncr >> 15;
		r0.cnsm = (pncr >> 14) & 1;
		r0.splt = (pncr >> 5) & 7;
		r0.spcn = pncr & 0x1f;
		r0.caos = f.R(0x0e6) & 7;
		r0.fade = f.fade_control((f.R(0x110) >> 4) & 1, (f.R(0x112) >> 4) & 1);
		f.mixer_setup(r0, 4, f.R(0x0fc) & 7, f.R(0x10c) & 0x1f, pncr);
		f.blend_of(r0);
		if (r0.enabled && r0.bitmap) { note("VDP2 bitmap layer (RBG0)"); r0.enabled = false; }
		if (r0.enabled && r0.depth >= 3) { note("VDP2 tile layer in RGB colours (RBG0)"); r0.enabled = false; }
		if (r0.enabled)
		{
			switch (f.R(0x0b0) & 3)
			{
			case 0: rot.push_back(f.rotation(r0, 1, false)); break;
			case 1: rot.push_back(f.rotation(r0, 2, false)); break;
			case 2:
				rot.push_back(f.rotation(r0, 2, false));
				rot.push_back(f.rotation(r0, 1, false));
				if (!q.roz_coefficient_quirks) { rot[0].skip = true; rot[1].fallback = 0; }
				break;
			case 3: rot.push_back(f.rotation(r0, 2, true)); rot.push_back(f.rotation(r0, 1, true)); break;
			}
		}
	}
	// MAME's VRAM watch over the pre-drawn planes
	for (auto &c : m_plane)
	{
		auto changed = [&](uint32_t lo, uint32_t hi) {
			lo = std::min(lo * 4, 0x80000u);
			hi = std::min(hi * 4, 0x80000u);
			return lo < hi && std::memcmp(m_vram.data() + lo, m_prev_vram.data() + lo, hi - lo) != 0;
		};
		if (!c.dirty && (changed(c.map_lo, c.map_hi) || changed(c.tile_lo, c.tile_hi))) c.dirty = true;
	}
	for (auto &r : rot)
	{
		if (!r.rotated) continue;
		if (r.prx <= 0 || r.pry <= 0 || size_t(r.prx) * size_t(r.pry) > (size_t(4096) * 4096)) { r.rotated = false; r.prx = 0; continue; }
		if (!q.roz_plane_cache) continue;
		plane_cache &c = m_plane[(r.rp - 1) & 1];
		const tile_layer &L = r.L;
		std::vector<int32_t> key = { L.name, L.enabled, L.opaque, L.depth, L.tile_size, L.bitmap, L.map_count, L.pnd, L.cnsm, L.splt, L.spcn,
				L.plane_size, L.caos, r.mode3, r.prx, r.pry, f.R(0x00e) & 0x3000, f.R(0x006) & 0x8000 };
		for (int i = 0; i < 16; i++) key.push_back(L.map_offset[i]);
		const int words = r.prx * r.pry;
		if (!c.dirty && key == c.key && c.words == words && c.word0 >= 0) { r.plane = c.word0; continue; }
		// a place in the plane buffer: its own, kept while the size is the same
		if (c.word0 < 0 || c.words != words)
		{
			c.word0 = int(m_plane_words);
			c.words = words;
			m_plane_words += uint32_t(words);
		}
		tile_layer unfaded = L;
		unfaded.fade = 0;
		const int cs = L.tile_size ? 16 : 8, rows = (r.pry + cs - 1) / cs;
		uint32_t code_lo = ~0u, code_hi = 0;
		for (int ty = 0; ty < rows; ty++)
			for (int tx = 0; tx * cs < r.prx; tx++)
			{
				const uint32_t code = f.pattern_code(unfaded, tx, ty);
				code_lo = std::min(code_lo, code);
				code_hi = std::max(code_hi, code);
			}
		c.tile_lo = code_lo * 0x20 / 4;
		c.tile_hi = (code_hi + 1) * 0x20 / 4;
		c.map_lo = 0x7fffffff;
		c.map_hi = 0;
		for (int i = 0; i < L.map_count; i++)
		{
			c.map_lo = std::min(c.map_lo, uint32_t(L.base[i]));
			c.map_hi = std::max(c.map_hi, uint32_t(L.base[i] + L.plsize_bytes / 4));
		}
		if ((L.plane_size & 3) == 0) c.map_hi += uint32_t(L.plsize_bytes / 4);
		c.key = key;
		c.dirty = false;
		r.plane = c.word0;
		out.planes.push_back(plane_job{ int(&r - rot.data()), c.word0, r.prx, r.pry });
	}
	out.plane_words = m_plane_words;
	// The hardware's rotation planes drawn whole once a frame, when not too big (a million dots), so that each fine dot
	// (and anti-aliased nearest's neighbours) reads its dot instead of fetching the pattern, the character and the
	// colour: the same dots, drawn from this frame's VRAM and colour RAM (MAME's cache above keeps its own, stale ones)
	if (!q.roz_plane_cache)
		for (auto &r : rot)
		{
			if (!r.rotated || size_t(r.prx) * size_t(r.pry) > (size_t(1) << 20)) continue;
			r.plane = int(out.plane_words);
			out.planes.push_back(plane_job{ int(&r - rot.data()), r.plane, r.prx, r.pry });
			out.plane_words += uint32_t(r.prx) * uint32_t(r.pry);
		}
	// The 2D drawn at the arcade's resolution (as VF2 Recomp draws its 2D): each tile layer's dots along each native
	// line, a map column each, drawn once a frame into the plane buffer (after the rotation planes), the fine dots
	// then taking theirs from it by map position. Whatever the scroll, zoom and line scroll, a fine dot finds the same
	// dot it would have drawn itself (one whose map row isn't the line's first fine row's draws itself).
	for (int k = 0; k < 4; k++)
	{
		v2layer &g = F.layer[k];
		g.rc_base = g.rc_span = 0;
		if (g.lines < 0 || (n == 1 && q.nbg_tile_by_tile)) continue;
		int64_t span = 0;
		const int64_t fl_lo = -int64_t(f.ml) * n, fl_hi = int64_t(f.width + f.mr) * n - 1;
		for (int y = 0; y < f.height; y++)
		{
			const int32_t *w = out.lines.data() + g.lines + y * V2_LS_WORDS;
			if (w[2] == 0 || g.incy == 0) continue;
			// (the map x of the first and last fine dots, as tiles_fine: x16 + incx * fl / n, rounded down)
			const int64_t a = int64_t(uint32_t(w[2])) << 16;
			const int64_t lo = ((int64_t(w[3]) << 16) + a * (fl_lo / n)) >> 32;
			const int64_t hi = ((int64_t(w[3]) << 16) + a * (fl_hi / n) + (a * (fl_hi % n)) / n) >> 32;
			span = std::max(span, hi - lo + 1);
		}
		if (span <= 0 || span > 4096) continue;   // (zoomed far out: each dot draws itself)
		g.rc_span = int(span);
		g.rc_base = int(out.plane_words);
		out.planes.push_back(plane_job{ -1 - k, g.rc_base, int(span) + 1, f.height });
		out.plane_words += uint32_t(f.height) * uint32_t(span + 1);
	}
	// and each NBG's dots for each fine column of each native line, drawn once from its first fine line and once from
	// its last (the fine lines between take theirs from whichever is on their map row): what the mixer reads, with the
	// windows and clips in it. Not for a layer the sprite window cuts (that is a fine dot's own), nor at 1x.
	for (int k = 0; k < 4 && n > 1; k++)
	{
		v2layer &g = F.layer[k];
		g.cc_base = 0;
		if (g.lines < 0 || (g.win & 8)) continue;
		// (a dot a native dot, not a fine column, when each line's map x starts on a whole dot and steps a whole one)
		bool block = true;
		for (int y = 0; y < f.height && block; y++)
		{
			const int32_t *w = out.lines.data() + g.lines + y * V2_LS_WORDS;
			block = w[2] == 0x10000 && (w[3] & 0xffff) == 0;
		}
		g.cc_w = block ? f.ml + f.width + f.mr : out.w;
		g.cc_base = int(out.plane_words);
		out.planes.push_back(plane_job{ -10 - k, g.cc_base, g.cc_w, f.height * 2 });
		out.plane_words += uint32_t(g.cc_w) * uint32_t(f.height) * 2;
	}
	// The background filter (VF2 Recomp's "Background filter: Smooth", model2a::backdrop_smooth): the stage backdrops,
	// the NBGs drawn behind RBG0 (the floor) while it shows (VF Remix's sky and sea, VF Kids' scenery), have their map
	// softened (a Gaussian of 0.6 dots) over the part this frame shows, once a frame; the mixer then takes a fine dot's
	// colour from it by straight lines between the map dots' middles. Whether a dot shows, and its priority and colour
	// calculation bits, stay the dot's own. Above 1x only; the layers in front (scores, text) and the RBGs as they are.
	const bool rbg0_on = (f.R(0x020) & 0x10) && (f.R(0x0fc) & 7) != 0;
	for (int k = 0; k < 4; k++)
	{
		v2layer &g = F.layer[k];
		g.sm_base = g.sm_u0 = g.sm_v0 = g.sm_w = g.sm_h = 0;
		if (!backdrop_smooth || n == 1 || !rbg0_on || g.lines < 0 || !g.enabled || g.prio == 0 || g.prio >= (f.R(0x0fc) & 7)) continue;
		int64_t u0 = INT64_MAX, u1 = INT64_MIN, v0 = INT64_MAX, v1 = INT64_MIN;
		const int64_t fl_lo = -int64_t(f.ml) * n, fl_hi = int64_t(f.width + f.mr) * n - 1;
		for (int y = 0; y < f.height; y++)
		{
			const int32_t *w = out.lines.data() + g.lines + y * V2_LS_WORDS;
			if (w[2] == 0 || g.incy == 0) continue;
			const int64_t a = int64_t(uint32_t(w[2])) << 16;
			int64_t lo = ((int64_t(w[3]) << 16) + a * (fl_lo / n)) >> 32, hi = ((int64_t(w[3]) << 16) + a * (fl_hi / n) + (a * (fl_hi % n)) / n) >> 32;
			int64_t top = int64_t(w[4]) >> 16, bottom = (int64_t(w[4]) + g.incy) >> 16;
			// (each line's part moved by whole maps to within half a map of the first line's, the map wrapping round)
			if (u0 <= u1)
			{
				const int64_t mu = (lo - u0 + g.mapw / 2) >= 0 ? (lo - u0 + g.mapw / 2) / g.mapw : -((u0 - lo - g.mapw / 2 + g.mapw - 1) / g.mapw);
				lo -= mu * g.mapw; hi -= mu * g.mapw;
				const int64_t mv = (top - v0 + g.maph / 2) >= 0 ? (top - v0 + g.maph / 2) / g.maph : -((v0 - top - g.maph / 2 + g.maph - 1) / g.maph);
				top -= mv * g.maph; bottom -= mv * g.maph;
			}
			u0 = std::min(u0, lo); u1 = std::max(u1, hi);
			v0 = std::min(v0, top); v1 = std::max(v1, bottom);
		}
		if (u0 > u1) continue;
		// (two dots more each way for the softening's reach, one for the straight lines', and the whole map's width
		// or height where the part shown wraps round it)
		u0 -= 3; u1 += 3; v0 -= 3; v1 += 3;
		const int64_t sw = std::min<int64_t>(u1 - u0 + 1, g.mapw), sh = std::min<int64_t>(v1 - v0 + 1, g.maph);
		if (sw * sh > (int64_t(1) << 20)) continue;
		g.sm_u0 = int(sw == g.mapw ? 0 : u0 & (g.mapw - 1));
		g.sm_v0 = int(sh == g.maph ? 0 : v0 & (g.maph - 1));
		g.sm_w = int(sw); g.sm_h = int(sh);
		g.sm_base = int(out.plane_words);
		out.planes.push_back(plane_job{ -30 - k, g.sm_base, g.sm_w, g.sm_h });
		out.plane_words += uint32_t(sw * sh);
	}
	F.nrot = int(rot.size());
	for (size_t i = 0; i < rot.size() && i < 2; i++)
	{
		rot_layer &r = rot[i];   // (fit_floor below sets its fit)
		v2rot &g = F.rot[i];
		v2layer &gl = F.layer[4 + i];
		gl = to_gpu(r.L);
		g.rp = r.rp; g.rotated = r.rotated; g.mode3 = r.mode3; g.prx = r.prx;
		g.pry = r.pry; g.clipxmask = r.clipxmask; g.clipymask = r.clipymask; g.use_coeff = r.use_coeff;
		g.coeff_mode = r.coeff_mode; g.coeff_size = r.coeff_size; g.coeff_offset = int32_t(r.coeff_offset); g.coeff_cram = r.coeff_cram;
		g.dx = r.dx; g.dy = r.dy; g.xp = r.xp; g.yp = r.yp;
		g.blend = r.blend; g.plane = r.plane;
		g.win_x0 = r.win_x0; g.win_x1 = r.win_x1; g.win_y0 = r.win_y0; g.win_y1 = r.win_y1;
		g.skip = r.skip; g.fallback = r.fallback;
		g.roz_win = pack(r.roz_win); g.rp_win = pack(r.rp_win);
		g.dkax = r.t.dkax;
		const int64_t kstep = (int64_t(r.t.dkax) << 16) / n;
		g.kstep_lo = int32_t(uint32_t(uint64_t(kstep))); g.kstep_hi = int32_t(uint32_t(uint64_t(kstep) >> 32));
		g.rows = -1;
		g.ss = 0;
		if (!r.rotated)
		{
			// (a plane with no size, given up on above, has no scroll table either: nothing drawn)
			if (int(r.flat.sx.size()) >= f.height)
			{
				gl.lines = int32_t(out.lines.size());
				f.line_table(r.L, r.flat, out.lines);
			}
		}
		else
		{
			g.rows = int32_t(out.lines.size());
			if (floor_plane && n > 1) { f.fit_floor(r); g.ss = 1; }
			for (int fy = 0; fy < out.h; fy++)
			{
				const v2rotline st = f.rot_begin(r, fy);
				const int32_t *w = reinterpret_cast<const int32_t *>(&st);
				out.lines.insert(out.lines.end(), w, w + sizeof(v2rotline) / 4);
			}
			// anti-aliased nearest's footprints, worked out on the GPU once a frame (two words a fine line)
			g.fp = 0;
			if (sharp && n > 1)
			{
				g.fp = int(out.plane_words);
				out.planes.push_back(plane_job{ -20 - int(i), g.fp, 1, out.h });
				out.plane_words += uint32_t(out.h) * 2;
			}
		}
	}
	{
		const int hs = (f.hres & 2) ? 1 : 0;
		const int64_t hstep = (int64_t(1) << (32 - hs)) / n;
		F.hstep_lo = int32_t(uint32_t(uint64_t(hstep))); F.hstep_hi = int32_t(uint32_t(uint64_t(hstep) >> 32));
	}

	// sprites
	F.spr = f.sprites(fb_mode, fb_die);
	if (F.spr.interlace_fb || F.spr.double_x) note("VDP2 sprite layer doubled across or down (approximate)");
	F.spr.fb_which = fb_which;
	{
		const int fbm = (fb_mode < 0 || fb_mode > 7) ? 0 : fb_mode;
		F.spr.fb_lines = ((fbm == 3 ? 512 : 256) << (fb_die ? 1 : 0)) * n;
		F.spr.fb_stride = ((fbm == 1 ? 1024 : 512) + fb_cap) * n;
		F.spr.fb_cap = fb_cap;
		// Shadows Smooth: the marks only VDP1's hardware path writes, into an 8-bit framebuffer read as bytes; above 1x
		F.spr.soft_shadow = smooth_shadows && n > 1 && f.hw_mix && !q.quad_edge_walk && (fbm & 1) && (F.spr.type & 8) ? 1 : 0;
		// Lighting: the brightness VDP1's hardware path writes beside a lit dot (the same framebuffers); above 1x
		F.spr.lit = lighting && n > 1 && f.hw_mix && !q.quad_edge_walk && (fbm & 1) && (F.spr.type & 8) ? 1 : 0;
	}
	F.prin[0] = f.R(0x0f8) & 7; F.prin[1] = (f.R(0x0f8) >> 8) & 7; F.prin[2] = f.R(0x0fa) & 7; F.prin[3] = (f.R(0x0fa) >> 8) & 7;
	F.r0pri = f.R(0x0fc) & 7;

	// widescreen wings: the kept (HUD) layers that are shown (vdp2_draw::compose), their scratch, the texture
	F.nhud = 0;
	out.wing_tex = nullptr;
	out.wing_tex_new = false;
	if ((f.ml || f.mr) && F.disp && wing_variant >= 0)
		for (int k = 3; k >= 0; k--)
			if (F.layer[k].enabled && F.layer[k].hud && F.prin[k] > 0 && !(k == 0 && F.rbg1)) F.hud_k[F.nhud++] = k;
	F.wtotal = std::min(128, f.width) * n;
	F.wdet = std::min(8, f.width) * n;
	F.wstride = std::max(f.ml, f.mr) * n;
	if (F.nhud)
	{
		const int H = out.h, stride = F.wstride;
		const std::vector<int> key = { n, H, f.ml, f.mr, wing_variant };
		if (key != m_wing_key)
		{
			m_wing_key = key;
			m_wing_tex.assign(size_t(H) * 2 * size_t(stride), 1.0f);
			for (int fy = 0; fy < H; fy++)
				for (int side = 0; side < 2; side++)
				{
					const int span = side ? f.mr : f.ml;
					float *row = m_wing_tex.data() + (size_t(fy) * 2 + size_t(side)) * size_t(stride);
					const float v = (float(fy) + 0.5f) / float(n);
					for (int d = 0; d < span * n; d++) row[d] = wing_factor(wing_variant, (float(d) + 0.5f) / float(n), v, float(span), side);
				}
			out.wing_tex_new = true;
		}
		out.wing_tex = &m_wing_tex;
	}
	F.track_owner = (!f.hw_mix && !q.sprite_shadow_halves_painted) ? 1 : 0;
	std::memcpy(m_prev_vram.data(), m_vram.data(), 0x80000);
	return true;
}

} // namespace stv

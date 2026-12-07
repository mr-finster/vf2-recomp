// See vdp2_draw.h. Each part names the MAME 0.289 behaviour it reproduces, and where the hardware differs, the
// quirk flag (mame_quirks.h) and the hardware behaviour, after Sega's VDP2 manual and Mednafen's VDP2 renderer (GPL,
// read as documentation only).
#include "vdp2_draw.h"
#include "vdp1_draw.h"
#include "workers.h"
#include <algorithm>
#include <atomic>
#include <climits>
#include <cmath>
#include <cstring>
#include <memory>

namespace stv {

namespace {

inline uint32_t rgb(int r, int g, int b) { return uint32_t(r) << 16 | uint32_t(g) << 8 | uint32_t(b); }
inline int pal5(int v) { return (v << 3) | (v >> 2); }
inline uint32_t from555(uint32_t d) { return rgb(pal5(d & 0x1f), pal5((d >> 5) & 0x1f), pal5((d >> 10) & 0x1f)); }
inline uint32_t alpha_blend(uint32_t d, uint32_t s, int a)
{
	auto ch = [&](int sh) { return (((s >> sh) & 0xff) * uint32_t(a) + ((d >> sh) & 0xff) * uint32_t(256 - a)) >> 8; };
	return ch(16) << 16 | ch(8) << 8 | ch(0);
}
inline uint32_t add_blend(uint32_t d, uint32_t s)
{
	auto ch = [&](int sh) { return std::min<uint32_t>(((s >> sh) & 0xff) + ((d >> sh) & 0xff), 0xff); };
	return ch(16) << 16 | ch(8) << 8 | ch(0);
}
inline uint32_t halve(uint32_t p) { return (p >> 1) & 0x7f7f7f; }
inline int32_t floor_div(int32_t v, int n) { return v >= 0 ? v / n : -((-v + n - 1) / n); }
inline uint32_t average(uint32_t a, uint32_t b) { return ((a + b) - ((a ^ b) & 0x010101)) >> 1; }
inline int32_t mul16(int32_t a, int32_t b) { return int32_t((int64_t(a) * int64_t(b)) >> 16); }
// MAME's rotation sums are plain int arithmetic that wraps on overflow; written out so the wrap is defined
inline int32_t wadd(int32_t a, int32_t b) { return int32_t(uint32_t(a) + uint32_t(b)); }
inline int32_t wadd(int32_t a, int32_t b, int32_t c) { return wadd(wadd(a, b), c); }
inline int32_t wsub(int32_t a, int32_t b) { return int32_t(uint32_t(a) - uint32_t(b)); }
inline int32_t wmul(int32_t a, int32_t b) { return int32_t(uint32_t(a) * uint32_t(b)); }
inline int32_t sext(uint32_t v, int bits) { return int32_t(v << (32 - bits)) >> (32 - bits); }

enum blend_t { blend_none, blend_alpha, blend_add };

// window control for one layer: W0, W1 and (hardware only) the sprite window, each enabled / area, and the logic bit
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

// A decoded dot, packed: colour in bits 0-23, then what the hardware mixer needs. Painting uses the colour only.
enum : uint32_t
{
	dot_msb = 1u << 24,                    // the CRAM entry's MSB (colour calculation by CRAM MSB)
	dot_code_shift = 25,                   // bits 3-1 of the dot's colour code (special function code)
	dot_spr = 1u << 28,                    // the character's special priority bit
	dot_scc = 1u << 29,                    // the character's special colour calculation bit
	dot_drawn = 1u << 30,                  // an opaque dot
	dot_clear = 1u << 31,                  // a transparent dot (in decode caches)
};

struct pattern { uint32_t code = 0, pal = 0, pen_base = 0, bits = 0; int flip = 0; };

// a layer's dot for the hardware mixer (Mednafen's 64-bit line buffer pixel, in our own shape)
struct hdot { uint32_t rgb = 0; uint8_t prio = 0, ratio = 0; uint16_t flags = 0; };
enum : uint16_t
{
	f_cce = 1, f_coe = 2, f_cosel = 4, f_shaden = 8, f_doshad = 16, f_selfshad = 32, f_isrgb = 64, f_lce = 128, f_layercce = 256,
};

// one tile layer as MAME's current_tilemap holds it, plus what draw_basic_tilemap works out from it, plus the
// hardware mixer's per-layer settings
struct tile_layer
{
	int name = 0;                     // 0-3 NBG, 0x80 RBG0, 0x81 RBG1
	bool enabled = false, opaque = false;
	bool hud = false;                 // widescreen: kept to the 4:3 middle
	int blend = blend_none, alpha = 0;
	bool cc = false;
	int depth = 0, tile_size = 0, bitmap = 0;
	uint16_t map_offset[16] = {};
	int map_count = 4;
	int pnd = 0, cnsm = 0, splt = 0, spcn = 0;
	int16_t scrollx = 0, scrolly = 0;
	uint32_t fracx = 0, fracy = 0;    // the 8-bit fractional scroll, as 16.16 fractions
	uint32_t incx = 0x10000, incy = 0x10000;
	int ls_x = 0, ls_y = 0, ls_zoom = 0, vcs = 0, ls_interval = 0;
	uint32_t ls_table = 0;
	int plane_size = 0, caos = 0, fade = 0;
	bool pal_fade = true;             // MAME: colour offset through the palette's offset copies
	window_ctl win;

	// hardware mixer
	int prio = 0, ratio = 0, priomode = 0, ccmode = 0;
	uint8_t sfcode = 0;               // special function code bits (which dot codes 0-7, bits 3-1, match)
	uint32_t pattern_bits = 0;        // 1-word patterns: SPR/SCC from the PNCN register
	uint16_t flags = 0;               // f_coe, f_cosel, f_shaden, f_lce, f_layercce, f_cce (per layer)

	// derived (prepare)
	int pgtiles = 64, pgsize_dwords = 0, mapw = 512, maph = 512, mptiles_x = 0, mptiles_y = 0, plsize_bytes = 0;
	int32_t base[16] = {};
};

} // namespace

struct vdp2_draw::frame
{
	const vdp2_draw &o;
	const mame_quirks &q;
	const uint16_t *regs = nullptr;
	const uint8_t *vram = nullptr, *cram = nullptr;
	uint32_t pens[2048 * 3] = {};
	uint8_t pen_msb[2048] = {};
	int n = 1, width = 0, height = 0;          // scale, native screen size
	// widescreen: native dots drawn left of 0 and right of width-1, VDP1's framebuffer margin (its pixels), and the
	// picture's width in fine dots. Fine dot f of a line is native x f / n - ml.
	int ml = 0, mr = 0, fb_cap = 0, W = 0;
	int nx(int f) const { return f / n - ml; }
	// a window edge at the 4:3 picture's edge moves out to the widescreen picture's edge
	void extend(int &sx, int &ex) const
	{
		if (!ml && !mr) return;
		if (sx <= 0) sx = -ml;
		if (ex >= width - 1) ex = width - 1 + mr;
	}
	int lsmd = 0, hres = 0;
	const vdp1_draw *v1 = nullptr;
	int fb_which = 0, fb_mode = 0, fb_die = 0;
	bool hw_mix = false;                       // the hardware mixer (painter_order off)

	uint64_t serial;                           // tells this frame's per-thread caches from an earlier frame's

	frame(const vdp2_draw &owner) : o(owner), q(owner.quirks)
	{
		static std::atomic<uint64_t> next{ 1 };
		serial = next++;
	}

	uint16_t R(int byte) const { return regs[(byte >> 1) & 0xff]; }
	uint32_t vram32(uint32_t dword) const { const uint8_t *m = vram + ((dword * 4) & 0xffffc); return uint32_t(m[0]) << 24 | uint32_t(m[1]) << 16 | uint32_t(m[2]) << 8 | m[3]; }
	uint16_t vram16(uint32_t byte) const { byte &= 0xffffe; return uint16_t(vram[byte] << 8 | vram[byte + 1]); }
	uint32_t cram32(uint32_t dword) const
	{
		if (dword >= 0x400) return 0;   // MAME's CRAM array is larger than the 4 KB the bus fills
		const uint8_t *m = cram + dword * 4;
		return uint32_t(m[0]) << 24 | uint32_t(m[1]) << 16 | uint32_t(m[2]) << 8 | m[3];
	}
	bool vram8mbit() const { return R(0x006) & 0x8000; }

	// ---------------------------------------------------------------- colour offset (vdp2_compute_color_offset)

	// offset_b_off_by_one: MAME takes a negative offset B as -(0xff - v); the hardware's 9-bit value is -(0x100 - v)
	uint32_t offset(uint32_t c, int sel) const
	{
		const uint16_t cr = R(sel ? 0x11a : 0x114), cg = R(sel ? 0x11c : 0x116), cb = R(sel ? 0x11e : 0x118);
		const int neg = (sel && q.offset_b_off_by_one) ? 0xff : 0x100;
		auto ch = [&](int v, uint16_t reg) { v = (reg & 0x100) ? v - (neg - (reg & 0xff)) : (reg & 0xff) + v; return std::clamp(v, 0, 0xff); };
		return rgb(ch(int((c >> 16) & 0xff), cr), ch(int((c >> 8) & 0xff), cg), ch(int(c & 0xff), cb));
	}

	// the palette as MAME's pens hold it: CRAM in the current mode, then copies with offset A and B (vdp2_fade_effects)
	void palette()
	{
		const int crmd = (R(0x00e) >> 12) & 3;
		for (int i = 0; i < 2048; i++)
		{
			if (crmd >= 2)
			{
				const uint32_t d = cram32(uint32_t(i & 0x3ff));
				pens[i] = rgb(int(d & 0xff), int((d >> 8) & 0xff), int((d >> 16) & 0xff));
				pen_msb[i] = uint8_t(d >> 31);
			}
			else
			{
				const int w = crmd == 0 ? (i & 0x3ff) : (i & 0x7ff);
				const uint32_t d = uint32_t(cram[w * 2] << 8 | cram[w * 2 + 1]);
				pens[i] = from555(d);
				pen_msb[i] = uint8_t(d >> 15);
			}
			pens[i + 2048] = offset(pens[i], 0);
			pens[i + 4096] = offset(pens[i], 1);
		}
	}

	// ---------------------------------------------------------------- windows (vdp2_get_window*_coordinates)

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
	// both windows' spans on line y, worked out once per line and thread
	struct win_line { int sx[2], ex[2]; bool yin[2]; };
	const win_line &wline(int y) const
	{
		thread_local struct { uint64_t serial = 0; int y = -1; win_line w; } c;
		if (c.serial != serial || c.y != y)
		{
			for (int w = 0; w < 2; w++)
			{
				int sx = 0, ex = 0, sy = 0, ey = 0;
				window_coords(w, y, sx, ex, sy, ey);
				extend(sx, ex);
				c.w.sx[w] = sx; c.w.ex[w] = ex; c.w.yin[w] = y >= sy && y <= ey;
			}
			c.serial = serial;
			c.y = y;
		}
		return c.w;
	}
	bool inside(int w, int x, int y) const
	{
		const win_line &l = wline(y);
		return l.yin[w] && x >= l.sx[w] && x <= l.ex[w];
	}
	// true where the layer shows. MAME's vdp2_window_process (W0/W1; the sprite window ignored); in the hardware
	// mixer also the sprite window, and the hardware's rule that with the AND logic and nothing enabled everything is
	// hidden (Mednafen GetCWV: each enabled window gives inside ^ area, a disabled one gives the logic bit).
	__attribute__((always_inline)) bool window(const window_ctl &w, int x, int y, bool sw = false) const
	{
		if (!w.en[0] && !w.en[1] && !w.en[2] && !(hw_mix && w.logic)) return true;
		return window_slow(w, x, y, sw);
	}
	bool window_slow(const window_ctl &w, int x, int y, bool sw) const { return window_at(w, wline(y), x, sw); }
	bool window_at(const window_ctl &w, const win_line &l, int x, bool sw) const
	{
		const bool in0 = l.yin[0] && x >= l.sx[0] && x <= l.ex[0], in1 = l.yin[1] && x >= l.sx[1] && x <= l.ex[1];
		if (!hw_mix)
		{
			const bool a = !w.en[0] || (in0 == w.area[0]), b = !w.en[1] || (in1 == w.area[1]);
			return (w.logic & 1) ? (a || b) : (a && b);
		}
		const bool and_logic = w.logic & 1;
		const bool h0 = w.en[0] ? (in0 ^ w.area[0]) : and_logic;
		const bool h1 = w.en[1] ? (in1 ^ w.area[1]) : and_logic;
		const bool h2 = w.en[2] ? (sw ^ w.area[2]) : and_logic;
		const bool hidden = and_logic ? (h0 && h1 && h2) : (h0 || h1 || h2);
		return !hidden;
	}
	// a window over a whole fine line: mask[f] &= (window shows dot f) ^ invert
	void window_mask(const window_ctl &w, int y, const uint8_t *sw, uint8_t *mask, bool invert) const
	{
		if (!w.en[0] && !w.en[1] && !w.en[2] && !(hw_mix && w.logic))
		{
			if (invert) std::fill(mask, mask + W, 0);
			return;
		}
		const win_line l = wline(y);
		for (int f = 0; f < W; f++) mask[f] &= uint8_t(window_at(w, l, nx(f), sw ? sw[f] : false) ^ invert);
	}

	// ---------------------------------------------------------------- tile layers: setup

	// vdp2_check_vram_cycle_pattern_registers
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

	// vdp2_check_fade_control_for_layer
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

	// the hardware mixer's settings for layer bit `k` (0-3 NBG, 4 RBG0): priority and colour calculation modes,
	// special function code, colour offset, shadow, line colour (Mednafen DrawLine's pix_base_or)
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

	// vdp2_draw_NBG0..3: the layer's registers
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
			if (k == 0 && (bgon & 0x20)) L.enabled = true;   // NBG0 | RBG1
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
			const int other = k == 2 ? (chcta >> 4) & 7 : (chcta >> 12) & 3;   // NBG0 / NBG1 colour count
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
		if (L.cc) L.blend = (R(0x0ec) & 0x100) ? blend_add : blend_alpha;   // CCMD
	}

	// draw_basic_tilemap's page / plane / map arithmetic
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

	// vdp2_get_map_page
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

	// the pattern name of character (x, y), and what draw_basic_tilemap makes of it
	pattern fetch(const tile_layer &L, int x, int y) const
	{
		int map, page;
		map_page(L, x, y, map, page);
		const int32_t nb = L.base[map] + page * L.pgsize_dwords;
		const int offs = (y & (L.pgtiles - 1)) * L.pgtiles + (x & (L.pgtiles - 1));
		pattern p;
		uint32_t code, pal;
		if (L.pnd == 1)
		{
			uint32_t d = vram32(uint32_t(nb + offs / 2));
			d = (offs & 1) ? (d & 0xffff) : (d >> 16);
			if (L.cnsm == 1)
			{
				p.flip = 0;
				if (L.tile_size == 0) code = (d & 0x0fff) + (uint32_t(L.spcn & 0x1c) << 10);
				else code = ((d & 0x0fff) << 2) + uint32_t(L.spcn & 3) + (uint32_t(L.spcn & 0x10) << 10);
			}
			else
			{
				p.flip = int((d & 0x0c00) >> 10);
				if (L.tile_size == 0) code = (d & 0x03ff) + (uint32_t(L.spcn) << 10);
				else code = ((d & 0x03ff) << 2) + uint32_t(L.spcn & 3) + (uint32_t(L.spcn & 0x1c) << 10);
			}
			if (L.depth != 0) pal = (d & 0x7000) >> 8;
			else pal = ((d & 0xf000) >> 12) + uint32_t(L.splt << 4);
			p.bits = L.pattern_bits;
		}
		else
		{
			const uint32_t d = vram32(uint32_t(nb + offs));
			code = d & 0x7fff;
			pal = (d & 0x7f0000) >> 16;
			p.flip = int(d >> 30);
			p.bits = ((d >> 29) & 1 ? dot_spr : 0) | ((d >> 28) & 1 ? dot_scc : 0);
		}
		pal += uint32_t(L.caos) << 4;
		if ((L.fade & 1) && L.pal_fade) pal += (L.fade & 2) ? 0x100 : 0x80;
		if (L.depth == 1)
		{
			pal >>= 4;
			code &= 0x7fff;
			if (code == 0x7fff) code--;
		}
		else if (L.depth == 0) code &= 0x7fff;
		if (!vram8mbit()) code &= 0x3fff;
		p.code = code;
		p.pal = pal;
		p.pen_base = L.depth == 1 ? (pal % 24) * 256 : (pal % 384) * 16;
		return p;
	}
	static int spacing(const tile_layer &L) { return L.depth == 1 ? 2 : 1; }

	// dot `idx` (row * 8 + column, either part possibly 8, which reads into the next decoded character as MAME's
	// gfx_element does) of character `code`: the raw colour code
	uint32_t dot(const tile_layer &L, uint32_t code, int idx) const
	{
		const uint32_t e = (code & 0x7fff) + uint32_t(idx >> 6), i = uint32_t(idx & 63);
		if (L.depth == 1) return vram[(e * 32 + i) & 0xfffff];
		const uint8_t b = vram[(e * 32 + i / 2) & 0xfffff];
		return (i & 1) ? (b & 0x0f) : (b >> 4);
	}
	// a dot decoded and packed (see dot_*), or dot_clear
	uint32_t colour(const tile_layer &L, const pattern &p, uint32_t code, int idx) const
	{
		const uint32_t d = dot(L, code, idx);
		if (d == 0 && !L.opaque) return dot_clear;
		const uint32_t pen = p.pen_base + d;
		return pens[pen] | (pen < 2048 && pen_msb[pen] ? dot_msb : 0) | (((d >> 1) & 7) << dot_code_shift) | p.bits | dot_drawn;
	}

	// the hardware mixer's dot for a packed tile dot of layer L (Mednafen MakeNBGRBGPix: special priority and colour
	// calculation by character, by dot with the special function code, or by CRAM MSB)
	hdot make_dot(const tile_layer &L, uint32_t c) const
	{
		hdot h;
		h.rgb = c & 0xffffff;
		h.ratio = uint8_t(L.ratio);
		h.flags = L.flags;
		if (!L.priomode && !L.ccmode) { h.prio = uint8_t(L.prio); return h; }
		const bool sfmatch = (L.sfcode >> ((c >> dot_code_shift) & 7)) & 1;
		int pr = L.prio;
		if (L.priomode == 1) pr = (pr & ~1) | ((c & dot_spr) ? 1 : 0);
		else if (L.priomode == 2) pr = (pr & ~1) | ((c & dot_spr) && sfmatch ? 1 : 0);
		h.prio = uint8_t(pr);
		bool cce = false;
		switch (L.ccmode)
		{
		case 1: cce = c & dot_scc; break;
		case 2: cce = (c & dot_scc) && sfmatch; break;
		case 3: cce = c & dot_msb; break;
		default: break;
		}
		if (cce) h.flags |= f_cce;
		return h;
	}

	static void put(uint32_t &d, uint32_t c, int blend, int alpha)
	{
		if (blend == blend_alpha) d = alpha_blend(d, c, alpha);
		else if (blend == blend_add) d = add_blend(d, c);
		else d = c;
	}
	template <int Blend> static void put(uint32_t &d, uint32_t c, int alpha)
	{
		if constexpr (Blend == blend_alpha) d = alpha_blend(d, c, alpha);
		else if constexpr (Blend == blend_add) d = add_blend(d, c);
		else d = c;
	}

	// ---------------------------------------------------------------- where a layer's dots go

	// painting over the line (MAME's order); `owner` (when given) records which layer painted each dot, for the
	// hardware shadow rules in the painter
	template <int Blend> struct paint_sink
	{
		uint32_t *line;
		int alpha;
		uint8_t *owner;
		uint8_t id;
		void operator()(int f, uint32_t c) const
		{
			put<Blend>(line[f], c & 0xffffff, alpha);
			if (owner) owner[f] = id;
		}
	};
	// a line of hardware-mixer dots
	struct dot_sink
	{
		const frame *fr;
		const tile_layer *L;
		hdot *out;
		void operator()(int f, uint32_t c) const { out[f] = fr->make_dot(*L, c); }
	};
	// run f with a paint sink of L's blend mode, or the dot sink
	template <typename F> void with_sink(const tile_layer &L, uint32_t *line, uint8_t *owner, uint8_t id, hdot *dots, F &&f) const
	{
		if (dots) { f(dot_sink{ this, &L, dots }); return; }
		if (L.blend == blend_alpha) f(paint_sink<blend_alpha>{ line, L.alpha, owner, id });
		else if (L.blend == blend_add) f(paint_sink<blend_add>{ line, L.alpha, owner, id });
		else f(paint_sink<blend_none>{ line, L.alpha, owner, id });
	}

	// ---------------------------------------------------------------- tile layers: drawing a line

	// MAME's tile-by-tile walk for native line y (draw_basic_tilemap, drawgfxzoom / drawgfx_transpen): each tile's
	// screen position and size rounded on its own, its dots stepped by incx/incy from its own top-left
	template <typename Sink> void tiles_mame(const tile_layer &L, int y, int16_t scrollx, int16_t scrolly, uint32_t incx, uint32_t incy, int clip_x0, int clip_x1, const Sink &sink, const uint8_t *sw) const
	{
		if (incx == 0 || incy == 0) return;
		const int32_t scalex = int32_t(int64_t(0x100000000LL) / int64_t(incx)), scaley = int32_t(int64_t(0x100000000LL) / int64_t(incy));
		const int32_t tsx = int32_t(uint32_t(scalex) * 8), tsy = int32_t(uint32_t(scaley) * 8);
		const int16_t sx_ = int16_t(scrollx & (L.mapw - 1)), sy_ = int16_t(scrolly & (L.maph - 1));
		const int64_t dy0 = int32_t(0u - uint32_t(sy_) * uint32_t(scaley));
		const int64_t dx0 = int32_t(0u - uint32_t(sx_) * uint32_t(scalex));
		// the cell row (8 dots) holding line y
		int64_t r = ((int64_t(y) << 16) - dy0) / tsy;
		if (r < 0) r = 0;
		while (r > 0 && ((dy0 + r * tsy) >> 16) > y) r--;
		while (((dy0 + (r + 1) * tsy) >> 16) <= y) r++;
		// MAME draws rows from the first one on screen, for one map's worth of rows
		{
			const int64_t cstep = int64_t(tsy) << L.tile_size;
			int64_t first = 0;
			while (((dy0 + first * cstep + cstep) >> 16) < 0) first++;
			if ((r >> L.tile_size) >= first + L.mptiles_y) return;
		}
		const int ty = int(r >> L.tile_size), suby = int(r & L.tile_size);
		const int sy = int((dy0 + r * tsy) >> 16), hy = int(((dy0 + (r + 1) * tsy) >> 16) - sy), ky = y - sy;
		int64_t c = ((int64_t(clip_x0) << 16) - dx0) / tsx;
		// (widescreen: columns left of the map's first one on screen too, the map repeating)
		const int64_t cmin = clip_x0 < 0 ? INT64_MIN / 2 : 0;
		if (c < cmin) c = cmin;
		while (c > cmin && ((dx0 + c * tsx) >> 16) > clip_x0) c--;
		while (((dx0 + (c + 1) * tsx) >> 16) <= clip_x0) c++;
		int64_t first_c = 0;
		{
			const int64_t cstep = int64_t(tsx) << L.tile_size;
			while (((dx0 + first_c * cstep + cstep) >> 16) < 0) first_c++;
		}
		const bool win = L.win.en[0] || L.win.en[1] || L.win.en[2] || (hw_mix && L.win.logic);
		int last_char = INT_MIN;   // (not -1: at 16:9 there are tile columns left of 0)
		pattern p;
		for (;; c++)
		{
			const int sx = int((dx0 + c * tsx) >> 16);
			if (sx > clip_x1) break;
			const int wx = int(((dx0 + (c + 1) * tsx) >> 16) - sx);
			const int tx = int(c >> L.tile_size), subx = int(c & L.tile_size);
			if (tx >= first_c + L.mptiles_x) break;
			if (tx != last_char) { p = fetch(L, tx, ty); last_char = tx; }
			const int fx = p.flip & 1, fy = (p.flip >> 1) & 1;
			const uint32_t code = p.code + uint32_t(L.tile_size ? ((subx ^ fx) + 2 * (suby ^ fy)) * spacing(L) : 0);
			const int row = int((fy ? (hy - 1 - ky) * int32_t(incy) : ky * int32_t(incy)) >> 16);
			const int x0 = std::max(sx, clip_x0), x1 = std::min(sx + wx - 1, clip_x1);
			if (x0 > x1) continue;
			// the dots this cell's line can reach (a column can be 8 or more, reading on as MAME's decode does)
			const int cmax = std::min(15, int((int64_t(wx - 1) * int64_t(incx)) >> 16));
			uint32_t cells[16];
			for (int cc = 0; cc <= cmax; cc++) cells[cc] = colour(L, p, code, row * 8 + cc);
			for (int x = x0; x <= x1; x++)
			{
				const int k = x - sx;
				const int col = int((fx ? (wx - 1 - k) * int32_t(incx) : k * int32_t(incx)) >> 16);
				if (win && !window(L.win, x, y, sw ? sw[x + ml] : 0)) continue;
				const uint32_t cv = cells[col];
				if (cv & dot_clear) continue;
				sink(x + ml, cv);
			}
		}
	}

	// one continuous coordinate per fine dot (above scale 1 always, at scale 1 without nbg_tile_by_tile). mx / my
	// are 16.16 map coordinates of fine dot 0 and of this fine line, incx the step per native dot.
	template <typename Sink> void tiles_fine(const tile_layer &L, int ny, int64_t mx, int64_t my, int64_t incx, int fx0, int fx1, const Sink &sink, const uint8_t *sw) const
	{
		const int cs = L.tile_size ? 16 : 8;
		const int mys = int((my >> 16) & (L.maph - 1));
		const int ty = mys / cs, py = mys % cs;
		int last = -1;
		uint32_t row[16];
		const bool win = L.win.en[0] || L.win.en[1] || L.win.en[2] || (hw_mix && L.win.logic);
		// the map x in 16.32 of fine dot f: mx + incx * f / n exactly (rounded down), so that each native dot's n fine
		// dots start on its own map dot (a step of incx / n rounded down put the first of them on the dot before at 3,
		// 5, 6 and 7 times). With incx << 16 = step * n + rem: step * f + rem * (native dot) + rem * (f mod n) / n.
		const int64_t step = (incx << 16) / n, rem = (incx << 16) - step * n;
		int64_t part[8];
		for (int j = 0; j < n; j++) part[j] = (rem * j) / n;
		int nd = fx0 >= 0 ? fx0 / n : -((-fx0 + n - 1) / n), j = fx0 - nd * n;
		const int off = ml * n;   // fine dot f (from native x 0, maybe negative) is picture dot f + off
		for (int f = fx0; f <= fx1; f++, ++j == n ? (j = 0, nd++) : 0)
		{
			const int64_t pos = (mx << 16) + step * f + rem * nd + part[j];
			if (win && !window(L.win, nx(f + off), ny, sw ? sw[f + off] : 0)) continue;
			const int mxs = int((pos >> 32) & (L.mapw - 1));
			const int tx = mxs / cs;
			if (tx != last)
			{
				// decode this character's line, in screen order
				const pattern p = fetch(L, tx, ty);
				last = tx;
				const int sy = (p.flip & 2) ? cs - 1 - py : py;
				for (int px = 0; px < cs; px++)
				{
					const int sx = (p.flip & 1) ? cs - 1 - px : px;
					const uint32_t code = p.code + uint32_t(L.tile_size ? ((sx >> 3) + 2 * (sy >> 3)) * spacing(L) : 0);
					row[px] = colour(L, p, code, (sy & 7) * 8 + (sx & 7));
				}
			}
			const uint32_t cv = row[mxs % cs];
			if (cv & dot_clear) continue;
			sink(f + off, cv);
		}
	}

	// per native line: scroll and zoom after line scroll. sx, sy, ix as MAME uses them (tile walk); x16 / y16 the
	// continuous 16.16 map coordinates of the line's first dot and of the line itself.
	struct line_scroll { std::vector<int16_t> sx, sy; std::vector<uint32_t> ix; std::vector<int64_t> x16, y16; };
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
			// the hardware (VDP2 manual, line scroll table; Mednafen DrawLine): a table entry every `interval` lines,
			// X and Y as 11.8 values added to the scroll, the Y one restarting the line count, zoom as 3.8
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
		// MAME (vdp2_check_tilemap_with_linescroll): runs of lines with equal table values, integer parts only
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

	// one fine line of a tile layer, into the sink, inside an optional clip rectangle (native coordinates)
	template <typename Sink> void tiles_line(const tile_layer &L, const line_scroll &s, int fy, const Sink &sink, const uint8_t *sw,
			int clip_y0 = 0, int clip_y1 = 1 << 30, int clip_x0 = -(1 << 30), int clip_x1 = 1 << 30) const
	{
		const int y = fy / n;
		if (y < clip_y0 || y > clip_y1) return;
		// widescreen: past the 4:3 edges, except for layers kept to the 4:3 middle (HUDs)
		const int x0 = std::max(L.hud ? 0 : -ml, clip_x0), x1 = std::min(L.hud ? width - 1 : width - 1 + mr, clip_x1);
		if (x0 > x1) return;
		if (n == 1 && q.nbg_tile_by_tile) { tiles_mame(L, y, s.sx[size_t(y)], s.sy[size_t(y)], s.ix[size_t(y)], L.incy, x0, x1, sink, sw); return; }
		if (s.ix[size_t(y)] == 0 || L.incy == 0) return;
		const int64_t mx = s.x16[size_t(y)] & ((int64_t(L.mapw) << 16) - 1);
		const int64_t my = (s.y16[size_t(y)] & ((int64_t(L.maph) << 16) - 1)) + int64_t(L.incy) * (fy % n) / n;
		tiles_fine(L, y, mx, my, int64_t(s.ix[size_t(y)]), x0 * n, x1 * n + n - 1, sink, sw);
	}

	// ---------------------------------------------------------------- rotation layers

	struct rot_table
	{
		int32_t xst, yst, zst, dxst, dyst, dx, dy, A, B, C, D, E, F, px, py, pz, cx, cy, cz, mx, my, kx, ky;
		uint32_t kast;
		int32_t dkast, dkax;
	};
	struct rot_layer
	{
		tile_layer L;
		int rp = 1;                       // 1 = parameter A, 2 = B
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
		const uint32_t *plane = nullptr;  // pre-drawn plane (prx x pry), packed dots, 0 where transparent; or none
		tile_layer unfaded;               // the layer as the plane is drawn (no colour offset through the palette)
		line_scroll flat;                 // for the unrotated case
		int win_x0 = -(1 << 30), win_x1 = 1 << 30, win_y0 = 0, win_y1 = 1 << 30;
		bool skip = false;                // drawn only through another parameter (mode 2, hardware)
		int fallback = -1;                // mode 2, hardware: the parameter used where this one's coefficient is MSB-set
		window_ctl roz_win, rp_win;
	};

	// vdp2_fill_rotation_parameter_table
	rot_table rotation_table(int rp) const
	{
		uint32_t a = ((uint32_t(R(0x0bc) & 7) << 16) | R(0x0be)) << 1;
		if (rp == 1) a &= ~0x80u; else a |= 0x80;
		const uint32_t d = a / 4;
		auto v = [&](int i) { return vram32(d + uint32_t(i)); };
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
		const uint16_t ktctl = R(0x0b4), rprctl = R(0x0b2);
		const int sh = rp == 1 ? 0 : 8;
		if (!((ktctl >> (sh + 5)) & 3))   // read control, unless the undocumented bits are set
		{
			if (!((rprctl >> sh) & 1)) t.xst = 0;
			if (!((rprctl >> (sh + 1)) & 1)) t.yst = 0;
			if (!((rprctl >> (sh + 2)) & 1)) t.dkax = 0;
		}
		return t;
	}

	// the rotation layer's registers (vdp2_draw_RBG0, or NBG0's for RBG1) and vdp2_draw_rotation_screen's setup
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
		r.t = rotation_table(rp);
		r.roz_win = window_of(R(0x0d4), hw_mix);
		r.rp_win = window_of(R(0x0d6), hw_mix);
		r.L.plane_size = rp == 1 ? (R(0x03a) >> 8) & 3 : (R(0x03a) >> 12) & 3;
		switch (r.L.plane_size)   // (bitmap rotation layers are not drawn; see compose)
		{
		case 0: r.planex = r.planey = 2048; break;
		case 1: r.planex = 4096; r.planey = 2048; break;
		case 2: r.planex = r.planey = 0; break;
		case 3: r.planex = r.planey = 4096; break;
		}
		const rot_table &t = r.t;
		const bool plain = t.A == 0x10000 && t.B == 0 && t.C == 0 && t.D == 0 && t.E == 0x10000 && t.F == 0 && t.dxst == 0 && t.dyst == 0x10000 &&
				t.dx == 0x10000 && t.dy == 0 && t.kx == 0x10000 && t.ky == 0x10000 && (R(0x0b0) & 3) < 2;
		// MAME draws an unrotated plane as a plain tile map; the hardware runs the same rotation arithmetic either way
		r.rotated = !plain || !q.roz_coefficient_quirks;
		prepare(r.L);
		if (!r.rotated)
		{
			// drawn as a plain tile map scrolled by mx, my (and a window as a clip rectangle)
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
		// the plane is pre-drawn without colour calculation; at copy time MAME always blends by ratio (the hardware
		// follows CCMD)
		r.blend = r.L.cc ? (q.roz_coefficient_quirks ? blend_alpha : r.L.blend) : blend_none;
		return r;
	}

	// one character row of the pre-drawn rotation plane (MAME's roz_bitmap: the tile map at 1:1 from its origin,
	// drawn without colour offset). Packed dots (dot_*), 0 where transparent.
	void plane_row(const tile_layer &L, int ty, int prx, int pry, uint32_t *plane, uint32_t &code_lo, uint32_t &code_hi) const
	{
		const int cs = L.tile_size ? 16 : 8;
		for (int tx = 0; tx * cs < prx; tx++)
		{
			const pattern p = fetch(L, tx, ty);
			code_lo = std::min(code_lo, p.code);
			code_hi = std::max(code_hi, p.code);
			for (int py = 0; py < cs && ty * cs + py < pry; py++)
			{
				uint32_t *row = plane + size_t(ty * cs + py) * size_t(prx) + size_t(tx * cs);
				const int sy = (p.flip & 2) ? cs - 1 - py : py;
				for (int px = 0; px < cs && tx * cs + px < prx; px++)
				{
					const int sx = (p.flip & 1) ? cs - 1 - px : px;
					const uint32_t code = p.code + uint32_t(L.tile_size ? ((sx >> 3) + 2 * (sy >> 3)) * spacing(L) : 0);
					const uint32_t c = colour(L, p, code, (sy & 7) * 8 + (sx & 7));
					row[px] = (c & dot_clear) ? 0 : c;
				}
			}
		}
	}
	// one dot of the rotation plane read straight from the map, as the hardware does (no pre-drawn plane); the same
	// dot plane_row would have drawn there
	struct rot_state;
	uint32_t plane_dot(const rot_layer &r, rot_state &st, int px, int py) const;
	// roz_black_transparent: MAME tests the pre-drawn colour (black = transparent); the hardware the dot itself
	bool plane_shows(uint32_t pix, bool opaque) const
	{
		if (q.roz_black_transparent) return opaque || (pix & 0xffffff);
		return pix & dot_drawn;
	}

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
	void set_coeff(const rot_layer &r, int32_t c, int32_t &kx, int32_t &ky, int32_t &xp) const
	{
		switch (r.coeff_mode)
		{
		case 0: kx = ky = c; break;
		case 1: kx = c; break;
		case 2: ky = c; break;
		case 3: xp = c; break;
		}
	}

	// one parameter's state for one fine line (vdp2_copy_roz_bitmap's per-line part)
	struct rot_state
	{
		int y = 0;
		bool line_off = false;            // the line's coefficient has the MSB set
		int32_t xsp = 0, ysp = 0, kx = 0, ky = 0, xp = 0;
		uint32_t kline = 0;
		int32_t xs = 0, ys = 0, dxs = 0, dys = 0;
		int64_t sx64 = 0, sy64 = 0;   // dxs and dys a fine dot, 16.32, rounded toward 0
		int32_t rx = 0, ry = 0;       // what that rounding leaves: (dxs << 16) - sx64 * n (and for y)
		bool per_dot = false;
		int64_t kstep = 0, hstep = 0;     // above scale 1, per-dot coefficient: steps per fine dot
		// the per-dot coefficient: the two table entries around the position, read once per entry
		uint32_t last_idx = ~0u;
		// the last character read straight from the map (no pre-drawn plane)
		int ctx = -1, cty = -1;
		pattern cp;
		bool ok0 = false, ok1 = false;
		int32_t v0 = 0, v1 = 0;
	};
	rot_state rot_begin(const rot_layer &r, int fy) const
	{
		rot_state st;
		const rot_table &t = r.t;
		st.y = fy / n;
		const int vs = (lsmd & 3) == 3 ? 1 : 0, hs = (hres & 2) ? 1 : 0;
		// the line count, 16.16 (halved in double-density interlace); fractional above scale 1
		const int32_t v = n == 1 ? (st.y << (16 - vs)) : int32_t((int64_t(fy) << (16 - vs)) / n);
		const int32_t ax = wsub(wadd(t.xst, mul16(t.dxst, v)), t.px), ay = wsub(wadd(t.yst, mul16(t.dyst, v)), t.py), az = wsub(t.zst, t.pz);
		st.xsp = wadd(mul16(t.A, ax), mul16(t.B, ay), mul16(t.C, az));
		st.ysp = wadd(mul16(t.D, ax), mul16(t.E, ay), mul16(t.F, az));
		// the coefficient table position for this line (vcnt >> vcnt_shift), fractional above scale 1
		st.kline = n == 1 ? t.kast + uint32_t(t.dkast * (st.y >> vs)) : t.kast + uint32_t(int32_t((int64_t(t.dkast) * fy) / (int64_t(n) << vs)));
		st.kx = t.kx; st.ky = t.ky; st.xp = r.xp;
		st.per_dot = r.use_coeff && t.dkax != 0;
		st.kstep = (int64_t(t.dkax) << 16) / n;
		st.hstep = (int64_t(1) << (32 - hs)) / n;
		if (!st.per_dot)
		{
			if (r.use_coeff)
			{
				int32_t c;
				if (!coeff(r, st.kline, n > 1, c)) { st.line_off = true; return st; }
				set_coeff(r, c, st.kx, st.ky, st.xp);
			}
			st.xs = wadd(mul16(st.kx, st.xsp), st.xp);
			st.ys = wadd(mul16(st.ky, st.ysp), r.yp);
			st.dxs = mul16(st.kx, mul16(r.dx, 1 << (16 - hs)));
			st.dys = mul16(st.ky, mul16(r.dy, 1 << (16 - hs)));
			st.sx64 = (int64_t(st.dxs) << 16) / n;
			st.sy64 = (int64_t(st.dys) << 16) / n;
			st.rx = int32_t((int64_t(st.dxs) << 16) - st.sx64 * n);
			st.ry = int32_t((int64_t(st.dys) << 16) - st.sy64 * n);
		}
		return st;
	}
	// what one fine dot of a parameter gives: nothing (outside the plane or a window), "coefficient off", or a dot
	enum { rot_nothing = 0, rot_coeff_off = 1, rot_dot = 2 };
	// the windows of a parameter on its fine line (nullptr: no window hides anything): the rotation layer's window,
	// and in mode 3 the rotation-parameter window choosing A or B (vdp2_roz_mode3_window)
	const uint8_t *rot_mask(const rot_layer &r, const rot_state &st, const uint8_t *sw, std::vector<uint8_t> &buf) const
	{
		if (st.per_dot && q.roz_coefficient_quirks) return nullptr;   // MAME: no windows with per-dot coefficients
		const window_ctl &a = r.roz_win, &b = r.rp_win;
		const bool wa = a.en[0] || a.en[1] || a.en[2] || (hw_mix && a.logic);
		const bool wb = r.mode3 && (r.rp == 2 || b.en[0] || b.en[1] || b.en[2] || (hw_mix && b.logic));
		if (!wa && !wb) return nullptr;
		buf.assign(size_t(W), 1);
		window_mask(a, st.y, sw, buf.data(), false);
		if (r.mode3) window_mask(b, st.y, sw, buf.data(), r.rp == 2);
		return buf.data();
	}
	int rot_sample(const rot_layer &r, rot_state &st, int f, uint32_t &pix) const
	{
		int32_t x, yv;
		if (!st.per_dot)
		{
			if (st.line_off) return rot_coeff_off;
			if (n == 1) { x = wadd(st.xs, wmul(f, st.dxs)); yv = wadd(st.ys, wmul(f, st.dys)); }
			else
			{
				// xs + dxs * f / n exactly, rounded down (as tiles_fine: each native dot's fine dots start on its own
				// plane dot where the step is whole)
				x = int32_t(((int64_t(st.xs) << 16) + st.sx64 * f + floor_div(st.rx * f, n)) >> 16);
				yv = int32_t(((int64_t(st.ys) << 16) + st.sy64 * f + floor_div(st.ry * f, n)) >> 16);
			}
		}
		else
		{
			const rot_table &t = r.t;
			const int hs = (hres & 2) ? 1 : 0;
			int32_t c, hh;
			if (n == 1)
			{
				const uint32_t pos = st.kline + uint32_t(t.dkax * f);
				if ((pos >> 16) != st.last_idx) { st.last_idx = pos >> 16; st.ok0 = coeff(r, pos, false, st.v0); }
				if (!st.ok0) return rot_coeff_off;
				c = st.v0;
				hh = (f >> hs) << 16;
			}
			else
			{
				const uint32_t pos = uint32_t(((int64_t(st.kline) << 16) + st.kstep * f) >> 16);
				if ((pos >> 16) != st.last_idx)
				{
					st.last_idx = pos >> 16;
					st.ok0 = coeff(r, st.last_idx << 16, false, st.v0);
					st.ok1 = coeff(r, (st.last_idx + 1) << 16, false, st.v1);
				}
				const uint32_t frac = pos & 0xffff;
				if (st.ok0 && st.ok1) c = int32_t(st.v0 + ((int64_t(st.v1 - st.v0) * frac) >> 16));
				else if (frac < 0x8000) { if (!st.ok0) return rot_coeff_off; c = st.v0; }
				else { if (!st.ok1) return rot_coeff_off; c = st.v1; }
				hh = int32_t((st.hstep * f) >> 16);
			}
			set_coeff(r, c, st.kx, st.ky, st.xp);
			x = wadd(mul16(st.kx, wadd(st.xsp, mul16(r.dx, hh))), st.xp);
			yv = wadd(mul16(st.ky, wadd(st.ysp, mul16(r.dy, hh))), r.yp);
		}
		const int px = x >> 16, py = yv >> 16;
		if ((px & r.clipxmask) || (py & r.clipymask)) return rot_nothing;
		if (r.plane) pix = r.plane[size_t(py & (r.pry - 1)) * size_t(r.prx) + size_t(px & (r.prx - 1))];
		else pix = plane_dot(r, st, px & (r.prx - 1), py & (r.pry - 1));
		if (!plane_shows(pix, r.L.opaque)) return rot_nothing;
		return rot_dot;
	}

	// one fine line of a rotation layer (vdp2_copy_roz_bitmap), into the sink; with a fallback parameter (mode 2,
	// hardware), dots whose coefficient is MSB-set come from the fallback instead
	template <typename Sink> void rot_run(const rot_layer &r, const rot_layer *fb, int fy, const Sink &sink, const uint8_t *sw) const
	{
		rot_state st = rot_begin(r, fy), fst;
		if (fb) fst = rot_begin(*fb, fy);
		thread_local std::vector<uint8_t> mbuf, fbuf;
		const uint8_t *m = rot_mask(r, st, sw, mbuf), *fm = fb ? rot_mask(*fb, fst, sw, fbuf) : nullptr;
		const int off = ml * n;   // picture dot f is dot f - off of the line (negative left of the 4:3 picture)
		for (int f = 0; f < W; f++)
		{
			if (m && !m[f]) continue;
			uint32_t pix = 0;
			int got = rot_sample(r, st, f - off, pix);
			if (got == rot_coeff_off && fb && (!fm || fm[f])) got = rot_sample(*fb, fst, f - off, pix);
			if (got == rot_dot) sink(f, pix);
		}
	}

	// painting a rotation dot: MAME's colour offset at copy time, then the layer's blend
	struct rot_paint_sink
	{
		const frame *fr;
		const rot_layer *r;
		uint32_t *line;
		uint8_t *owner;
		void operator()(int f, uint32_t pix) const
		{
			uint32_t c = pix & 0xffffff;
			if (r->L.fade & 1) c = fr->offset(c, (r->L.fade & 2) ? 1 : 0);
			put(line[f], c, r->blend, r->L.alpha);
			if (owner) owner[f] = 4;
		}
	};

	void rot_line(const std::vector<rot_layer> &rot, const rot_layer &r, int fy, uint32_t *line, uint8_t *owner, hdot *dots, const uint8_t *sw) const
	{
		if (r.skip) return;
		const rot_layer *fb = r.fallback >= 0 ? &rot[size_t(r.fallback)] : nullptr;
		if (!r.rotated)
		{
			if (r.mode3 && r.rp == 2) return;
			with_sink(r.L, line, owner, 4, dots, [&](const auto &sink) { tiles_line(r.L, r.flat, fy, sink, sw, r.win_y0, r.win_y1, r.win_x0, r.win_x1); });
			return;
		}
		if (dots) rot_run(r, fb, fy, dot_sink{ this, &r.L, dots }, sw);
		else rot_run(r, fb, fy, rot_paint_sink{ this, &r, line, owner }, sw);
	}

	// ---------------------------------------------------------------- sprites (draw_sprites)

	struct sprite_setup
	{
		uint8_t prio[8] = {}, ccr[8] = {};
		int type = 0, colormask = 0, pshift = 0, pmask = 0, cshift = 0, cmask = 0, shadow = 0;
		int offset_pal = 0, color_mode = 0, interlace_fb = 0, double_x = 0;
		window_ctl win;
		std::vector<hdot> lut;            // hardware mixer, 8-bit types: the dot for each byte
		std::vector<uint8_t> lut_sw;
	};
	sprite_setup sprites() const
	{
		static const uint16_t colormask[] = { 0x07ff, 0x07ff, 0x07ff, 0x07ff, 0x03ff, 0x07ff, 0x03ff, 0x01ff, 0x007f, 0x003f, 0x003f, 0x003f, 0x00ff, 0x00ff, 0x00ff, 0x00ff };
		static const uint16_t pshift[] = { 14, 13, 14, 13, 13, 12, 12, 12, 7, 7, 6, 0, 7, 7, 6, 0 };
		static const uint16_t pmask[] = { 3, 7, 1, 3, 3, 7, 7, 7, 1, 1, 3, 0, 1, 1, 3, 0 };
		static const uint16_t cshift[] = { 11, 11, 11, 11, 10, 11, 10, 9, 0, 6, 0, 6, 0, 6, 0, 6 };
		static const uint16_t cmask[] = { 7, 3, 7, 3, 7, 1, 3, 7, 0, 1, 0, 3, 0, 1, 0, 3 };
		static const uint16_t shadow[] = { 0, 0, 0x8000, 0x8000, 0x8000, 0x8000, 0x8000, 0x8000, 0, 0, 0, 0, 0, 0, 0, 0 };
		sprite_setup s;
		for (int i = 0; i < 4; i++)
		{
			s.prio[i * 2] = uint8_t(R(0x0f0 + i * 2) & 7);
			s.prio[i * 2 + 1] = uint8_t((R(0x0f0 + i * 2) >> 8) & 7);
			s.ccr[i * 2] = uint8_t(R(0x100 + i * 2) & 0x1f);
			s.ccr[i * 2 + 1] = uint8_t((R(0x100 + i * 2) >> 8) & 0x1f);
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
		s.win = window_of(R(0x0d4) >> 8, hw_mix);
		if (hw_mix && (s.type & 8)) sprite_table(s);
		return s;
	}

	const uint16_t *sprite_fb_line(const sprite_setup &s, int fy) const
	{
		int fby = fy;
		if (s.interlace_fb) fby = (((fy / n) >> 1) * n) + fy % n;
		return v1->line(fb_which, fb_mode, fb_die, fby);
	}
	// the framebuffer column (in VDP1's stored line, its margin first) of picture dot f
	int sprite_fb_x(const sprite_setup &s, int f) const
	{
		if (!s.double_x) return f + (fb_cap - ml) * n;
		return ((nx(f) >> 1) + fb_cap) * n + f % n;
	}

	// the priority of each sprite dot on fine line fy (0: none, or outside the sprite window), and which occur
	unsigned sprite_scan(const sprite_setup &s, int fy, uint8_t *prio) const
	{
		const int y = fy / n;
		const uint16_t *fb = sprite_fb_line(s, fy);
		const bool windows = s.win.en[0] || s.win.en[1];
		unsigned present = 0;
		for (int f = 0; f < W; f++)
		{
			const uint32_t pix = fb[sprite_fb_x(s, f)];
			uint8_t pr = ((pix & 0x8000) && s.color_mode) ? s.prio[0] : s.prio[(pix >> s.pshift) & s.pmask];
			if (windows && !window(s.win, s.double_x ? nx(f) >> 1 : nx(f), s.interlace_fb ? y >> 1 : y)) pr = 0;
			prio[f] = pr;
			present |= 1u << pr;
		}
		return present;
	}

	// a sprite dot decoded by type (VDP2 manual, sprite data types; Mednafen DrawSpriteData): priority and colour
	// calculation ratio selectors, colour code, normal shadow, and the MSB (shadow / sprite window) bit
	struct sprite_dot { int pr = 0, cc = 0; uint32_t dc = 0; bool nshad = false, sd = false; };
	static sprite_dot decode_sprite(int type, uint32_t src)
	{
		sprite_dot d;
		auto set = [&](int prs, int prm, int ccs, int ccm, uint32_t dcm) {
			d.pr = int(src >> prs) & prm; d.cc = int(src >> ccs) & ccm; d.dc = src & dcm; d.nshad = d.dc == dcm - 1;
		};
		switch (type)
		{
		case 0x0: set(14, 3, 11, 7, 0x7ff); break;
		case 0x1: set(13, 7, 11, 3, 0x7ff); break;
		case 0x2: set(14, 1, 11, 7, 0x7ff); d.sd = src >> 15; break;
		case 0x3: set(13, 3, 11, 3, 0x7ff); d.sd = src >> 15; break;
		case 0x4: set(13, 3, 10, 7, 0x3ff); d.sd = src >> 15; break;
		case 0x5: set(12, 7, 11, 1, 0x7ff); d.sd = src >> 15; break;
		case 0x6: set(12, 7, 10, 3, 0x3ff); d.sd = src >> 15; break;
		case 0x7: set(12, 7, 9, 7, 0x1ff); d.sd = src >> 15; break;
		case 0x8: set(7, 1, 0, 0, 0x7f); break;
		case 0x9: set(7, 1, 6, 1, 0x3f); break;
		case 0xa: set(6, 3, 0, 0, 0x3f); break;
		case 0xb: set(0, 0, 6, 3, 0x3f); break;
		case 0xc: set(7, 1, 0, 0, 0xff); break;
		case 0xd: set(7, 1, 6, 1, 0xff); break;
		case 0xe: set(6, 3, 0, 0, 0xff); break;
		default: set(0, 0, 6, 3, 0xff); break;
		}
		return d;
	}

	// the sprite dots of priority `pri` on fine line fy (prio from sprite_scan). With sprite_shadow_halves_painted off
	// the shadows follow the hardware: a normal shadow halves the dot below only if the layer that painted it has its
	// SDCTL bit set (owner), and in types 2-7 an MSB-set dot is a self-shadow or, with TPSDSL, a transparent shadow.
	void sprite_line(const sprite_setup &s, int pri, int fy, uint32_t *line, const uint8_t *prio, uint8_t *owner) const
	{
		bool any = false;
		for (int i = 0; i <= s.pmask; i++) any = any || s.prio[i] == pri;
		if (!any) return;
		const uint16_t spctl = R(0x0e0), cccr = R(0x0ec), sdctl = R(0x0e2);
		const int caos = (R(0x0e6) >> 4) & 7;
		const bool ccmd = cccr & 0x100;
		int alpha_enabled = 0, shadow = s.shadow;
		if (cccr & 0x40)
		{
			const int ccn = (spctl >> 8) & 7;
			switch ((spctl >> 12) & 3)
			{
			case 0: if (pri <= ccn) alpha_enabled = 1; break;
			case 1: if (pri == ccn) alpha_enabled = 1; break;
			case 2: if (pri >= ccn) alpha_enabled = 1; break;
			case 3: alpha_enabled = 2; shadow = 0; break;
			}
		}
		const uint16_t *fb = sprite_fb_line(s, fy);
		const bool hw_shadow = !q.sprite_shadow_halves_painted;
		for (int f = 0; f < W; f++)
		{
			if (prio[f] != pri) continue;
			uint32_t pix = fb[sprite_fb_x(s, f)];
			uint32_t &d = line[f];
			if ((pix & 0x8000) && s.color_mode)
			{
				if (alpha_enabled == 0 && (spctl & 0x10) && pix == 0x8000) continue;   // sprite window on
				uint32_t c = from555(pix);
				if (s.offset_pal) c = offset(c, (R(0x112) >> 6) & 1);
				if (alpha_enabled == 0) d = c;
				else d = ccmd ? add_blend(d, c) : alpha_blend(d, c, cc_alpha(s.ccr[0]));
				if (owner) owner[f] = 6;
				continue;
			}
			if (hw_shadow)
			{
				const uint32_t src = (s.type & 8) ? (pix & 0xff) : pix;
				const sprite_dot sd = decode_sprite(s.type, src);
				auto shadow_below = [&] { if (owner && ((sdctl >> owner[f]) & 1)) d = halve(d); };
				if (sd.nshad) { shadow_below(); continue; }
				bool self = false;
				if (sd.sd && !(spctl & 0x10))
				{
					if (!(src & 0x7fff)) { if (sdctl & 0x100) shadow_below(); continue; }
					self = true;
				}
				if (!src) continue;
				const uint32_t pen = ((sd.dc + (uint32_t(caos) << 8)) & 0x7ff) + uint32_t(s.offset_pal);
				int ccr = alpha_enabled ? s.ccr[sd.cc] : 0;
				if (alpha_enabled == 2 && !(pix & 0x8000)) ccr = 0;
				if (ccr > 0) d = ccmd ? add_blend(d, pens[pen]) : alpha_blend(d, pens[pen], cc_alpha(ccr));
				else d = pens[pen];
				if (self) d = halve(d);
				if (owner) owner[f] = 6;
				continue;
			}
			if (alpha_enabled == 0)
			{
				if ((pix & 0x8000) && (sdctl & 0x100)) d = halve(d);
				else
				{
					pix &= uint32_t(s.colormask);
					if (pix == uint32_t(s.colormask - 1)) { if (sdctl & 0x3f) d = halve(d); }
					else if (pix)
					{
						pix = ((pix + (uint32_t(caos) << 8)) & 0x7ff) + uint32_t(s.offset_pal);
						d = pens[pix];
					}
				}
			}
			else
			{
				int ccr = s.ccr[(pix >> s.cshift) & s.cmask];
				if (alpha_enabled == 2 && !(pix & 0x8000)) ccr = 0;
				pix &= uint32_t(s.colormask);
				if (pix == uint32_t(s.colormask - 1)) { if (sdctl & 0x3f) d = halve(d); }
				else if (pix)
				{
					pix = ((pix + (uint32_t(caos) << 8)) & 0x7ff) + uint32_t(s.offset_pal);
					if (ccr > 0) d = ccmd ? add_blend(d, pens[pix]) : alpha_blend(d, pens[pix], cc_alpha(ccr));
					else d = pens[pix];
				}
			}
			if ((pix & uint32_t(shadow)) && (pix & ~uint32_t(shadow))) d = halve(d);
			if (owner) owner[f] = 6;   // (who painted last: the widescreen wings ask)
		}
	}

	// the hardware mixer's sprite dots and sprite window bits for fine line fy (Mednafen DrawSpriteData)
	hdot sprite_hdot(const sprite_setup &s, uint32_t src, uint8_t &swbit) const
	{
		const uint16_t spctl = R(0x0e0), cccr = R(0x0ec), sdctl = R(0x0e2);
		const bool winen = spctl & 0x10, cce_layer = cccr & 0x40;
		const int cond = (spctl >> 12) & 3, ccn = (spctl >> 8) & 7, caos = (R(0x0e6) >> 4) & 7;
		hdot h;
		if (R(0x110) & 0x40) h.flags |= f_coe;
		if (R(0x112) & 0x40) h.flags |= f_cosel;
		if (R(0x0e8) & 0x20) h.flags |= f_lce;
		if (cce_layer) h.flags |= f_layercce;
		bool tp = false, sd = false;
		int pr = 0, cc = 0;
		if (s.color_mode && (src & 0x8000))
		{
			h.rgb = from555(src);
			h.flags |= f_isrgb;
			if (cce_layer && cond == 3) h.flags |= f_cce;
			if (s.type & 8) tp = !(src & 0xff);
			else if (winen && s.type >= 2 && s.type <= 7) tp = !(src & 0x7fff);
		}
		else
		{
			if (s.type & 8) src &= 0xff;
			tp = !src;
			const sprite_dot d = decode_sprite(s.type, src);
			pr = d.pr; cc = d.cc; sd = d.sd;
			const uint32_t pen = (uint32_t(caos << 8) + d.dc) & 0x7ff;
			h.rgb = pens[pen];
			if (cce_layer && cond == 3 && pen_msb[pen]) h.flags |= f_cce;
			if (d.nshad) h.flags |= f_doshad;
			else if (winen) { if (s.type >= 2 && s.type <= 7) tp = !(src & 0x7fff); }
			else if (sd)
			{
				if (src & 0x7fff) h.flags |= f_selfshad;
				else if (sdctl & 0x100) h.flags |= f_doshad;
				else tp = true;
			}
		}
		h.prio = tp ? 0 : s.prio[pr];
		h.ratio = s.ccr[cc];
		if (cce_layer)
		{
			const int p = s.prio[pr];
			if ((cond == 0 && p <= ccn) || (cond == 1 && p == ccn) || (cond == 2 && p >= ccn)) h.flags |= f_cce;
		}
		swbit = uint8_t(winen && sd);
		return h;
	}
	// the decoded dots of the 8-bit sprite types, once per frame
	void sprite_table(sprite_setup &s) const
	{
		s.lut.resize(256);
		s.lut_sw.resize(256);
		for (uint32_t i = 0; i < 256; i++) s.lut[i] = sprite_hdot(s, i, s.lut_sw[i]);
	}

	// the hardware mixer's sprite dots and sprite window bits for fine line fy (Mednafen DrawSpriteData), with the
	// sprite layer's own windows
	__attribute__((noinline)) void sprite_dots(const sprite_setup &s, int fy, hdot *out, uint8_t *sw) const
	{
		const uint16_t *fb = sprite_fb_line(s, fy);
		const int y = fy / n;
		const bool windows = s.win.en[0] || s.win.en[1] || s.win.en[2] || s.win.logic;
		const bool rgb_possible = s.color_mode;
		for (int f = 0; f < W; f++)
		{
			const uint32_t src = fb[sprite_fb_x(s, f)];
			if (!s.lut.empty() && !(rgb_possible && (src & 0x8000))) { out[f] = s.lut[src & 0xff]; sw[f] = s.lut_sw[src & 0xff]; }
			else out[f] = sprite_hdot(s, src, sw[f]);
		}
		if (windows)
			for (int f = 0; f < W; f++)
				if (!window(s.win, s.double_x ? nx(f) >> 1 : nx(f), s.interlace_fb ? y >> 1 : y, sw[f])) out[f].prio = 0;
	}

	// ---------------------------------------------------------------- back screen (vdp2_draw_back) and line colour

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
	void back_line(int fy, uint32_t *line) const
	{
		const uint16_t tvmd = R(0x000);
		if (!(tvmd & 0x100) && !(tvmd & 0x8000)) { std::fill(line, line + W, 0); return; }
		std::fill(line, line + W, back_colour(fy / n, true));
	}
	uint32_t line_colour(int y) const
	{
		const uint32_t mask = vram8mbit() ? 0x7ffff : 0x3ffff;
		const uint32_t lcta = (uint32_t(R(0x0a8) & 7) << 16) | R(0x0aa);
		uint32_t a = (lcta & mask) << 1;
		if (R(0x0a8) & 0x8000) a += uint32_t((y / ((lsmd == 3) + 1)) << 1);
		return pens[vram16(a) & 0x7ff];
	}

	// ---------------------------------------------------------------- the hardware mixer

	// one fine line from the layers' dots (VDP2 manual, priority / colour calculation / colour offset / shadow;
	// Mednafen MixIt): the top layer by priority (ties: sprite, RBG0, NBG0, NBG1, NBG2, NBG3; the back screen below all
	// of them), a normal-shadow sprite dot passing to the layer below; colour calculation with the next layer (line
	// colour inserted for line-colour layers, extended colour calculation averaging the next two); the top layer's
	// colour offset; shadow halving.
	__attribute__((noinline)) void mix_line(int fy, const hdot *const lay[6], const uint8_t *sw, uint32_t *line) const
	{
		const int y = fy / n;
		const uint16_t cccr = R(0x0ec);
		const bool ccmd = cccr & 0x100, ccrtmd = cccr & 0x200, excc = cccr & 0x400;
		const int crmd = (R(0x00e) >> 12) & 3;
		hdot back;
		back.rgb = back_colour(y, false);
		back.flags = f_isrgb;
		if (R(0x110) & 0x20) back.flags |= f_coe;
		if (R(0x112) & 0x20) back.flags |= f_cosel;
		if (R(0x0e2) & 0x20) back.flags |= f_shaden;
		back.ratio = uint8_t((R(0x10e) >> 8) & 0x1f);
		hdot lc;
		const bool lce_any = R(0x0e8) & 0x3f;
		if (lce_any) { lc.rgb = line_colour(y); lc.ratio = uint8_t(R(0x10e) & 0x1f); }
		const window_ctl ccw = window_of(R(0x0d6) >> 8, true);
		const bool ccw_on = ccw.en[0] || ccw.en[1] || ccw.en[2] || ccw.logic;
		const hdot nulldot;
		// the back screen alone, with its colour offset
		const uint32_t back_out = (back.flags & f_coe) ? offset(back.rgb, (back.flags & f_cosel) ? 1 : 0) : back.rgb;
		// each dot's top layer as priority * 8 + layer (0: none), a layer at a time (later layers win ties)
		thread_local std::vector<uint8_t> top_key;
		top_key.assign(size_t(W), 0);
		for (int l = 0; l < 6; l++)
		{
			const hdot *d = lay[l];
			uint8_t *k = top_key.data();
			for (int f = 0; f < W; f++)
			{
				const uint8_t key = d[f].prio ? uint8_t(d[f].prio * 8 + l) : 0;
				k[f] = std::max(k[f], key);
			}
		}
		for (int f = 0; f < W; f++)
		{
			// fast path: the top layer, and if it needs nothing from below and no colour offset, its colour
			{
				const int best = top_key[size_t(f)];
				if (!best) { line[f] = back_out; continue; }
				const hdot &t = lay[best & 7][f];
				if (!(t.flags & (f_cce | f_doshad | f_coe | f_selfshad))) { line[f] = t.rgb; continue; }
			}
			// the candidates, best first: key = priority * 8 + layer order
			const hdot *cand[8];
			int nc = 0;
			int keys[6];
			int order[6];
			int no = 0;
			for (int l = 0; l < 6; l++)
			{
				const hdot &d = lay[l][f];
				if (!d.prio) continue;
				keys[no] = d.prio * 8 + l;
				order[no++] = l;
			}
			// insertion sort, highest key first (at most six)
			for (int i = 1; i < no; i++)
				for (int j = i; j > 0 && keys[j] > keys[j - 1]; j--) { std::swap(keys[j], keys[j - 1]); std::swap(order[j], order[j - 1]); }
			for (int i = 0; i < no; i++) cand[nc++] = &lay[order[i]][f];
			cand[nc++] = &back;
			cand[nc++] = &nulldot;
			int at = 0;
			hdot top = *cand[at++];
			bool doshad = false;
			if (top.flags & f_doshad)
			{
				if (at < nc) top = *cand[at++];
				doshad = true;
			}
			// a shadow-only sprite dot below the top layer takes no part in colour calculation
			auto next = [&]() -> hdot {
				while (at < nc && (cand[at]->flags & f_doshad) && cand[at] != &back) at++;
				return at < nc ? *cand[at++] : nulldot;
			};
			uint32_t out = top.rgb;
			bool cce = top.flags & f_cce;
			if (cce && ccw_on && !window(ccw, nx(f), y, sw[f])) cce = false;
			if (cce)
			{
				hdot sec = next(), third = next();
				if ((top.flags & f_lce) && lce_any)
				{
					third = sec;
					sec = lc;
				}
				else if (excc && (sec.flags & f_layercce))
				{
					if (crmd == 0 || (third.flags & f_isrgb)) sec.rgb = average(sec.rgb, third.rgb);
				}
				if (ccmd) out = add_blend(top.rgb, sec.rgb);
				else
				{
					const int fore = (ccrtmd ? sec.ratio : top.ratio) ^ 0x1f, rest = 32 - fore;
					auto ch = [&](int sh) { return ((((top.rgb >> sh) & 0xff) * uint32_t(fore) + ((sec.rgb >> sh) & 0xff) * uint32_t(rest)) >> 5) & 0xff; };
					out = ch(16) << 16 | ch(8) << 8 | ch(0);
				}
			}
			if (top.flags & f_coe) out = offset(out, (top.flags & f_cosel) ? 1 : 0);
			if ((doshad && (top.flags & f_shaden)) || (top.flags & f_selfshad)) out = halve(out);
			line[f] = out;
		}
	}

	// ---------------------------------------------------------------- widescreen wings (the last stage, per line)
	//
	// Screens that can't widen (select, title, logos) are full-screen panels on layers kept to the 4:3 middle; past
	// their edges the wings would show whatever is behind the panel. So, per line and per side: when the outermost
	// wing_detect native columns of the 4:3 picture are covered by opaque dots of kept (HUD) layers and show them (no
	// other layer or sprite drawn over them there), that side's wing on that line continues the panel instead:
	//  - if one kept layer covers those columns by itself (the panel layer) and, drawn on past the edge as the
	//    hardware would draw it, at least wing_match of its wing dots use colours found in its own outer
	//    2 x wing_detect columns on this line (a tiled backdrop carrying on), the wing shows that layer, its other
	//    dots (junk past the panel's edge) the procedural fill;
	//  - else, if the panel layer's dots across its outer wing_edge columns repeat (within a tolerance: a tiled pattern
	//    whose tiles differ slightly, such as VF Kids' checkerboard) with a period of up to half that, the wing carries
	//    on that repeating pattern from the edge outward. A line whose own outer columns are interrupted too soon (a
	//    portrait drawn on the same layer near the edge) takes the pattern of the nearest line within wing_reach
	//    native lines whose outer columns look the same and that found one (a tiled pattern repeats down the screen);
	//  - otherwise the wing is the colour of the panel's outer wing_sample columns as composed this line, times our
	//    own procedural texture (wing_factor; no game pixels besides those live edge colours).
	// Either way the wing follows the composed edge's brightness and colour (after colour offset and colour
	// calculation), so fades take the wings along; VDP1 sprite dots in the wing keep the composed colour. Lines are
	// planned while composing and filled in a second pass over the picture (so a line can look at others); both are
	// pure functions of the frame, so thread counts don't change them, and at scale N they work in native units.
	// Hook for painted art later (as VF1 / VF2 Recomp ship): wing_fingerprint() identifies the panel by its layer's
	// map; a picture per fingerprint could replace the procedural fill in wings_line.
	static constexpr int wing_detect = 8, wing_sample = 4, wing_edge = 128;
	static constexpr float wing_match = 0.9f;
	static constexpr int wing_reach = 160;

	struct cover_sink
	{
		uint32_t *buf;   // the layer's colour, bit 31 set where it has an opaque dot
		int base;
		void operator()(int f, uint32_t c) const { buf[f - base] = (c & 0xffffff) | 0x80000000u; }
	};
	// a side's wing on one line (scratch per band, reused line to line)
	struct wing_plan
	{
		bool on = false, layer = false;
		bool flat = false;                  // the panel's own edge is one flat colour: the wing a solid fill of it
		int period = 0;                     // fine dots, when the panel's own repeating pattern is carried on
		std::vector<uint32_t> edge, dots;   // the panel layer's outer columns (from the edge inward); its wing dots
		std::vector<uint8_t> sprite;        // where VDP1 sprite dots are in the wing (they keep the composed colour)
		uint32_t layer_edge = 0;            // the panel layer's own mean edge colour (to follow the composed one)
	};
	// what the wing on `side` (0 left, 1 right) of fine line fy should be. hud: the kept layers as drawn (in the
	// middle); free: the same layers drawn past the edges.
	template <typename TopKept> void plan_wing(const tile_layer *const *hud, const tile_layer *free, const line_scroll *const *hs, int nh, int fy,
			int side, const uint8_t *sw, const TopKept &top_kept, wing_plan &w) const
	{
		w.on = w.layer = w.flat = false;
		w.period = 0;
		const int span = side ? mr : ml;
		if (!span) return;
		const int cols = std::min(wing_edge, width), det = std::min(wing_detect, width) * n, total = cols * n;
		const int x0 = side ? width - cols : 0, x1 = x0 + cols - 1, base = (x0 + ml) * n;
		w.edge.resize(size_t(total));
		auto at = [&](const std::vector<uint32_t> &b, int i) { return side ? b[size_t(total - 1 - i)] : b[size_t(i)]; };
		std::vector<uint32_t> one(static_cast<size_t>(total));
		uint8_t all[wing_detect * 8] = {};
		int best = -1, best_prio = -1;
		for (int k = 0; k < nh; k++)
		{
			std::fill(one.begin(), one.end(), 0u);
			tiles_line(*hud[k], *hs[k], fy, cover_sink{ one.data(), base }, sw, 0, 1 << 30, x0, x1);
			bool alone = true;
			for (int i = 0; i < det; i++)
			{
				const bool o = at(one, i) >> 31;
				alone = alone && o;
				if (o) all[i] = 1;
			}
			// the panel: the highest-priority kept layer covering the outer columns by itself (ties: as the mixer)
			if (alone && hud[k]->prio >= best_prio)
			{
				best = k;
				best_prio = hud[k]->prio;
				for (int i = 0; i < total; i++) w.edge[size_t(i)] = at(one, i);
			}
		}
		// covered, and the kept layers are what shows there (not a floor or sprites drawn over them)
		for (int i = 0; i < det; i++)
			if (!all[i] || !top_kept(side ? (ml + width) * n - 1 - i : ml * n + i)) return;
		w.on = true;
		if (best < 0) return;
		// the panel layer drawn on past the edge, and how much of it uses the colours of its own edge
		const int wx0 = side ? width : -ml, wx1 = side ? width + mr - 1 : -1, wbase = (wx0 + ml) * n;
		w.dots.assign(size_t(span * n), 0u);
		tiles_line(free[best], *hs[best], fy, cover_sink{ w.dots.data(), wbase }, sw, 0, 1 << 30, wx0, wx1);
		std::vector<uint32_t> palette;   // the colours of the panel's outer 2 x wing_detect columns
		for (int i = 0; i < std::min(total, 2 * det); i++)
			if (w.edge[size_t(i)] >> 31) palette.push_back(w.edge[size_t(i)]);
		std::sort(palette.begin(), palette.end());
		palette.erase(std::unique(palette.begin(), palette.end()), palette.end());
		int match = 0;
		for (uint32_t &d : w.dots)
		{
			if ((d >> 31) && std::binary_search(palette.begin(), palette.end(), d)) { match++; continue; }
			d = 0;   // not the panel's: the procedural fill there
		}
		w.layer = float(match) >= wing_match * float(w.dots.size());
		if (!w.layer && !find_period(w, total)) return;
		uint32_t r = 0, g = 0, b = 0;
		const int cnt = std::min(wing_sample, width) * n;
		for (int i = 0; i < cnt; i++) { const uint32_t c = w.edge[size_t(i)]; r += (c >> 16) & 0xff; g += (c >> 8) & 0xff; b += c & 0xff; }
		w.layer_edge = (r / uint32_t(cnt)) << 16 | (g / uint32_t(cnt)) << 8 | (b / uint32_t(cnt));
	}

	// whether the panel layer's outer dots (w.edge, from the edge inward) repeat; sets w.period (fine dots). The
	// window looked at shrinks from all wing_edge columns to 48 when something else on the layer interrupts the
	// pattern further in.
	bool find_period(wing_plan &w, int total) const
	{
		// at native resolution (the middle fine dot of each native dot)
		const int tn = total / n;
		int c[3][wing_edge];
		for (int i = 0; i < tn; i++)
		{
			const uint32_t v = w.edge[size_t(i * n + n / 2)];
			if (!(v >> 31)) { c[0][i] = -1; continue; }
			for (int k = 0; k < 3; k++) c[k][i] = int((v >> (k * 8)) & 0xff);
		}
		for (int win : { tn, tn * 3 / 4, tn / 2, tn * 3 / 8 })
		{
			if (win < 2 * 4) break;
			bool opaque = true;
			for (int i = 0; i < win && opaque; i++) opaque = c[0][i] >= 0;
			if (!opaque) continue;
			float mean[3] = {}, contrast = 0;
			for (int k = 0; k < 3; k++)
			{
				for (int i = 0; i < win; i++) mean[k] += float(c[k][i]);
				mean[k] /= float(win);
				for (int i = 0; i < win; i++) contrast += std::fabs(float(c[k][i]) - mean[k]);
			}
			contrast /= float(win * 3);
			if (contrast < 10.0f) { w.flat = true; return false; }   // nearly flat along the line: a solid fill of the edge colour
			float best = 0.25f * contrast;        // the most mismatch allowed, then the best found
			int best_p = 0;
			for (int p = 8; p * 2 <= win; p++)
			{
				const int count = (win - p) * 3;
				const int limit = int(best * float(count));
				int d = 0;
				for (int i = 0; i + p < win && d <= limit; i++)
					for (int k = 0; k < 3; k++) d += std::abs(c[k][i] - c[k][i + p]);
				if (d <= limit && float(d) / float(count) < best) { best = float(d) / float(count); best_p = p; }
			}
			if (best_p) { w.period = best_p * n; return true; }
		}
		return false;
	}

	// the procedural texture of every wing dot (side, fine line, fine dots out from the edge), which depends only on
	// the picture's shape and the variant: kept in vdp2_draw::m_wing_tex between frames
	void wing_texture(workers &pool) const
	{
		auto &t = const_cast<vdp2_draw &>(o);
		const int H = height * n, stride = std::max(ml, mr) * n;
		const std::vector<int> key = { n, H, ml, mr, o.wing_variant };
		if (key == t.m_wing_key) return;
		t.m_wing_key = key;
		t.m_wing_tex.assign(size_t(H) * 2 * size_t(stride), 1.0f);
		pool.run(std::min(H, pool.threads() * 4), [&](int b) {
			const int bands = std::min(H, pool.threads() * 4);
			for (int fy = H * b / bands; fy < H * (b + 1) / bands; fy++)
				for (int side = 0; side < 2; side++)
				{
					const int span = side ? mr : ml;
					float *row = t.m_wing_tex.data() + (size_t(fy) * 2 + size_t(side)) * size_t(stride);
					const float v = (float(fy) + 0.5f) / float(n);
					for (int d = 0; d < span * n; d++) row[d] = wing_factor((float(d) + 0.5f) / float(n), v, float(span), side);
				}
		});
	}

	// the panel's identity for painted art later: its layer's map at the 4:3 picture's two outer character columns
	uint64_t wing_fingerprint(const tile_layer &L) const
	{
		uint64_t h = 0xcbf29ce484222325ull;
		auto mix = [&](uint64_t v) { h = (h ^ v) * 0x100000001b3ull; };
		const int cs = L.tile_size ? 16 : 8;
		for (int ty = 0; ty * cs < height; ty++)
			for (int tx : { 0, 1, width / cs - 2, width / cs - 1 })
			{
				const pattern p = fetch(L, tx, ty);
				mix(p.code); mix(p.pal); mix(uint64_t(p.flip));
			}
		return h;
	}

	// our texture: smooth value noise from a hash of integer lattice points
	static float lattice(int x, int y, uint32_t seed)
	{
		uint32_t h = uint32_t(x) * 0x8da6b343u ^ uint32_t(y) * 0xd8163841u ^ seed * 0xcb1ab31fu;
		h ^= h >> 13; h *= 0x85ebca6bu; h ^= h >> 16;
		return float(h & 0xffff) * (2.0f / 65535.0f) - 1.0f;
	}
	static float value_noise(float x, float y, uint32_t seed)
	{
		const float fx = std::floor(x), fy = std::floor(y);
		const int ix = int(fx), iy = int(fy);
		float tx = x - fx, ty = y - fy;
		tx = tx * tx * (3 - 2 * tx);
		ty = ty * ty * (3 - 2 * ty);
		const float a = lattice(ix, iy, seed), b = lattice(ix + 1, iy, seed), c = lattice(ix, iy + 1, seed), d = lattice(ix + 1, iy + 1, seed);
		return (a + (b - a) * tx) + ((c + (d - c) * tx) - (a + (b - a) * tx)) * ty;
	}
	// the wing's brightness factor at u native dots out from the 4:3 edge (of a wing `span` dots wide), v native lines
	// down. Variant 0: flat edge colour; 1: brushed streaks (long along the line, a line or two high), 2: the same with
	// a gentle shading toward the picture's outer edge; 3: soft cloudy noise with the shading.
	float wing_factor(float u, float v, float span, int side) const
	{
		const uint32_t seed = 0x5a17u + uint32_t(side);
		float k = 1.0f;
		switch (o.wing_variant)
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
		if (o.wing_variant >= 2)
		{
			const float t = std::min(1.0f, u / std::max(span, 1.0f));
			k *= 1.0f - 0.22f * t * t;
		}
		return k;
	}

	// whether two lines' panel edges look the same (their outer 2 x wing_detect columns)
	bool same_edge(const wing_plan &a, const wing_plan &b, int tolerance) const
	{
		// as far as both are the panel layer's opaque dots, at least wing_detect columns and at most twice that
		const int lo = std::min(wing_detect, width) * n, hi = std::min(2 * wing_detect, width) * n;
		if (int(a.edge.size()) < hi || int(b.edge.size()) < hi) return false;
		int det = 0;
		while (det < hi && (a.edge[size_t(det)] >> 31) && (b.edge[size_t(det)] >> 31)) det++;
		if (det < lo) return false;
		int d = 0;
		for (int i = 0; i < det; i++)
		{
			for (int k = 0; k < 3; k++) d += std::abs(int((a.edge[size_t(i)] >> (k * 8)) & 0xff) - int((b.edge[size_t(i)] >> (k * 8)) & 0xff));
		}
		return d <= det * 3 * tolerance;   // within `tolerance` levels a channel on average
	}

	// the wing on `side` of fine line fy as planned (plans: two per fine line, all of the picture's)
	void wings_line(int fy, int side, uint32_t *line, const std::vector<wing_plan> &plans, int h) const
	{
		const wing_plan &own = plans[size_t(fy) * 2 + size_t(side)];
		if (!own.on) return;
		// a line without its own pattern borrows the nearest similar line's (same row within the native line)
		const wing_plan *src = &own;
		// (first a close likeness anywhere in reach, then a looser one; a line with a pattern before a flat one, and a
		// flat line keeps its own flatness when no patterned line is like it)
		if (!own.layer && !own.period && !own.edge.empty())
			for (int pass = 0; pass < (own.flat ? 2 : 4) && src == &own; pass++)
			{
				const int tolerance = pass & 1 ? 12 : 6;
				const bool want_flat = pass >= 2;
				for (int dy = 1; dy <= wing_reach && src == &own; dy++)
					for (int sgn : { -1, 1 })
					{
						const int fy2 = fy + sgn * dy * n;
						if (fy2 < 0 || fy2 >= h) continue;
						const wing_plan &o = plans[size_t(fy2) * 2 + size_t(side)];
						if (o.on && (want_flat ? o.flat : o.period != 0) && same_edge(own, o, tolerance)) { src = &o; break; }
					}
			}
		const wing_plan &w = *src;
		// the panel's composed edge colour on this line
		const int cols = std::min(wing_sample, width);
		const int e0 = side ? (ml + width - cols) * n : ml * n, e1 = e0 + cols * n;
		uint32_t r = 0, g = 0, b = 0;
		for (int f = e0; f < e1; f++) { r += (line[f] >> 16) & 0xff; g += (line[f] >> 8) & 0xff; b += line[f] & 0xff; }
		const float cnt = float(e1 - e0), cr = float(r) / cnt, cg = float(g) / cnt, cb = float(b) / cnt;
		// the panel layer's own dots follow the composed edge by each channel's ratio to the layer's edge colour
		auto ratio = [](float composed, uint32_t layer) { return layer ? std::min(composed / float(layer), 4.0f) : 1.0f; };
		const float kr = ratio(cr, (w.layer_edge >> 16) & 0xff), kg = ratio(cg, (w.layer_edge >> 8) & 0xff), kb = ratio(cb, w.layer_edge & 0xff);
		// the texture for this line's wing (worked out once per picture shape: see wing_texture)
		const float *tex = o.m_wing_tex.data() + (size_t(fy) * 2 + size_t(side)) * size_t(std::max(ml, mr) * n);
		const int w0 = side ? (ml + width) * n : 0, w1 = side ? W : ml * n;
		auto ch = [](float c) { return uint32_t(std::clamp(c + 0.5f, 0.0f, 255.0f)); };
		for (int f = w0; f < w1; f++)
		{
			if (!own.sprite.empty() && own.sprite[size_t(f - w0)]) continue;
			// d: fine dots out from the 4:3 edge
			const int d = side ? f - w0 : w1 - 1 - f;
			const uint32_t c = w.layer ? w.dots[size_t(f - w0)] : w.period ? w.edge[size_t(w.period - 1 - d % w.period)] : 0;
			if (c >> 31)
			{
				line[f] = ch(float((c >> 16) & 0xff) * kr) << 16 | ch(float((c >> 8) & 0xff) * kg) << 8 | ch(float(c & 0xff) * kb);
				continue;
			}
			const float k = w.flat ? 1.0f : tex[size_t(d)];
			line[f] = ch(cr * k) << 16 | ch(cg * k) << 8 | ch(cb * k);
		}
	}
};

uint32_t vdp2_draw::frame::plane_dot(const rot_layer &r, rot_state &st, int px, int py) const
{
	const tile_layer &L = r.unfaded;
	const int cs = L.tile_size ? 16 : 8;
	const int tx = px / cs, ty = py / cs;
	if (tx != st.ctx || ty != st.cty) { st.cp = fetch(L, tx, ty); st.ctx = tx; st.cty = ty; }
	const pattern &p = st.cp;
	const int sx = (p.flip & 1) ? cs - 1 - px % cs : px % cs, sy = (p.flip & 2) ? cs - 1 - py % cs : py % cs;
	const uint32_t code = p.code + uint32_t(L.tile_size ? ((sx >> 3) + 2 * (sy >> 3)) * spacing(L) : 0);
	const uint32_t c = colour(L, p, code, (sy & 7) * 8 + (sx & 7));
	return (c & dot_clear) ? 0 : c;
}

void vdp2_draw::note(const std::string &what)
{
	if (std::find(unported.begin(), unported.end(), what) == unported.end()) unported.push_back(what);
}

void vdp2_draw::compose(const frame_packet &p, const vdp1_draw &v1, workers &pool, std::vector<uint32_t> &pic, int &w, int &h)
{
	if (p.vdp2_regs.size() < 0x100) { w = h = 0; pic.clear(); return; }
	const size_t vn = std::min(p.vdp2_vram.size(), size_t(0x80000));
	std::memcpy(m_vram.data(), p.vdp2_vram.data(), vn);
	std::fill(m_vram.begin() + long(vn), m_vram.end(), 0);
	const size_t cn = std::min(p.vdp2_cram.size(), m_cram.size());
	std::memcpy(m_cram.data(), p.vdp2_cram.data(), cn);
	std::fill(m_cram.begin() + long(cn), m_cram.end(), 0);

	auto fp = std::make_unique<frame>(*this);
	frame &f = *fp;
	f.regs = p.vdp2_regs.data();
	f.vram = m_vram.data();
	f.cram = m_cram.data();
	f.n = v1.scale();
	f.v1 = &v1;
	f.hw_mix = !quirks.painter_order;
	f.fb_which = p.vdp1_display;
	f.fb_mode = p.vdp1_fb_mode == 0xff ? 0 : p.vdp1_fb_mode;
	f.fb_die = p.vdp1_double_interlace == 0xff ? 0 : p.vdp1_double_interlace;
	const uint16_t tvmd = f.R(0x000);
	f.lsmd = (tvmd >> 6) & 3;
	f.hres = tvmd & 7;
	static const int hw[4] = { 320, 352, 640, 704 }, vh[4] = { 224, 240, 256, 256 };
	f.width = hw[f.hres & 3];
	f.height = vh[((tvmd >> 4) & 3) & 1];   // NTSC: MAME masks VRES with 1
	if ((f.lsmd & 3) == 3) f.height *= 2;
	if (f.hres & 4) { f.height = 480; note("VDP2 exclusive monitor mode (HRES 4-7)"); }
	const int n = f.n;
	// widescreen: extra = round(width * aspect / (4/3)) - width native dots, split left and right (as far as VDP1's
	// framebuffer margin reaches)
	if (aspect > 4.0 / 3.0 + 1e-6 && !(f.hres & 4))
	{
		const int extra = int(std::lround(f.width * aspect * 3.0 / 4.0)) - f.width;
		f.ml = extra / 2;
		f.mr = extra - f.ml;
		const int dbl = (f.fb_mode == 0 && (f.hres & 2)) ? 2 : 1;
		f.ml = std::min(f.ml, v1.margin() * dbl);
	}
	f.fb_cap = v1.margin();
	f.W = (f.width + f.ml + f.mr) * n;
	w = f.W;
	h = f.height * n;
	pic.resize(size_t(w) * size_t(h));   // every line starts with the back screen

	f.palette();
	const bool disp = tvmd & 0x8000;

	// the layers in MAME's painting order within a priority
	tile_layer nb[4];
	frame::line_scroll ns[4];
	for (int k = 0; k < 4; k++)
	{
		nb[k] = f.nbg(k);
		f.prepare(nb[k]);
		if (nb[k].enabled && nb[k].bitmap) { note("VDP2 bitmap layer (NBG" + std::to_string(k) + ")"); nb[k].enabled = false; }
		if (nb[k].enabled && nb[k].depth >= 2) note("VDP2 tile layer in 2048/RGB colours (NBG" + std::to_string(k) + ")");
		if (nb[k].enabled && nb[k].vcs) note("VDP2 vertical cell scroll");
		if (nb[k].enabled && nb[k].depth >= 3) nb[k].enabled = false;
		if (nb[k].enabled) ns[k] = f.scrolls(nb[k]);
		// (not one behind the floor: with RBG0 on, an NBG under it in priority is the stage's backdrop, still for a
		// while (VF Remix's night city in Sarah's round intros, its scroll 0): kept in the middle it left the sides to
		// the wing fill, each line's edge dot drawn on, streaks. A HUD is drawn over the floor)
		auto fixed_across = [&](int n) {
			if (nb[n].scrollx != 0 || nb[n].fracx != 0) return false;
			if (!nb[n].ls_x) return true;
			for (const int64_t x : ns[n].x16)
				if (x != 0) return false;
			return true;
		};
		auto behind_floor = [&](int n) {
			const int pn = (f.R(n < 2 ? 0x0f8 : 0x0fa) >> ((n & 1) * 8)) & 7, pr = f.R(0x0fc) & 7;
			return (f.R(0x020) & 0x10) && pr > 0 && pn > 0 && pn < pr;
		};
		// widescreen: HUD layers stay in the 4:3 middle: the ones named, or else any NBG fixed to the screen
		// across (no horizontal scroll on any line, fraction and line scroll included: a line scroll table of zeros
		// is fixed too: VF Kids' PLAYER SELECT after a game over, its checkerboard's line scroll left on from an
		// earlier screen, its table all zeros; drawn on past the edges it showed the map's junk there, issue 46)
		if (f.ml || f.mr)
			nb[k].hud = hud_layers >= 0 ? bool((hud_layers >> k) & 1) : (fixed_across(k) && !(k == 0 && (f.R(0x020) & 0x20)) && !behind_floor(k));
	}
	const bool rbg1 = f.R(0x020) & 0x20;
	if (rbg1) note("VDP2 RBG1");
	if (f.hw_mix && (f.R(0x0ec) & 0x8000)) note("VDP2 gradation colour calculation");
	if (f.R(0x022) & 0x1f) note("VDP2 mosaic");

	// RBG0 (vdp2_draw_RBG0)
	std::vector<frame::rot_layer> rot;   // in drawing order (B before A in modes 2 and 3)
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
				// roz_coefficient_quirks off: parameter A, falling back to B where A's coefficient is MSB-set
				if (!quirks.roz_coefficient_quirks) { rot[0].skip = true; rot[1].fallback = 0; }
				break;
			case 3: rot.push_back(f.rotation(r0, 2, true)); rot.push_back(f.rotation(r0, 1, true)); break;
			}
		}
	}
	// pre-draw the rotation planes (MAME's roz_bitmap), a band of character rows per job
	for (auto &c : m_plane)
	{
		// MAME's VRAM watch: a write in the ranges the plane was drawn from marks it for redrawing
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
		r.unfaded = r.L;
		r.unfaded.fade = 0;
		// roz_plane_cache off: no pre-drawn plane, dots read from the map as they are needed (rot_sample)
		if (!quirks.roz_plane_cache) continue;
		plane_cache &c = m_plane[(r.rp - 1) & 1];
		const tile_layer &L = r.L;
		std::vector<int32_t> key = { L.name, L.enabled, L.opaque, L.depth, L.tile_size, L.bitmap, L.map_count, L.pnd, L.cnsm, L.splt, L.spcn,
				L.plane_size, L.caos, r.mode3, r.prx, r.pry, f.R(0x00e) & 0x3000, f.R(0x006) & 0x8000 };
		for (int i = 0; i < 16; i++) key.push_back(L.map_offset[i]);
		if (quirks.roz_plane_cache && !c.dirty && key == c.key && c.plane.size() == size_t(r.prx) * size_t(r.pry)) { r.plane = c.plane.data(); continue; }
		c.plane.resize(size_t(r.prx) * size_t(r.pry));
		tile_layer unfaded = L;
		unfaded.fade = 0;
		const int cs = L.tile_size ? 16 : 8, rows = (r.pry + cs - 1) / cs, jobs = std::min(rows, 32);
		std::vector<uint32_t> lo(size_t(jobs), ~0u), hi(size_t(jobs), 0);
		pool.run(jobs, [&](int b) {
			for (int ty = rows * b / jobs; ty < rows * (b + 1) / jobs; ty++) f.plane_row(unfaded, ty, r.prx, r.pry, c.plane.data(), lo[size_t(b)], hi[size_t(b)]);
		});
		// the ranges MAME then watches (draw_basic_tilemap's map_offset_min/max and tile_offset_min/max, in dwords)
		const uint32_t code_lo = *std::min_element(lo.begin(), lo.end()), code_hi = *std::max_element(hi.begin(), hi.end());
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
		r.plane = c.plane.data();
	}

	const frame::sprite_setup spr = f.sprites();
	if (spr.interlace_fb || spr.double_x) note("VDP2 sprite layer doubled across or down (approximate)");
	const int prin[4] = { f.R(0x0f8) & 7, (f.R(0x0f8) >> 8) & 7, f.R(0x0fa) & 7, (f.R(0x0fa) >> 8) & 7 };
	const int r0pri = f.R(0x0fc) & 7;
	// the painter's record of which layer painted each dot, needed only for the hardware shadow rules
	const bool track_owner = !f.hw_mix && !quirks.sprite_shadow_halves_painted;

	// widescreen wings: the kept (HUD) layers that are shown
	const tile_layer *hud[4];
	tile_layer hud_free[4];                  // the same layers, drawn on past the 4:3 edges
	const frame::line_scroll *hud_s[4];
	int nhud = 0;
	if ((f.ml || f.mr) && disp && wing_variant >= 0)
		for (int k = 3; k >= 0; k--)
			if (nb[k].enabled && nb[k].hud && prin[k] > 0 && !(k == 0 && rbg1))
			{
				hud[nhud] = &nb[k];
				hud_free[nhud] = nb[k];
				hud_free[nhud].hud = false;
				hud_s[nhud] = &ns[k];
				nhud++;
			}

	std::vector<frame::wing_plan> wplans(nhud ? size_t(h) * 2 : 0);

	const int bands = std::min(h, pool.threads() * 4);
	std::memcpy(m_prev_vram.data(), m_vram.data(), 0x80000);

	pool.run(bands, [&](int b) {
		const int y0 = int(int64_t(h) * b / bands), y1 = int(int64_t(h) * (b + 1) / bands);
		std::vector<uint8_t> prio(static_cast<size_t>(w)), owner((track_owner || nhud) ? size_t(w) : 0), sw(f.hw_mix ? size_t(w) : 0);
		std::vector<hdot> dots(f.hw_mix ? size_t(w) * 6 : 0);
		// widescreen wings: which sides of this line continue a full-screen kept panel, and how (from the kept layers;
		// filled in after the whole picture is composed). spr(f): a VDP1 sprite dot at picture dot f.
		auto plan_wings = [&](int fy, const uint8_t *swp, auto &&spr, auto &&top_kept) {
			if (!nhud) return;
			for (int side = 0; side < 2; side++)
			{
				frame::wing_plan &pl = wplans[size_t(fy) * 2 + size_t(side)];
				f.plan_wing(hud, hud_free, hud_s, nhud, fy, side, swp, top_kept, pl);
				if (!pl.on) continue;
				const int w0 = side ? (f.ml + f.width) * n : 0, w1 = side ? w : f.ml * n;
				pl.sprite.resize(size_t(w1 - w0));
				for (int i = w0; i < w1; i++) pl.sprite[size_t(i - w0)] = spr(i);
			}
		};
		for (int fy = y0; fy < y1; fy++)
		{
			uint32_t *line = pic.data() + size_t(fy) * size_t(w);
			if (!disp) { f.back_line(fy, line); continue; }
			if (f.hw_mix)
			{
				// layers in mixer order: NBG3, NBG2, NBG1, NBG0, RBG0, sprites
				std::fill(dots.begin(), dots.end(), hdot{});
				hdot *lay[6];
				for (int l = 0; l < 6; l++) lay[l] = dots.data() + size_t(l) * size_t(w);
				f.sprite_dots(spr, fy, lay[5], sw.data());
				for (int k = 3; k >= 0; k--)
				{
					if (!nb[k].enabled || (k == 0 && rbg1)) continue;
					f.tiles_line(nb[k], ns[k], fy, frame::dot_sink{ &f, &nb[k], lay[3 - k] }, sw.data());
				}
				for (auto &r : rot) f.rot_line(rot, r, fy, nullptr, nullptr, lay[4], sw.data());
				const hdot *const cl[6] = { lay[0], lay[1], lay[2], lay[3], lay[4], lay[5] };
				f.mix_line(fy, cl, sw.data(), line);
				plan_wings(fy, sw.data(), [&](int i) { return uint8_t(lay[5][i].prio != 0); }, [&](int i) {
					// the mixer's top layer at dot i (as mix_line picks it) is an NBG kept in the middle
					int best = 0, bl = -1;
					for (int l = 0; l < 6; l++)
						if (lay[l][i].prio && lay[l][i].prio * 8 + l > best) { best = lay[l][i].prio * 8 + l; bl = l; }
					return bl >= 0 && bl < 4 && nb[3 - bl].hud;
				});
				continue;
			}
			f.back_line(fy, line);
			uint8_t *own = (track_owner || nhud) ? owner.data() : nullptr;
			if (own) std::fill(owner.begin(), owner.end(), uint8_t(5));
			const unsigned sprites_present = f.sprite_scan(spr, fy, prio.data());
			for (int pri = 1; pri < 8; pri++)
			{
				for (int k = 3; k >= 0; k--)
					if (prin[k] == pri && nb[k].enabled)
					{
						if (k == 0 && rbg1) continue;
						f.with_sink(nb[k], line, own, uint8_t(k), nullptr, [&](const auto &sink) { f.tiles_line(nb[k], ns[k], fy, sink, nullptr); });
					}
				if (r0pri == pri)
					for (auto &r : rot) f.rot_line(rot, r, fy, line, own, nullptr, nullptr);
				if (sprites_present & (1u << pri)) f.sprite_line(spr, pri, fy, line, prio.data(), own);
			}
			plan_wings(fy, nullptr, [&](int i) { return uint8_t(prio[size_t(i)] != 0); },
					[&](int i) { return own && own[i] < 4 && nb[own[i]].hud; });   // the last painter there is a kept NBG
		}
	});
	// widescreen wings, second pass: fill the planned wings, now that every line's plan is known
	if (nhud) f.wing_texture(pool);
	if (nhud)
		pool.run(bands, [&](int b) {
			const int y0 = int(int64_t(h) * b / bands), y1 = int(int64_t(h) * (b + 1) / bands);
			for (int fy = y0; fy < y1; fy++)
				for (int side = 0; side < 2; side++) f.wings_line(fy, side, pic.data() + size_t(fy) * size_t(w), wplans, h);
		});
}

} // namespace stv
// ---------------------------------------------------------------------------------------------------------------- rbg_probe

namespace stv {

struct rbg_probe_impl : rbg_probe
{
	vdp2_draw owner;
	std::unique_ptr<vdp2_draw::frame> f;
	std::vector<vdp2_draw::frame::rot_layer> rot;
	struct line { int fy = -1; std::vector<vdp2_draw::frame::rot_state> st; };
	line cached;
	bool shows(double x, double y) override
	{
		vdp2_draw::frame &fr = *f;
		const int fx = int(std::floor(x * fr.n)), fy = int(std::floor(y * fr.n));
		if (fy < 0 || fy >= fr.height * fr.n) return false;
		if (cached.fy != fy)
		{
			cached.fy = fy;
			cached.st.clear();
			for (const auto &r : rot) cached.st.push_back(fr.rot_begin(r, fy));
		}
		for (size_t i = 0; i < rot.size(); i++)
		{
			const auto &r = rot[i];
			if (r.skip || !r.rotated) continue;
			uint32_t pix = 0;
			int got = fr.rot_sample(r, cached.st[i], fx, pix);
			if (got == vdp2_draw::frame::rot_coeff_off && r.fallback >= 0)
				got = fr.rot_sample(rot[size_t(r.fallback)], cached.st[size_t(r.fallback)], fx, pix);
			if (got == vdp2_draw::frame::rot_dot) return true;
		}
		return false;
	}
	static std::unique_ptr<rbg_probe> make(const frame_packet &p, const mame_quirks &q, int n);
};

std::unique_ptr<rbg_probe> make_rbg_probe(const frame_packet &p, const mame_quirks &q, int n) { return rbg_probe_impl::make(p, q, n); }

std::unique_ptr<rbg_probe> rbg_probe_impl::make(const frame_packet &p, const mame_quirks &q, int n)
{
	if (p.vdp2_regs.size() < 0x100) return nullptr;
	auto pr = std::make_unique<rbg_probe_impl>();
	vdp2_draw &o = pr->owner;
	o.quirks = q;
	o.quirks.roz_plane_cache = false;   // (dots read from the map as they are wanted)
	const size_t vn = std::min(p.vdp2_vram.size(), size_t(0x80000));
	std::memcpy(o.m_vram.data(), p.vdp2_vram.data(), vn);
	const size_t cn = std::min(p.vdp2_cram.size(), o.m_cram.size());
	std::memcpy(o.m_cram.data(), p.vdp2_cram.data(), cn);
	pr->f = std::make_unique<vdp2_draw::frame>(o);
	vdp2_draw::frame &f = *pr->f;
	f.regs = p.vdp2_regs.data();
	f.vram = o.m_vram.data();
	f.cram = o.m_cram.data();
	f.n = std::max(1, n);
	f.hw_mix = !q.painter_order;
	const uint16_t tvmd = f.R(0x000);
	f.lsmd = (tvmd >> 6) & 3;
	f.hres = tvmd & 7;
	static const int hw[4] = { 320, 352, 640, 704 }, vh[4] = { 224, 240, 256, 256 };
	f.width = hw[f.hres & 3];
	f.height = vh[((tvmd >> 4) & 3) & 1];
	if ((f.lsmd & 3) == 3) f.height *= 2;
	if (f.hres & 4) return nullptr;
	f.W = f.width * f.n;
	f.palette();
	// RBG0 as compose sets it up (vdp2_draw_RBG0), its parameters in drawing order
	tile_layer r0;
	const uint16_t bgon = f.R(0x020), chctb = f.R(0x02a), pncr = f.R(0x038);
	r0.name = 0x80;
	r0.enabled = bgon & 0x10;
	r0.opaque = bgon & 0x1000;
	r0.depth = (chctb >> 12) & 7;
	r0.tile_size = (chctb >> 8) & 1;
	r0.bitmap = (chctb >> 9) & 1;
	r0.pnd = pncr >> 15;
	r0.cnsm = (pncr >> 14) & 1;
	r0.splt = (pncr >> 5) & 7;
	r0.spcn = pncr & 0x1f;
	r0.caos = f.R(0x0e6) & 7;
	f.mixer_setup(r0, 4, f.R(0x0fc) & 7, f.R(0x10c) & 0x1f, pncr);
	if (!r0.enabled || r0.bitmap || r0.depth >= 3) return nullptr;
	auto &rot = pr->rot;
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
	for (auto &r : rot)
	{
		if (!r.rotated) continue;
		if (r.prx <= 0 || r.pry <= 0 || size_t(r.prx) * size_t(r.pry) > (size_t(4096) * 4096)) { r.rotated = false; continue; }
		r.unfaded = r.L;
		r.unfaded.fade = 0;
	}
	return pr;
}

bool snap_ring_edges(const frame_packet &p, const mame_quirks &q, frame_packet &out)
{
	// the strips first (most lists have none: no probe made)
	struct strip { size_t ev, cmd; bool agrees; };
	std::vector<strip> found;
	for (size_t ei = 0; ei < p.vdp1.size(); ei++)
	{
		const vdp1_event &e = p.vdp1[ei];
		if (e.kind != vdp1_event::draw || !e.vram || e.cmds3d.size() != e.cmds.size()) continue;
		const std::vector<uint8_t> &v = *e.vram;
		auto rd = [&](uint32_t a) { return uint16_t(v[a & 0x7ffff] << 8 | v[(a + 1) & 0x7ffff]); };
		for (size_t c = 0; c < e.cmds.size(); c++)
		{
			const uint32_t a = e.cmds[c].addr;
			const vdp1_cmd3d &k = e.cmds3d[c];
			if (k.valid != 1 || (rd(a) & 0xf) != 2 || rd(a + 4) != 0x10c0) continue;
			// (whether its words are its 3D rounded, as the renderer checks before drawing from the 3D: one moved further
			// than that is drawn from the moved 3D all the same, the snapped mark, so only one that agreed is)
			bool agrees = true;
			for (int j = 0; j < 4; j++)
				agrees = agrees && std::fabs(int16_t(rd(a + 0x0c + 4 * j)) - double(k.x[j])) <= 2 && std::fabs(int16_t(rd(a + 0x0e + 4 * j)) - double(k.y[j])) <= 2;
			found.push_back(strip{ ei, c, agrees });
		}
	}
	if (found.empty()) return false;
	auto pr = make_rbg_probe(p, q, 64);
	if (!pr) return false;
	// inset: how far under the floor's own edge an edge over the floor goes, in lines (the floor's smoothed edge then the
	// one seen: at 0 the strips' own edges showed through it by up to a 4K dot, Jeffry's ring 1.3; 0.25 still 0.4;
	// 0.4 none, the floor's edge as straight as with no strips, 0.04 of a 4K dot)
	const double reach = 1.5, step = 1.0 / 16, far_reach = 6, inner_reach = 2.5, inset = 0.4;
	// (a change of showing between y0 and y1, found at step: halved twice, to the probe's 1/64 of a line, its middle)
	auto refine = [&](double x, double y0, double y1) {
		const bool s0 = pr->shows(x, y0);
		for (int i = 0; i < 2; i++)
		{
			const double m = 0.5 * (y0 + y1);
			if (pr->shows(x, m) == s0) y0 = m; else y1 = m;
		}
		return 0.5 * (y0 + y1);
	};
	// the outline nearest (x, y) up or down the column: the signed distance to where the floor starts or stops
	// showing, or NaN past reach
	auto nearest = [&](double x, double y) {
		const bool s0 = pr->shows(x, y);
		for (int d = 1; d <= int(reach / step); d++)
			for (int sg = 1; sg >= -1; sg -= 2)
			{
				const double yy = y + sg * d * step;
				if (pr->shows(x, yy) != s0) return refine(x, yy - sg * step, yy) - y;
			}
		return std::nan("");
	};
	// how far down from (x, y), off the floor, the floor starts (NaN: on the floor, or none within far_reach)
	auto down = [&](double x, double y) {
		if (pr->shows(x, y)) return std::nan("");
		for (int d = 1; d <= int(far_reach / step); d++)
			if (pr->shows(x, y + d * step)) return refine(x, y + (d - 1) * step, y + d * step) - y;
		return std::nan("");
	};
	// the outline under an edge's corner that has none below it (past the floor's corner): the line through the
	// outline under points along the edge from its other corner, as far as they keep to one line (each side of the
	// ring is one straight line; past the floor's corner the outline below is its next side's), or NaN
	auto extend = [&](double xh, double yh, double xm, double ym) {
		std::vector<std::pair<double, double>> pt;
		for (int i = 0; i < 20; i++)
		{
			const double f = i / 20.0, x = xh + f * (xm - xh), y = yh + f * (ym - yh), dd = down(x, y);
			if (std::isnan(dd)) break;
			if (pt.size() >= 2)
			{
				const auto &p0 = pt.front(), &p1 = pt.back();
				if (std::fabs(p0.second + (p1.second - p0.second) * (x - p0.first) / (p1.first - p0.first) - (y + dd)) > 0.1) break;
			}
			pt.push_back({ x, y + dd });
		}
		if (pt.size() < 3) return std::nan("");
		double sx = 0, sy = 0, sxx = 0, sxy = 0;
		for (const auto &q : pt) { sx += q.first; sy += q.second; sxx += q.first * q.first; sxy += q.first * q.second; }
		const double n = double(pt.size()), den = n * sxx - sx * sx;
		if (std::fabs(den) < 1e-9) return std::nan("");
		const double b = (n * sxy - sx * sy) / den, a0 = (sy - b * sx) / n;
		return a0 + b * xm - ym;
	};
	bool moved = false;
	struct corner { size_t ev; float x, y; };
	std::vector<corner> inner_moved;   // (the inner corners of strips moved whole, as the game has them)
	for (const strip &s : found)
	{
		const vdp1_event &e = p.vdp1[s.ev];
		const vdp1_cmd3d &k = e.cmds3d[s.cmd];
		// each corner where Crisp draws its edge (a corner's pixel centre, pushed out half a dot: the corner moved by
		// the draw's offsets less half a dot, frame.h p3d_offsets; VF Remix's half a line down, a dot left)
		double ox, oy;
		p3d_offsets(e, ox, oy);
		const double lx = e.cmds[s.cmd].local_x + ox - 0.5, ly = e.cmds[s.cmd].local_y + oy - 0.5;
		// how far down each corner the floor starts (NaN: on the floor, or none in far_reach)
		double bl[4];
		bool off[4];
		for (int j = 0; j < 4; j++)
		{
			off[j] = !pr->shows(k.x[j] + lx, k.y[j] + ly);
			bl[j] = down(k.x[j] + lx, k.y[j] + ly);
		}
		// its upper edge (the far one, for a strip lying on the floor's plane beyond the camera's side of it)
		int a = 0;
		for (int j = 1; j < 4; j++)
			if (k.y[j] + k.y[(j + 1) & 3] < k.y[a] + k.y[(a + 1) & 3]) a = j;
		const int b = (a + 1) & 3, c = (a + 2) & 3, d = (a + 3) & 3;
		// (a corner with no outline below it in reach, past the floor's corner: the outline carried on from the other)
		double ma = bl[a], mb = bl[b];
		if (std::isnan(ma) && !std::isnan(mb) && off[a]) ma = extend(k.x[b] + lx, k.y[b] + ly, k.x[a] + lx, k.y[a] + ly);
		if (std::isnan(mb) && !std::isnan(ma) && off[b]) mb = extend(k.x[a] + lx, k.y[a] + ly, k.x[b] + lx, k.y[b] + ly);
		if (std::isnan(ma)) ma = mb;
		if (std::isnan(mb)) mb = ma;
		// (an edge over the floor all along goes in under the floor's own edge, inset, so that the floor's smoothed edge
		// is the one seen; one reaching past the floor's corner lies on the side's line itself, its own edge seen there)
		if (!std::isnan(bl[a]) && !std::isnan(bl[b])) { ma += inset; mb += inset; }
		auto move = [&](const double dy[4]) {
			if (!moved) { out = p; moved = true; }
			vdp1_cmd3d &o = out.vdp1[s.ev].cmds3d[s.cmd];
			for (int j = 0; j < 4; j++) o.y[j] = float(o.y[j] + dy[j]);
			o.snapped = 1;
		};
		// a strip wholly off the floor and above its edge (VF Remix's beach, the ring's far side, frame 3471: its inner
		// edge 1.6 lines above the floor's outline, its outer edge 4, a second band floating over the floor's own):
		// moved down whole, its outer (upper) edge onto the outline, over the floor's own band (each corner of the
		// inner edge moved as the outer corner next to it)
		if (s.agrees && off[0] && off[1] && off[2] && off[3] && !std::isnan(ma) && std::max(ma, mb) > 1e-3 &&
				(!std::isnan(bl[c]) || !std::isnan(bl[d])) && !(bl[c] > inner_reach) && !(bl[d] > inner_reach))
		{
			double dy[4];
			dy[a] = dy[d] = ma;
			dy[b] = dy[c] = mb;
			move(dy);
			for (int j : { c, d }) inner_moved.push_back({ s.ev, k.x[j], k.y[j] });
			continue;
		}
		// the strip next to one moved whole, joined to its inner edge by its upper one (the first of the ring's side
		// beyond the far corner): that edge onto the outline too, the moved strip's outer edge, its lower one staying
		{
			auto joined = [&](int j) {
				for (const auto &m : inner_moved)
					if (m.ev == s.ev && std::fabs(m.x - k.x[j]) < 0.01 && std::fabs(m.y - k.y[j]) < 0.01) return true;
				return false;
			};
			if (s.agrees && joined(a) && joined(b) && off[a] && off[b] && !std::isnan(ma) && std::max(ma, mb) > 1e-3 &&
					ma <= inner_reach && mb <= inner_reach && k.y[a] + ma < k.y[d] && k.y[b] + mb < k.y[c])
			{
				double dy[4] = {};
				dy[a] = ma;
				dy[b] = mb;
				move(dy);
				continue;
			}
		}
		double t[4];
		for (int j = 0; j < 4; j++) t[j] = nearest(k.x[j] + lx, k.y[j] + ly);
		// the edge (two neighbouring corners) both near the outline, the nearer of them
		int best = -1;
		double bm = 1e9;
		for (int j = 0; j < 4; j++)
		{
			const int j2 = (j + 1) & 3;
			if (std::isnan(t[j]) || std::isnan(t[j2])) continue;
			const double m = std::max(std::fabs(t[j]), std::fabs(t[j2]));
			if (m < bm) { bm = m; best = j; }
		}
		if (!s.agrees || best < 0 || bm < 1e-3) continue;
		double dy[4] = {};   // (its other edge stays: it lies along the floor's own band, as the game has it)
		for (int j : { best, (best + 1) & 3 })
		{
			const double x = k.x[j] + lx, y = k.y[j] + ly + t[j];
			dy[j] = t[j] + (pr->shows(x, y + 1.0 / 32) ? inset : -inset);   // (inset into the floor, on the side it shows)
		}
		move(dy);
	}
	return moved;
}

} // namespace stv

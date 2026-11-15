// See vdp1_draw.h. Each part names the MAME 0.289 behaviour it reproduces.
#include "vdp1_draw.h"
#include "workers.h"
#include <algorithm>
#include <cstdlib>
#include <utility>

namespace stv {

namespace {

const int vram_size = 0x80000;

inline uint16_t be16(const uint8_t *m, uint32_t a) { return uint16_t(m[a & (vram_size - 1)] << 8 | m[(a + 1) & (vram_size - 1)]); }
inline int32_t fix(int32_t v) { return int32_t(uint32_t(v) << 16); }   // to 16.16, wrapping as MAME's shifts do

struct command
{
	uint16_t ctrl, link, pmod, colr, srca, size, xa, ya, xb, yb, xc, yc, xd, yd, grda;
};

struct vertex { int32_t x, y, u, v; };

// one side of a quad being walked down a line at a time: position and texel in 16.16, and their steps per line
struct edge { int32_t x, u, v, dx, du, dv; };
// the same for the Gouraud walk: position and the three 5-bit colours in 16.16
struct shade_edge { int32_t x, r, g, b, dx, dr, dg, db; };

} // namespace

// One band of framebuffer lines being drawn: every command of a list is walked in full, but only the lines the band
// owns are written, so bands can run on separate threads and still give MAME's result.
struct vdp1_draw::raster
{
	struct rect { int min_x, max_x, min_y, max_y; };

	vdp1_draw &o;
	const uint8_t *vram = nullptr;
	uint16_t *fb = nullptr;
	int n = 1, wide = 0;                   // scale, and the widening of spans and last lines (n - 1)
	int stride = 0, lines = 0;             // the fine framebuffer's line length and line count
	int xoff = 0, cap = 0;                 // widescreen: x 0 is stored this far in (cap native pixels, xoff fine)
	int wide_l = 0, wide_r = 0, edge_x = 0;   // widescreen: how far clips at x 0 / at the 4:3 right edge widen
	int band0 = 0, band1 = 0;              // memory lines this band writes (MAME's walk)
	const uint8_t *row_mine = nullptr;     // the hardware path: rows this band writes (runs of rows sized by work,
	                                       // since primitives crowd the middle of the screen)
	int xlim = 0, ylim = 0;                // MAME plots nothing at x >= 1024 or y >= 512 (times the scale)

	// the command being drawn
	command c{};
	rect clip{};
	int local_x = 0, local_y = 0;
	bool ispoly = false, plain_poly = false;
	int end_codes = 0, line_ended = -1;   // only with end_code_skips_texel off: end codes met on this span
	bool user_outside = false;             // clip-outside mode (user_clip_replaces_system off)
	rect user_fine{};
	bool hss_span = false;                 // high-speed shrink on this span (high_speed_shrink_ignored off)
	const uint16_t *shade_override = nullptr;   // a polyline side's own Gouraud colours (gouraud_mame_table off)

	raster(vdp1_draw &owner) : o(owner) {}

	// MAME's line table points every line past the framebuffer's height at line 0
	int mem_line(int y) const { return y < lines ? y : y % n; }
	bool mine(int y) const { if (y < 0) return false; const int m = mem_line(y); return m >= band0 && m < band1; }
	uint16_t &px(int x, int y) { return fb[size_t(mem_line(y)) * size_t(stride) + size_t(x + xoff)]; }
	int nat(int x) const { return (x + xoff) / n - cap; }   // the native x of fine x (also left of 0)
	// widescreen: a clip edge at x 0 or at the 4:3 picture's right edge moves out by the margins (native units)
	void widen(rect &r) const
	{
		if (!wide_l && !wide_r) return;
		if (r.min_x <= 0) r.min_x = -wide_l;
		if (r.max_x >= edge_x) r.max_x += wide_r;
	}
	uint8_t byte(int32_t a) const { a &= 0xfffff; return a < vram_size ? vram[a] : 0; }   // MAME's 1 MB decode copy

	void command_at(uint32_t addr)
	{
		const uint8_t *m = vram;
		c.ctrl = be16(m, addr + 0x00); c.link = be16(m, addr + 0x02); c.pmod = be16(m, addr + 0x04); c.colr = be16(m, addr + 0x06);
		c.srca = be16(m, addr + 0x08); c.size = be16(m, addr + 0x0a);
		c.xa = be16(m, addr + 0x0c); c.ya = be16(m, addr + 0x0e); c.xb = be16(m, addr + 0x10); c.yb = be16(m, addr + 0x12);
		c.xc = be16(m, addr + 0x14); c.yc = be16(m, addr + 0x16); c.xd = be16(m, addr + 0x18); c.yd = be16(m, addr + 0x1a);
		c.grda = be16(m, addr + 0x1c);
	}
	int x2s(int v) const { return int32_t(int16_t(v)) + local_x; }
	int y2s(int v) const { return int32_t(int16_t(v)) + local_y; }

	// ---------------------------------------------------------------- one pixel (drawpixel_generic and _poly)

	uint32_t gouraud(int x, int y, uint32_t pix)
	{
		shade_line &s = o.m_shade[size_t(y)];
		auto shade = [](int32_t colour, int32_t corr) { colour += ((corr >> 16) & 0x1f) - 16; return std::clamp(colour, 0, 0x1f); };
		if (!o.quirks.gouraud_mame_table)
		{
			// every pixel of the span takes the colour at its own position, drawn or not
			const int32_t k = x - (s.x[0] >> 16);
			const int32_t b = shade(int32_t((pix >> 10) & 0x1f), s.b[0] + k * s.db);
			const int32_t g = shade(int32_t((pix >> 5) & 0x1f), s.g[0] + k * s.dg);
			const int32_t r = shade(int32_t(pix & 0x1f), s.r[0] + k * s.dr);
			return (pix & 0x8000) | uint32_t(b << 10 | g << 5 | r);
		}
		const int32_t b = shade(int32_t((pix >> 10) & 0x1f), s.b[0]);
		const int32_t g = shade(int32_t((pix >> 5) & 0x1f), s.g[0]);
		const int32_t r = shade(int32_t(pix & 0x1f), s.r[0]);
		s.b[0] += s.db; s.g[0] += s.dg; s.r[0] += s.dr;
		s.x[0] += 1 << 16;
		return (pix & 0x8000) | uint32_t(b << 10 | g << 5 | r);
	}

	void plot(int x, int y, int32_t texel, uint32_t pattern)
	{
		// polygons, polylines and lines in replace mode with the end code disabled write the colour as it is
		if (plain_poly)
		{
			if (x >= xlim || y >= ylim) return;
			px(x, y) = c.colr;
			return;
		}
		if ((c.pmod & 0x100) && !((nat(x) ^ (y / n)) & 1)) return;   // mesh, by native pixel
		if (x >= xlim || y >= ylim) return;
		if (user_outside && x >= user_fine.min_x && x <= user_fine.max_x && y >= user_fine.min_y && y <= user_fine.max_y) return;
		uint32_t raw, pix;
		if (ispoly) raw = pix = c.colr;
		else
		{
			int32_t endcode;
			switch (c.pmod & 0x38)
			{
			case 0x00: // 16 colours, colour bank
				raw = byte(int32_t(pattern) + texel / 2);
				raw = (texel & 1) ? (raw & 0x0f) : (raw >> 4);
				pix = raw + (c.colr & 0xfff0);
				endcode = 0xf;
				break;
			case 0x08: // 16 colours, lookup table
				raw = byte(int32_t(pattern) + texel / 2);
				raw = (texel & 1) ? (raw & 0x0f) : (raw >> 4);
				pix = be16(vram, uint32_t(c.colr) * 8 + raw * 2);
				endcode = 0xf;
				break;
			case 0x10:   // 64 colours (colour_bank_adds_texel off: the texel's low 6 bits ORed into the bank)
				raw = byte(int32_t(pattern) + texel);
				pix = o.quirks.colour_bank_adds_texel ? raw + (c.colr & 0xffc0) : (raw & 0x3f) | (c.colr & 0xffc0);
				endcode = 0xff;
				break;
			case 0x18:   // 128 colours
				raw = byte(int32_t(pattern) + texel);
				pix = o.quirks.colour_bank_adds_texel ? raw + (c.colr & 0xff80) : (raw & 0x7f) | (c.colr & 0xff80);
				endcode = 0xff;
				break;
			case 0x20: raw = byte(int32_t(pattern) + texel); pix = raw + (c.colr & 0xff00); endcode = 0xff; break;   // 256 colours
			case 0x28: // RGB
				raw = uint32_t(byte(int32_t(pattern) + texel * 2 + 1)) | uint32_t(byte(int32_t(pattern) + texel * 2)) << 8;
				pix = raw;
				endcode = 0x7fff;
				break;
			case 0x38: raw = pix = uint32_t(vram[1]) | uint32_t(vram[0]) << 8; endcode = -1; break;   // MAME reads address 0
			default:   // mode 6: MAME draws random numbers; reported, nothing drawn
				return;
			}
			if (!(c.pmod & 0x80) && int32_t(raw) == endcode)
			{
				if (o.quirks.end_code_skips_texel) return;
				if (++end_codes >= 2 && !hss_span) line_ended = y;
				return;
			}
			if (line_ended == y) return;
		}
		if (o.quirks.msb_on_writes_colour || (bpp8 && !o.quirks.vdp1_8bpp_as_16bpp)) pix |= c.pmod & 0x8000;
		if (raw == 0 && !(c.pmod & 0x40) && (!ispoly || o.quirks.poly_colour0_transparent)) return;   // transparent (SPD clear)
		if (bpp8 && !o.quirks.vdp1_8bpp_as_16bpp)
		{
			// 8-bit framebuffer: a byte, no colour calculation; MSB on sets bit 7 of the even pixel of a pair
			uint16_t &d = px(x, y);
			if (c.pmod & 0x8000) { if (!(nat(x) & 1)) d = uint16_t(d | 0x80); }
			else d = uint16_t(pix & 0xff);
			return;
		}
		if ((c.pmod & 0x8000) && !o.quirks.msb_on_writes_colour) { px(x, y) |= 0x8000; return; }   // only the MSB
		if (c.pmod & 4) pix = gouraud(x, y, pix);
		uint16_t &d = px(x, y);
		switch (c.pmod & 3)
		{
		case 0: d = uint16_t(pix); break;                                                          // replace
		case 1: if (d & 0x8000) d = uint16_t(((d & ~0x8421) >> 1) | 0x8000); break;               // shadow
		case 2: d = uint16_t(((pix & ~0x8421u) >> 1) | 0x8000); break;                            // half luminance
		case 3:                                                                                    // half transparent
			if (d & 0x8000)
			{
				const uint32_t s = pix, t = d;
				const uint32_t m = (((s & 0x001f) * 0x80 + (t & 0x001f) * 0x80) >> 8) |
						((((s & 0x03e0) * 0x80 + (t & 0x03e0) * 0x80) >> 8) & 0x03e0) |
						((((s & 0x7c00) * 0x80 + (t & 0x7c00) * 0x80) >> 8) & 0x7c00);
				d = uint16_t(m | 0x8000);
			}
			else d = uint16_t(pix);
			break;
		}
	}

	// ---------------------------------------------------------------- spans and the quad walk (vdp1_fill_*)

	// one line of a quad from x1 to x2 (16.16), texels u/v interpolated between the ends; widened by `wide`
	void span(int y, int32_t x1, int32_t x2, int32_t u1, int32_t u2, int32_t v1, int32_t v2, uint32_t pattern, int xsize)
	{
		int xx1 = x1 >> 16;
		const int xx2 = x2 >> 16;
		int32_t u = u1, v = v1, du = 0, dv = 0;
		if (xx1 != xx2)
		{
			const int d = xx2 - xx1;
			du = (u2 - u1) / d;
			dv = (v2 - v1) / d;
		}
		if (!(xx1 <= clip.max_x || xx2 >= clip.min_x)) return;
		if (xx1 < clip.min_x)
		{
			const int d = clip.min_x - xx1;
			u += du * d;
			v += dv * d;
			xx1 = clip.min_x;
		}
		const int end = std::min(xx2 + wide, clip.max_x);
		if (!o.quirks.end_code_skips_texel) { end_codes = 0; line_ended = -1; }
		// high-speed shrink (flag off): a span shorter than its texels reads only even (or, with EOS, odd) ones
		hss_span = !o.quirks.high_speed_shrink_ignored && !ispoly && (c.pmod & 0x1000) && (xx2 - xx1 + 1) < n * (std::abs(u2 - u1) >> 16);
		if (hss_span)
		{
			for (; xx1 <= end; xx1++, u += du, v += dv) plot(xx1, y, (v >> 16) * xsize + (((u >> 16) & ~1) | (eos ? 1 : 0)), pattern);
			return;
		}
		if (!wide)
		{
			for (; xx1 <= end; xx1++, u += du, v += dv) plot(xx1, y, (v >> 16) * xsize + (u >> 16), pattern);
			return;
		}
		const int32_t ulo = std::min(u1, u2), uhi = std::max(u1, u2), vlo = std::min(v1, v2), vhi = std::max(v1, v2);
		for (; xx1 <= end; xx1++, u += du, v += dv)
		{
			const int32_t uu = xx1 > xx2 ? std::clamp(u, ulo, uhi) : u, vv = xx1 > xx2 ? std::clamp(v, vlo, vhi) : v;
			plot(xx1, y, (vv >> 16) * xsize + (uu >> 16), pattern);
		}
	}

	// a quad's last line (and a flat quad's only one), plus the widening lines below it
	void last_line(int y, int32_t x1, int32_t x2, int32_t u1, int32_t u2, int32_t v1, int32_t v2, uint32_t pattern, int xsize)
	{
		for (int yy = y; yy <= y + wide; yy++)
			if (yy <= clip.max_y && yy >= clip.min_y && mine(yy)) span(yy, x1, x2, u1, u2, v1, v2, pattern, xsize);
	}

	static void step(edge &e, int32_t lines) { e.x += lines * e.dx; e.u += lines * e.du; e.v += lines * e.dv; }

	// the lines y1 .. y2-1 between two edges
	void slope(edge &e1, edge &e2, int32_t y1, int32_t y2, uint32_t pattern, int xsize)
	{
		if (y1 > clip.max_y) return;
		if (y2 <= clip.min_y) { step(e1, y2 - y1); step(e2, y2 - y1); return; }
		if (y2 > clip.max_y) y2 = clip.max_y + 1;
		if (y1 < clip.min_y) { step(e1, clip.min_y - y1); step(e2, clip.min_y - y1); y1 = clip.min_y; }
		edge *l = &e1, *r = &e2;
		if (e1.x > e2.x || (e1.x == e2.x && e1.dx > e2.dx)) std::swap(l, r);
		for (; y1 < y2; y1++)
		{
			if (y1 >= clip.min_y && mine(y1)) span(y1, l->x, r->x, l->u, r->u, l->v, r->v, pattern, xsize);
			step(*l, 1);
			step(*r, 1);
		}
	}

	void quad(const vertex q[4], uint32_t pattern, int xsize)
	{
		vertex p[8];
		for (int i = 0; i < 4; i++) p[i] = p[i + 4] = vertex{ fix(q[i].x), q[i].y, fix(q[i].u), fix(q[i].v) };
		int top = 0, bottom = 0;
		for (int i = 1; i < 4; i++)
		{
			if (p[i].y < p[top].y) top = i;
			if (p[i].y > p[bottom].y) bottom = i;
		}
		int32_t cury = p[top].y, limy = p[bottom].y;
		if (cury == limy)
		{
			int32_t x1 = p[0].x, x2 = p[0].x, u1 = p[0].u, u2 = p[0].u, v1 = p[0].v, v2 = p[0].v;
			for (int i = 1; i < 4; i++)
			{
				if (p[i].x < x1) { x1 = p[i].x; u1 = p[i].u; v1 = p[i].v; }
				if (p[i].x > x2) { x2 = p[i].x; u2 = p[i].u; v2 = p[i].v; }
			}
			last_line(cury, x1, x2, u1, u2, v1, v2, pattern, xsize);
			return;
		}
		if (cury > clip.max_y) return;
		if (limy < clip.min_y || (limy == clip.min_y && o.quirks.quad_bottom_on_clip_top_dropped)) return;
		if (limy > clip.max_y) limy = clip.max_y;

		// edge 1 walks the vertex list backwards from the top, edge 2 forwards
		int a = top + 4, b = top;
		edge e1{}, e2{};
		auto start1 = [&] {
			e1.x = p[a].x; e1.u = p[a].u; e1.v = p[a].v;
			const int32_t d = cury - p[a - 1].y;
			e1.dx = (e1.x - p[a - 1].x) / d; e1.du = (e1.u - p[a - 1].u) / d; e1.dv = (e1.v - p[a - 1].v) / d;
		};
		auto start2 = [&] {
			e2.x = p[b].x; e2.u = p[b].u; e2.v = p[b].v;
			const int32_t d = cury - p[b + 1].y;
			e2.dx = (e2.x - p[b + 1].x) / d; e2.du = (e2.u - p[b + 1].u) / d; e2.dv = (e2.v - p[b + 1].v) / d;
		};
		while (p[a - 1].y == cury) a--;
		while (p[b + 1].y == cury) b++;
		start1();
		start2();
		for (;;)
		{
			const int32_t ya = p[a - 1].y, yb = p[b + 1].y;
			if (ya == yb)
			{
				slope(e1, e2, cury, ya, pattern, xsize);
				cury = ya;
				if (cury >= limy) break;
				a--; b++;
				while (a > 1 && p[a - 1].y == cury) a--;
				while (b < 6 && p[b + 1].y == cury) b++;
				start1();
				start2();
			}
			else if (ya < yb)
			{
				slope(e1, e2, cury, ya, pattern, xsize);
				cury = ya;
				if (cury >= limy) break;
				a--;
				while (a > 1 && p[a - 1].y == cury) a--;
				start1();
			}
			else
			{
				slope(e1, e2, cury, yb, pattern, xsize);
				cury = yb;
				if (cury >= limy) break;
				b++;
				while (b < 6 && p[b + 1].y == cury) b++;
				start2();
			}
		}
		if (cury == limy) last_line(cury, e1.x, e2.x, e1.u, e2.u, e1.v, e2.v, pattern, xsize);
	}

	// ---------------------------------------------------------------- the Gouraud table (vdp1_setup_shading*)

	void shade_set(int32_t y, int32_t x1, int32_t x2, int32_t r1, int32_t g1, int32_t b1, int32_t r2, int32_t g2, int32_t b2)
	{
		int xx1 = x1 >> 16, xx2 = x2 >> 16;
		if (xx1 > xx2) { std::swap(xx1, xx2); std::swap(r1, r2); std::swap(g1, g2); std::swap(b1, b2); }
		if (y < 0 || y >= int32_t(o.m_shade.size()) || !mine(y)) return;
		shade_line &s = o.m_shade[size_t(y)];
		const int32_t dx = xx2 - xx1;
		auto per = [dx](int32_t c1, int32_t c2) { if (dx == 0) return 0; const int32_t d = std::abs(c2 - c1) / dx; return c2 < c1 ? -d : d; };
		s.db = per(b1, b2); s.dg = per(g1, g2); s.dr = per(r1, r2);
		s.x[0] = x1; s.x[1] = x2;   // the unsorted ends, as MAME keeps them
		s.b[0] = b1; s.g[0] = g1; s.r[0] = r1;
		s.b[1] = b2; s.g[1] = g2; s.r[1] = r2;
	}

	static void step(shade_edge &e) { e.x += e.dx; e.r += e.dr; e.g += e.dg; e.b += e.db; }

	void shade_slope(shade_edge &e1, shade_edge &e2, int32_t y1, int32_t y2)
	{
		shade_edge *l = &e1, *r = &e2;
		if (e1.x > e2.x || (e1.x == e2.x && e1.dx > e2.dx)) std::swap(l, r);
		for (; y1 < y2; y1++)
		{
			shade_set(y1, l->x, r->x, l->r, l->g, l->b, r->r, r->g, r->b);
			step(*l);
			step(*r);
		}
	}

	void shading(const vertex q[4])
	{
		if (!(c.pmod & 4)) return;
		const uint32_t ga = uint32_t(c.grda) * 8;
		uint16_t gd[4];
		for (int i = 0; i < 4; i++) gd[i] = shade_override ? shade_override[i] : be16(vram, ga + uint32_t(i) * 2);
		struct sp { int32_t x, y, r, g, b; } p[8];
		for (int i = 0; i < 4; i++)
			p[i] = p[i + 4] = sp{ fix(q[i].x), q[i].y, fix(gd[i] & 0x1f), fix((gd[i] >> 5) & 0x1f), fix((gd[i] >> 10) & 0x1f) };
		int top = 0, bottom = 0;
		for (int i = 1; i < 4; i++)
		{
			if (p[i].y < p[top].y) top = i;
			if (p[i].y > p[bottom].y) bottom = i;
		}
		int32_t cury = p[top].y;
		const int32_t limy = p[bottom].y;
		int32_t sy = cury, ey = limy;
		auto last = [&](int32_t y, int32_t x1, int32_t x2, const int32_t *c1, const int32_t *c2) {
			for (int k = 0; k <= wide; k++) shade_set(y + k, x1, x2, c1[0], c1[1], c1[2], c2[0], c2[1], c2[2]);
		};
		if (cury == limy)
		{
			int32_t x1 = p[0].x, x2 = p[0].x;
			int s1 = 0, s2 = 0;
			for (int i = 1; i < 4; i++)
			{
				if (p[i].x < x1) { x1 = p[i].x; s1 = i; }
				if (p[i].x > x2) { x2 = p[i].x; s2 = i; }
			}
			const int32_t c1[3] = { p[s1].r, p[s1].g, p[s1].b }, c2[3] = { p[s2].r, p[s2].g, p[s2].b };
			last(cury, x1, x2, c1, c2);
		}
		else
		{
			int a = top + 4, b = top;
			shade_edge e1{}, e2{};
			auto start1 = [&] {
				e1.x = p[a].x; e1.r = p[a].r; e1.g = p[a].g; e1.b = p[a].b;
				const int32_t d = cury - p[a - 1].y;
				e1.dx = (e1.x - p[a - 1].x) / d; e1.dr = (e1.r - p[a - 1].r) / d; e1.dg = (e1.g - p[a - 1].g) / d; e1.db = (e1.b - p[a - 1].b) / d;
			};
			auto start2 = [&] {
				e2.x = p[b].x; e2.r = p[b].r; e2.g = p[b].g; e2.b = p[b].b;
				const int32_t d = cury - p[b + 1].y;
				e2.dx = (e2.x - p[b + 1].x) / d; e2.dr = (e2.r - p[b + 1].r) / d; e2.dg = (e2.g - p[b + 1].g) / d; e2.db = (e2.b - p[b + 1].b) / d;
			};
			while (p[a - 1].y == cury) a--;
			while (p[b + 1].y == cury) b++;
			start1();
			start2();
			for (;;)
			{
				const int32_t ya = p[a - 1].y, yb = p[b + 1].y;
				if (ya == yb)
				{
					shade_slope(e1, e2, cury, ya);
					cury = ya;
					if (cury >= limy) break;
					a--; b++;
					while (a > 1 && p[a - 1].y == cury) a--;
					while (b < 6 && p[b + 1].y == cury) b++;
					start1();
					start2();
				}
				else if (ya < yb)
				{
					shade_slope(e1, e2, cury, ya);
					cury = ya;
					if (cury >= limy) break;
					a--;
					while (a > 1 && p[a - 1].y == cury) a--;
					start1();
				}
				else
				{
					shade_slope(e1, e2, cury, yb);
					cury = yb;
					if (cury >= limy) break;
					b++;
					while (b < 6 && p[b + 1].y == cury) b++;
					start2();
				}
			}
			if (cury == limy)
			{
				const int32_t c1[3] = { e1.r, e1.g, e1.b }, c2[3] = { e2.r, e2.g, e2.b };
				last(cury, e1.x, e2.x, c1, c2);
			}
		}
		// start each line's shading at the clip's left edge
		ey += wide;
		const int32_t table = int32_t(o.m_shade.size());
		if (sy < 0) sy = 0;
		if (sy >= table) return;
		if (ey < 0) return;
		if (ey >= table) ey = table - 1;
		for (int32_t y = sy; y <= ey; y++)
		{
			if (!mine(y)) continue;
			shade_line &s = o.m_shade[size_t(y)];
			while ((s.x[0] >> 16) < clip.min_x)
			{
				s.x[0] += 1 << 16;
				s.b[0] += s.db; s.g[0] += s.dg; s.r[0] += s.dr;
			}
		}
	}

	// ================================================================ the hardware's drawing (quad_edge_walk off)
	//
	// After Sega's VDP1 manual and Mednafen's VDP1 (vdp1.c SetupDrawLine / EdgeStepper_Setup / TexFetch,
	// vdp1_common.h DrawLine / PlotPixel / Gourauder / VileTex, vdp1_sprite.c, vdp1_poly.c, vdp1_line.c; GPL, read as
	// documentation only). Every sprite and polygon is a quad drawn as dmax+1 lines, from points stepped along edge
	// A-D to points stepped along edge B-C; each line is Bresenham with an extra pixel on each diagonal step (no holes
	// between lines), its texels and Gouraud colour stepped along it; texture rows are stepped across the lines. Lines
	// and polylines are the same lines without the extra pixels. Not modelled: coordinates past 11 bits wrapping on
	// the framebuffer, the 8-bit rotation framebuffer, the erase running out of time, the double-interlace field
	// selection (both fields are drawn), and drawing time.
	//
	// At scale N the same machinery runs on the fine grid: a quad's vertices go to the outer corners of their native
	// pixels (N*v, or N*v+N-1 on the far side of the quad's centre), lines become N times longer and N times as many,
	// and texels and texture rows follow the native-length mapping (texel k of a native line of L pixels, sampled at
	// each fine pixel's position), so the picture is the native one drawn finer. Line commands draw an N x N brush.

	struct hw_vertex { int32_t x = 0, y = 0; uint16_t g = 0; int32_t t = 0; };

	// Gouraud colour (three 5-bit channels packed as in a pixel) stepped over `length` steps, Bresenham per channel
	struct gourauder
	{
		uint32_t g = 0, intinc = 0;
		int32_t ginc[3] = {}, error[3] = {}, error_inc[3] = {}, error_adj[3] = {};
		void setup(int length, uint16_t gs, uint16_t ge)
		{
			g = gs & 0x7fff;
			intinc = 0;
			for (int c = 0; c < 3; c++)
			{
				const int dg = ((ge >> (c * 5)) & 0x1f) - ((gs >> (c * 5)) & 0x1f), ad = std::abs(dg);
				ginc[c] = int32_t(uint32_t(dg >= 0 ? 1 : -1) << (c * 5));
				if (length <= ad)
				{
					error_inc[c] = (ad + 1) * 2;
					error_adj[c] = length * 2;
					error[c] = ad + 1 - (length * 2 + (dg < 0 ? 1 : 0));
					while (error[c] >= 0) { g += uint32_t(ginc[c]); error[c] -= error_adj[c]; }
					while (error_inc[c] >= error_adj[c]) { intinc += uint32_t(ginc[c]); error_inc[c] -= error_adj[c]; }
				}
				else
				{
					error_inc[c] = ad * 2;
					error_adj[c] = (length - 1) * 2;
					error[c] = length - (length * 2 - (dg < 0 ? 1 : 0));
					if (error[c] >= 0) { g += uint32_t(ginc[c]); error[c] -= error_adj[c]; }
					if (error_inc[c] >= error_adj[c]) { intinc += uint32_t(ginc[c]); error_inc[c] -= error_adj[c]; }
				}
				error[c] = ~error[c];
			}
		}
		void step()
		{
			uint32_t d = 0;
			for (int c = 0; c < 3; c++)
			{
				error[c] -= error_inc[c];
				if (error[c] < 0) { d += uint32_t(ginc[c]); error[c] += error_adj[c]; }
			}
			g += intinc + d;
		}
		// the colour plus the shading, each channel clamped (shading 16 = unchanged)
		uint16_t apply(uint16_t pix) const
		{
			uint16_t r = pix & 0x8000;
			for (int c = 0; c < 3; c++)
			{
				const int v = int((pix >> (c * 5)) & 0x1f) + int((g >> (c * 5)) & 0x1f) - 16;
				r = uint16_t(r | std::clamp(v, 0, 31) << (c * 5));
			}
			return r;
		}
	};

	// texel (or texture row) stepping over `length` pixels from ts to te: Bresenham, one texel at a time
	struct tex_stepper
	{
		int32_t t = 0, tinc = 0, error = 0, error_inc = 0, error_adj = 0;
		void setup(int length, int32_t ts, int32_t te, int32_t sf, int32_t fudge)
		{
			const int32_t dt = te - ts, ad = std::abs(dt);
			t = (ts * sf) | fudge;
			tinc = dt >= 0 ? sf : -sf;
			if (length <= ad) { error_inc = (ad + 1) * 2; error_adj = length * 2; error = ad + 1 - (length * 2 + (dt < 0 ? 1 : 0)); }
			else { error_inc = ad * 2; error_adj = (length - 1) * 2; error = length - (length * 2 - (dt < 0 ? 1 : 0)); }
		}
		bool pending() const { return error >= 0; }
		int32_t inc() { t += tinc; error -= error_adj; return t; }
		void add() { error += error_inc; }
		int32_t prestep() { while (pending()) inc(); add(); return t; }
	};

	// the texel index (0..|dt| from the start, in steps) of fine pixel i of a line of len_f fine pixels, as the native
	// line of len_f / N pixels maps it: shrinking (no more pixels than steps) samples texel floor((i+.5)(|dt|+1)/len),
	// enlarging spreads the steps with the first and last half as wide (Bresenham's rounding)
	struct tex_map
	{
		int64_t len_f = 1, ad = 0, n = 1;
		bool shrink = false;
		void setup(int len, int32_t dt, int scale) { len_f = len; ad = std::abs(dt); n = scale; shrink = len_f <= n * ad; }
		int32_t at(int i) const
		{
			if (ad == 0) return 0;
			int64_t k;
			if (shrink) k = ((2 * i + 1) * (ad + 1)) / (2 * len_f);
			else
			{
				const int64_t a = (2 * i + 1 - n) * ad, b = 2 * (len_f - n);
				if (a <= 0 || b <= 0) return 0;
				k = (2 * a + b - 1) / (2 * b);
			}
			return int32_t(std::min<int64_t>(k, ad));
		}
		// the same for i = 0, 1, 2 ... without a division per pixel
		int64_t num = 0, den = 1, q = 0, r = 0, dq = 0, dr = 0, a = 0, da = 0;
		void begin()
		{
			if (shrink) { num = ad + 1; den = 2 * len_f; const int64_t step = 2 * (ad + 1); dq = step / den; dr = step % den; }
			else { a = (1 - n) * ad; da = 2 * ad; const int64_t b = 2 * (len_f - n); den = std::max<int64_t>(2 * b, 1); num = 2 * a + b - 1; const int64_t step = 4 * ad; dq = step / den; dr = step % den; }
			q = num >= 0 ? num / den : -((-num + den - 1) / den);
			r = num - q * den;
		}
		int32_t next()
		{
			int64_t k = q;
			if (ad == 0 || (!shrink && (a <= 0 || len_f <= n))) k = 0;
			q += dq; r += dr;
			if (r >= den) { r -= den; q++; }
			a += da;
			return int32_t(std::min<int64_t>(k, ad));
		}
	};

	// edge stepping: a vertex walked from p0 to p1 in dmax+1 steps (one per line of the quad)
	struct edge_stepper
	{
		int32_t d_error = 0, d_error_inc = 0, d_error_adj = 0, d_error_cmp = 0;
		int32_t x = 0, x_inc = 0, x_error = 0, x_error_inc = 0, x_error_adj = 0, x_error_cmp = 0;
		int32_t y = 0, y_inc = 0, y_error = 0, y_error_inc = 0, y_error_adj = 0, y_error_cmp = 0;
		gourauder g;
		bool shade = false;
		void setup(bool gouraud, const hw_vertex &p0, const hw_vertex &p1, int32_t dmax)
		{
			const int32_t dx = p1.x - p0.x, dy = p1.y - p0.y, adx = std::abs(dx), ady = std::abs(dy), m = std::max(adx, ady);
			x = p0.x; x_inc = dx >= 0 ? 1 : -1;
			x_error_inc = 2 * adx; x_error_adj = -2 * m; x_error = -m - 1; x_error_cmp = dy < 0 ? -1 : 0;
			y = p0.y; y_inc = dy >= 0 ? 1 : -1;
			y_error_inc = 2 * ady; y_error_adj = -2 * m; y_error = -m - 1; y_error_cmp = dx < 0 ? -1 : 0;
			d_error = -dmax - 1; d_error_inc = 2 * m; d_error_adj = -2 * dmax;
			d_error_cmp = ((ady > adx ? dy : dx) < 0) ? -1 : 0;
			shade = gouraud;
			if (gouraud) g.setup(m + 1, p0.g, p1.g);
		}
		void step()
		{
			d_error += d_error_inc;
			if (d_error >= d_error_cmp)
			{
				d_error += d_error_adj;
				x_error += x_error_inc;
				if (x_error >= x_error_cmp) { x += x_inc; x_error += x_error_adj; }
				y_error += y_error_inc;
				if (y_error >= y_error_cmp) { y += y_inc; y_error += y_error_adj; }
				if (shade) g.step();
			}
		}
		hw_vertex vertex() const { hw_vertex v; v.x = x; v.y = y; v.g = uint16_t(g.g); return v; }
	};

	// the command being drawn, as the hardware path sees it
	struct hw_state
	{
		uint16_t mode = 0, colour = 0;
		int cm = 0;                       // colour mode (PMOD bits 3-5)
		bool ecd = false, spd = false, mesh = false, msb_on = false, gouraud = false, half_fg = false, half_bg = false;
		bool user_en = false, user_outside = false, hss = false, pcd = false;
		int32_t tex_base = 0;             // VRAM words
		int32_t cb_or = 0;
		uint16_t clut[16] = {};
		int ec_count = 0;
		rect sys{}, user{};               // fine clip rectangles (inclusive); sys from 0,0
		int32_t sys13x = 0, sys13y = 0, u13x0 = 0, u13y0 = 0, u13x1 = 0, u13y1 = 0;   // pre-clip, native 13-bit
	};
	hw_state h;
	bool bpp8 = false, eos = false;

	uint16_t vram_word(int32_t w) const { return be16(vram, uint32_t(w & 0x3ffff) * 2); }

	// one texel (TexFetch): its colour, bit 31 set where transparent; an end code returns -1 and counts down
	int32_t fetch(int32_t x)
	{
		const int32_t base = h.tex_base;
		uint32_t rtd;
		switch (h.cm)
		{
		case 0: case 1:
			rtd = (vram_word(base + (x >> 2)) >> (((x & 3) ^ 3) << 2)) & 0xf;
			if (!h.ecd && rtd == 0xf) { h.ec_count--; return -1; }
			return int32_t(((h.cm == 0) ? (rtd | uint32_t(h.cb_or)) : h.clut[rtd]) | ((!h.spd && rtd == 0) ? 0x80000000u : 0));
		case 2: case 3: case 4:
		{
			rtd = (vram_word(base + (x >> 1)) >> (((x & 1) ^ 1) << 3)) & 0xff;
			if (!h.ecd && rtd == 0xff) { h.ec_count--; return -1; }
			const uint32_t mask = h.cm == 2 ? 0x3f : h.cm == 3 ? 0x7f : 0xff;
			return int32_t(((rtd & mask) | uint32_t(h.cb_or)) | ((!h.spd && rtd == 0) ? 0x80000000u : 0));
		}
		default:
			rtd = h.cm >= 6 ? vram_word(0) : vram_word(base + x);
			if (!h.ecd && (rtd & 0xc000) == 0x4000) { h.ec_count--; return -1; }
			return int32_t(rtd | ((!h.spd && rtd < 0x4000) ? 0x80000000u : 0));
		}
	}

	// row of fine line y in the framebuffer (the hardware wraps rows; here modulo the framebuffer's height)
	int hw_row(int y) const { const int r = y % lines; return r < 0 ? r + lines : r; }

	// PlotPixel: one pixel into the framebuffer (clipping done by the caller)
	void hw_plot(int x, int y, uint16_t pix, const gourauder *g)
	{
		if (h.mesh && ((nat(x) ^ y / n) & 1)) return;
		const int row = unsigned(y) < unsigned(lines) ? y : hw_row(y);
		if (!row_mine[row]) return;
		int col = x + xoff;
		if (unsigned(col) >= unsigned(stride)) { col %= stride; if (col < 0) col += stride; }
		uint16_t &d = fb[size_t(row) * size_t(stride) + size_t(col)];
		if (bpp8)
		{
			// a byte per pixel, no colour calculation; MSB on sets bit 7 of the even pixel of the pair
			if (h.msb_on) { if (!(nat(x) & 1)) d = uint16_t(d | 0x80); }
			else d = uint16_t(pix & 0xff);
			return;
		}
		if (h.msb_on) { d = uint16_t(d | 0x8000); return; }
		if (h.half_bg)
		{
			const uint16_t bg = d;
			if (bg & 0x8000)
			{
				if (h.half_fg) { if (h.gouraud) pix = g->apply(pix); pix = uint16_t(((uint32_t(pix) + bg) - ((pix ^ bg) & 0x8421)) >> 1); }
				else pix = h.gouraud ? 0 : uint16_t(((bg & 0x7bde) >> 1) | (bg & 0x8000));
			}
			else
			{
				if (h.half_fg) { if (h.gouraud) pix = g->apply(pix); }
				else pix = h.gouraud ? 0 : bg;
			}
		}
		else
		{
			if (h.gouraud) pix = g->apply(pix);
			if (h.half_fg) pix = uint16_t(((pix & 0x7bde) >> 1) | (pix & 0x8000));
		}
		d = pix;
	}

	static bool outside(const rect &r, int x, int y) { return x < r.min_x || x > r.max_x || y < r.min_y || y > r.max_y; }

	// one line (DrawLine), from p0 to p1 in fine coordinates. aa: the extra pixel on diagonal steps (sprites and
	// polygons). With a texture, texels t0..t1 along it; brush: an N x N block per pixel (line commands above scale 1).
	void hw_line(hw_vertex p0, hw_vertex p1, bool aa, bool textured, bool polygon_opaque, int brush)
	{
		// pre-clipping: a line wholly past one clip edge is not drawn; a flat one starting past the right edge is
		// drawn from its other end
		if (!h.pcd)
		{
			bool clipped, swapped;
			if (h.user_en && !h.user_outside)
			{
				const rect &u = h.user;
				clipped = (p0.x > u.max_x && p1.x > u.max_x) || (p0.x < u.min_x && p1.x < u.min_x) ||
						(p0.y > u.max_y && p1.y > u.max_y) || (p0.y < u.min_y && p1.y < u.min_y);
				swapped = p0.y == p1.y && (p0.x < u.min_x || p0.x > u.max_x);
			}
			else
			{
				const rect &s = h.sys;
				clipped = (p0.x > s.max_x && p1.x > s.max_x) || (p0.x < s.min_x && p1.x < s.min_x) || (p0.y > s.max_y && p1.y > s.max_y) || (p0.y < 0 && p1.y < 0);
				swapped = p0.y == p1.y && p0.x > s.max_x;
			}
			if (clipped) return;   // (drawn as one clipped point on the hardware)
			if (swapped) std::swap(p0, p1);
		}
		const int32_t dx = p1.x - p0.x, dy = p1.y - p0.y, adx = std::abs(dx), ady = std::abs(dy), amax = std::max(adx, ady);
		// this band's rows untouched: skip (nothing carries from one line to the next)
		{
			const int y0 = std::min(p0.y, p1.y) - 1, y1 = std::max(p0.y, p1.y) + 1 + brush;
			if (y0 >= 0 && y1 < lines)
			{
				// (every row: a band can be shorter than any step one could take)
				bool any = false;
				for (int r = y0; r <= y1 && !any; r++) any = row_mine[r];
				if (!any) return;
			}
		}
		const int32_t xi = dx >= 0 ? 1 : -1, yi = dy >= 0 ? 1 : -1;
		const bool ymajor = ady > adx;
		gourauder g;
		if (h.gouraud) g.setup(amax + 1, p0.g, p1.g);

		// the texture along the line
		tex_stepper ts;
		tex_map tm;
		int32_t texel = 0, cur = 0, tdir = 1, sf = 1, fudge = 0, t0 = p0.t, t1 = p1.t;
		if (textured)
		{
			h.ec_count = 2;
			// (at scale N: when the native line would be shorter than its texel span)
			if (h.hss && amax + 1 < n * (std::abs(p1.t - p0.t) + 1))
			{
				// high-speed shrink: every other texel (even, or odd with FBCR EOS), end codes ignored
				h.ec_count = 0x7fffffff;
				t0 >>= 1; t1 >>= 1; sf = 2; fudge = eos ? 1 : 0;
			}
			if (n == 1) { ts.setup(amax + 1, t0, t1, sf, fudge); cur = ts.t; }
			else { tm.setup(amax + 1, t1 - t0, n); tm.begin(); cur = t0; tdir = t1 >= t0 ? 1 : -1; }
			texel = fetch(n == 1 ? cur : (cur * sf) | fudge);
		}
		// the AA pixel's offset from the position after the major step: (x_new, y_old) when x and y step the same
		// way, else (x_old, y_new)
		const bool same = (xi > 0) == (yi > 0);
		const int aax = ymajor ? (same ? xi : 0) : (same ? 0 : -xi), aay = ymajor ? (same ? -yi : 0) : (same ? 0 : yi);
		// error terms (the 13-bit shifts of the hardware's version change nothing here)
		int32_t error_inc = 2 * (ymajor ? adx : ady), error_adj = -2 * (ymajor ? ady : adx);
		int32_t error = (ymajor ? ady : adx) * -1 - 1, error_cmp = 0;
		if ((ymajor ? dy : dx) < 0 && !aa) error_cmp--;
		error -= error_inc;
		int32_t x = p0.x - (ymajor ? 0 : xi), y = p0.y - (ymajor ? yi : 0);
		bool drawn_ac = true;   // every pixel so far clipped
		const rect &term = (h.user_en && !h.user_outside) ? h.user : h.sys;
		// one pixel: the line ends at the first clipped pixel after an unclipped one
		// a line (with its extra pixels) wholly inside the system clip, no user clip, no brush: no clip tests
		const bool unclipped = !h.user_en && brush <= 1 && std::min(p0.x, p1.x) - 1 >= h.sys.min_x && std::max(p0.x, p1.x) + 1 <= h.sys.max_x &&
				std::min(p0.y, p1.y) - 1 >= h.sys.min_y && std::max(p0.y, p1.y) + 1 <= h.sys.max_y;
		// the common 8-bit case: a byte written, nothing read
		const bool plain8 = unclipped && bpp8 && !h.mesh && !h.msb_on && lines > 0 && std::min(p0.y, p1.y) >= 1 && std::max(p0.y, p1.y) + 1 < lines &&
				std::min(p0.x, p1.x) + xoff >= 1 && std::max(p0.x, p1.x) + xoff + 1 < stride;
		auto pixel = [&](int px_, int py_, uint16_t pix, bool transparent) -> bool {
			if (plain8) { if (!transparent && row_mine[py_]) fb[size_t(py_) * size_t(stride) + size_t(px_ + xoff)] = uint16_t(pix & 0xff); return true; }
			if (unclipped) { if (!transparent) hw_plot(px_, py_, pix, &g); return true; }
			const bool tclip = outside(term, px_, py_);
			if (tclip && !drawn_ac) return false;
			drawn_ac = drawn_ac && tclip;
			bool clipped = tclip;
			if (h.user_en) clipped = clipped || (h.user_outside ? !outside(h.user, px_, py_) : outside(h.sys, px_, py_));
			if (transparent || clipped) return true;
			if (brush <= 1) { hw_plot(px_, py_, pix, &g); return true; }
			for (int by = 0; by < brush; by++)
				for (int bx = 0; bx < brush; bx++)
				{
					const int fx = px_ + bx, fy = py_ + by;
					if (outside(h.sys, fx, fy) || (h.user_en && (h.user_outside ? !outside(h.user, fx, fy) : outside(h.user, fx, fy)))) continue;
					hw_plot(fx, fy, pix, &g);
				}
			return true;
		};
		for (int i = 0; i <= amax; i++)
		{
			bool transparent;
			uint16_t pix;
			if (textured)
			{
				if (n == 1)
				{
					while (ts.pending())
					{
						texel = fetch(ts.inc());
						if (!h.ecd && h.ec_count <= 0) return;
					}
					ts.add();
				}
				else
				{
					const int32_t target = t0 + tdir * tm.next();
					while (cur != target)
					{
						cur += tdir;
						texel = fetch((cur * sf) | fudge);
						if (!h.ecd && h.ec_count <= 0) return;
					}
				}
				transparent = (h.spd && h.ecd) ? false : (uint32_t(texel) >> 31);
				pix = uint16_t(texel);
			}
			else
			{
				pix = h.colour;
				transparent = !polygon_opaque;
			}
			if (ymajor) y += yi; else x += xi;
			error += error_inc;
			if (error >= error_cmp)
			{
				error += error_adj;
				if (aa && !pixel(x + aax, y + aay, pix, transparent)) return;
				if (ymajor) x += xi; else y += yi;
			}
			if (!pixel(x, y, pix, transparent)) return;
			if (h.gouraud) g.step();
		}
	}

	static int32_t s13(uint16_t v) { return int32_t(uint32_t(v & 0x1fff) << 19) >> 19; }

	// vertices to fine coordinates: the outer corner of each vertex's native pixel, by which side of the quad's
	// centre it lies on (ties by its place in the quad: A top left, B top right, C bottom right, D bottom left)
	void hw_corners(hw_vertex p[4]) const
	{
		if (n == 1) return;
		const int64_t sx = int64_t(p[0].x) + p[1].x + p[2].x + p[3].x, sy = int64_t(p[0].y) + p[1].y + p[2].y + p[3].y;
		static const bool right[4] = { false, true, true, false }, down[4] = { false, false, true, true };
		for (int i = 0; i < 4; i++)
		{
			const int64_t ex = int64_t(p[i].x) * 4 - sx, ey = int64_t(p[i].y) * 4 - sy;
			const bool r = ex > 0 || (ex == 0 && right[i]), d = ey > 0 || (ey == 0 && down[i]);
			p[i].x = p[i].x * n + (r ? n - 1 : 0);
			p[i].y = p[i].y * n + (d ? n - 1 : 0);
		}
	}

	static int32_t hw_dmax(const hw_vertex p[4])
	{
		return std::max({ std::abs(p[3].x - p[0].x), std::abs(p[3].y - p[0].y), std::abs(p[2].x - p[1].x), std::abs(p[2].y - p[1].y) });
	}

	// a sprite or polygon: dmax+1 lines from edge A-D to edge B-C
	void hw_quad(hw_vertex p[4], bool textured, int w, int ht, int dir)
	{
		static const int wshift[8] = { 2, 2, 1, 1, 1, 0, 0, 0 };
		const int32_t dmax_native = hw_dmax(p) & 0xfff;
		hw_corners(p);
		const int32_t dmax = n == 1 ? dmax_native : hw_dmax(p);
		edge_stepper e0, e1;
		e0.setup(h.gouraud, p[0], p[3], dmax);
		e1.setup(h.gouraud, p[1], p[2], dmax);
		// texture rows: v from the top row to the bottom one (flipped with DIR bit 1), across the lines
		const int32_t tv0 = (dir & 2) ? (ht ? ht - 1 : 0) : 0, tv1 = (dir & 2) ? 0 : (ht ? ht - 1 : 0);
		const int32_t stride_w = w >> wshift[h.cm];
		tex_stepper rows;
		tex_map rmap;
		if (n == 1) rows.setup(dmax + 1, tv0, tv1, stride_w, 0);
		else rmap.setup(dmax + 1, tv1 - tv0, n);
		const int32_t base = h.tex_base;
		const bool hinv = dir & 1;
		const bool opaque = textured || polygon_opaque();
		for (int32_t i = 0; i <= dmax; i++)
		{
			hw_vertex a = e0.vertex(), b = e1.vertex();
			if (textured)
			{
				const int32_t row = n == 1 ? rows.prestep() : (tv0 + (tv1 >= tv0 ? 1 : -1) * rmap.at(i)) * stride_w;
				h.tex_base = base + row;
				a.t = hinv ? (w ? w - 1 : 0) : 0;
				b.t = hinv ? 0 : (w ? w - 1 : 0);
			}
			hw_line(a, b, true, textured, opaque, 1);
			e0.step();
			e1.step();
		}
		h.tex_base = base;
	}

	// polygons and lines: transparent or not as a texel fetch from the end of VRAM says in the command's colour mode
	// (Mednafen: the hardware reads a texel for them too)
	bool polygon_opaque()
	{
		if (h.cm >= 6) return true;
		const int keep = h.ec_count;
		const int32_t base = h.tex_base;
		h.tex_base = 0;
		const bool r = fetch(-1) >= 0;
		h.tex_base = base;
		h.ec_count = keep;
		return r;
	}

	void hw_command(const vdp1_cmd &k)
	{
		const int type = c.ctrl & 0xf;
		h = hw_state{};
		const uint16_t m = c.pmod;
		h.mode = m;
		h.colour = c.colr;
		h.cm = (m >> 3) & 7;
		h.ecd = m & 0x80; h.spd = m & 0x40; h.mesh = m & 0x100; h.msb_on = m & 0x8000;
		h.gouraud = (m & 0x8004) == 4; h.half_fg = m & 2; h.half_bg = m & 1;
		h.user_en = m & 0x400; h.user_outside = m & 0x200; h.hss = m & 0x1000; h.pcd = m & 0x800;
		{
			rect sys = { 0, uint16_t(k.sys_x1) & 0x3ff, 0, uint16_t(k.sys_y1) & 0x3ff };
			rect user = { uint16_t(k.user_x0) & 0x3ff, uint16_t(k.user_x1) & 0x3ff, uint16_t(k.user_y0) & 0x3ff, uint16_t(k.user_y1) & 0x3ff };
			widen(sys);
			widen(user);
			auto fine = [&](const rect &r) { return rect{ r.min_x * n, r.max_x * n + n - 1, r.min_y * n, r.max_y * n + n - 1 }; };
			h.sys = fine(sys);
			h.user = fine(user);
		}
		const int32_t lx = k.local_x, ly = k.local_y;
		const uint16_t words[8] = { c.xa, c.ya, c.xb, c.yb, c.xc, c.yc, c.xd, c.yd };
		hw_vertex p[4];
		if (m & 4)
			for (int i = 0; i < 4; i++) p[i].g = vram_word(int32_t(c.grda) * 4 + i);
		if (type >= 4)
		{
			for (int i = 0; i < 4; i++) { p[i].x = s13(words[i * 2]) + lx; p[i].y = s13(words[i * 2 + 1]) + ly; }
			if (type == 4) { hw_quad(p, false, 0, 0, 0); return; }
			// lines: one (type 6) or four (polylines), without the extra pixels, an N x N brush above scale 1
			const int count = (c.ctrl & 1) ? 4 : 1;
			const bool opaque = polygon_opaque();
			for (int i = 0; i < count; i++)
			{
				hw_vertex a = p[i], b = p[(i + 1) & 3];
				a.x *= n; a.y *= n; b.x *= n; b.y *= n;
				hw_line(a, b, false, false, opaque, n);
			}
			return;
		}
		// sprites
		const int dir = (c.ctrl >> 4) & 3;
		const int w = ((c.size >> 8) & 0x3f) * 8, ht = c.size & 0xff;
		switch (h.cm)
		{
		case 0: h.cb_or = c.colr & ~0xf; break;
		case 1: for (int i = 0; i < 16; i++) h.clut[i] = vram_word(((c.colr & ~3) << 2) | i); break;
		case 2: h.cb_or = c.colr & ~0x3f; break;
		case 3: h.cb_or = c.colr & ~0x7f; break;
		case 4: h.cb_or = c.colr & ~0xff; break;
		default: break;
		}
		h.tex_base = int32_t(c.srca) << 2;
		if (h.cm == 5) h.tex_base &= ~7;
		if (type == 0)
		{
			p[0].x = s13(c.xa) + lx; p[0].y = s13(c.ya) + ly;
			p[1].x = p[0].x + std::max(w, 1) - 1; p[1].y = p[0].y;
			p[2].x = p[1].x; p[2].y = p[0].y + std::max(ht, 1) - 1;
			p[3].x = p[0].x; p[3].y = p[2].y;
		}
		else if (type == 1)
		{
			const int zp = (c.ctrl >> 8) & 0xf;
			const int32_t zx = s13(c.xa), zy = s13(c.ya), dw = s13(c.xb), dh = s13(c.yb), ax = s13(c.xc), ay = s13(c.yc);
			for (auto &v : p) { v.x = zx; v.y = zy; }
			switch (zp >> 2)
			{
			case 0: p[2].y = ay; p[3].y = ay; break;
			case 1: p[2].y += dh; p[3].y += dh; break;
			case 2: p[0].y -= dh >> 1; p[1].y -= dh >> 1; p[2].y += (dh + 1) >> 1; p[3].y += (dh + 1) >> 1; break;
			case 3: p[0].y -= dh; p[1].y -= dh; break;
			}
			switch (zp & 3)
			{
			case 0: p[1].x = ax; p[2].x = ax; break;
			case 1: p[1].x += dw; p[2].x += dw; break;
			case 2: p[0].x -= dw >> 1; p[1].x += (dw + 1) >> 1; p[2].x += (dw + 1) >> 1; p[3].x -= dw >> 1; break;
			case 3: p[0].x -= dw; p[3].x -= dw; break;
			}
			for (auto &v : p) { v.x += lx; v.y += ly; }
		}
		else
			for (int i = 0; i < 4; i++) { p[i].x = s13(words[i * 2]) + lx; p[i].y = s13(words[i * 2 + 1]) + ly; }
		if (bpp8) h.half_fg = false;
		hw_quad(p, true, w, ht, dir);
	}

	// ---------------------------------------------------------------- the commands

	void normal_sprite()
	{
		const int x = x2s(c.xa) * n, y = y2s(c.ya) * n;
		const int dir = (c.ctrl >> 4) & 3;
		const int xsize = ((c.size >> 8) & 0x3f) * 8, ysize = c.size & 0xff;
		const uint32_t pattern = uint32_t(c.srca) * 8;
		if (x > clip.max_x || y > clip.max_y) return;
		if (c.pmod & 4)
		{
			const vertex q[4] = { { x, y, 0, 0 }, { x + xsize * n, y, 0, 0 }, { x + xsize * n, y + ysize * n, 0, 0 }, { x, y + ysize * n, 0, 0 } };
			shading(q);
		}
		const int y0 = std::max(y, clip.min_y), y1 = std::min(y + ysize * n - 1, clip.max_y);
		const int x0 = std::max(x, clip.min_x), x1 = std::min(x + xsize * n - 1, clip.max_x);
		for (int fy = y0; fy <= y1; fy++)
		{
			if (!mine(fy)) continue;
			int ty = (fy - y) / n;
			if (dir & 2) ty = ysize - 1 - ty;
			for (int fx = x0; fx <= x1; fx++)
			{
				int tx = (fx - x) / n;
				if (dir & 1) tx = xsize - 1 - tx;
				plot(fx, fy, ty * xsize + tx, pattern);
			}
		}
	}

	void scaled_sprite()
	{
		int dir = (c.ctrl >> 4) & 3;
		const int xsize = ((c.size >> 8) & 0x3f) * 8, ysize = c.size & 0xff;
		const uint32_t pattern = uint32_t(c.srca) * 8;
		const int zoom = (c.ctrl >> 8) & 0xf;
		int x = c.xa, y = c.ya;
		int w = int16_t(c.xb), h = int16_t(c.yb);
		bool h_negative = false;
		if (w < 0 && zoom) { w = -w; dir |= 1; }
		if (h < 0 && zoom) { h_negative = true; h = -h; dir |= 2; }
		switch (zoom)
		{
		case 0x6: x -= w / 2; break;
		case 0x7: x -= w; break;
		case 0x9: y -= h / 2; break;
		case 0xa: y -= h / 2; x -= w / 2; break;
		case 0xb: y -= h / 2; x -= w; break;
		case 0xd: y -= h; break;
		case 0xe: y -= h; x -= w / 2; break;
		case 0xf: y -= h; x -= w; break;
		default: break;
		}
		vertex q[4];
		if (zoom)
		{
			q[0] = { x2s(x), y2s(y), 0, 0 };
			q[1] = { x2s(x) + w, y2s(y), 0, 0 };
			q[2] = { x2s(x) + w, y2s(y) + h, 0, 0 };
			q[3] = { x2s(x), y2s(y) + h, 0, 0 };
			if (h_negative) for (auto &v : q) v.y += h;
		}
		else
		{
			q[0] = { x2s(x), y2s(y), 0, 0 };
			q[1] = { x2s(c.xc), y2s(y), 0, 0 };
			q[2] = { x2s(c.xc), y2s(c.yc), 0, 0 };
			q[3] = { x2s(x), y2s(c.yc), 0, 0 };
		}
		texels(q, dir, xsize, ysize);
		to_fine(q);
		shading(q);
		quad(q, pattern, xsize);
	}

	static void texels(vertex q[4], int dir, int xsize, int ysize)
	{
		if (dir & 1) { q[0].u = q[3].u = xsize - 1; q[1].u = q[2].u = 0; }
		else { q[0].u = q[3].u = 0; q[1].u = q[2].u = xsize - 1; }
		if (dir & 2) { q[0].v = q[1].v = ysize - 1; q[2].v = q[3].v = 0; }
		else { q[0].v = q[1].v = 0; q[2].v = q[3].v = ysize - 1; }
	}
	void to_fine(vertex q[4]) const { for (int i = 0; i < 4; i++) { q[i].x *= n; q[i].y *= n; } }

	void distorted()   // distorted sprites and polygons
	{
		int xsize = 1, ysize = 1;
		uint32_t pattern = 0;
		if (!ispoly)
		{
			xsize = ((c.size >> 8) & 0x3f) * 8;
			ysize = c.size & 0xff;
			if (xsize == 0 || ysize == 0) return;
			pattern = uint32_t(c.srca) * 8;
		}
		vertex q[4] = { { x2s(c.xa), y2s(c.ya), 0, 0 }, { x2s(c.xb), y2s(c.yb), 0, 0 }, { x2s(c.xc), y2s(c.yc), 0, 0 }, { x2s(c.xd), y2s(c.yd), 0, 0 } };
		texels(q, (c.ctrl >> 4) & 3, xsize, ysize);
		to_fine(q);
		shading(q);
		quad(q, pattern, xsize);
	}

	void segment(int xa, int ya, int xb, int yb, bool shade)
	{
		vertex q[4] = { { x2s(xa), y2s(ya), 0, 0 }, { x2s(xb), y2s(yb), 0, 0 }, { x2s(xa), y2s(ya), 0, 0 }, { x2s(xb), y2s(yb), 0, 0 } };
		to_fine(q);
		if (shade) shading(q);
		quad(q, 0, 1);
	}

	// MAME shades only a polyline's last side, with the colours of A, B, A, B; the first three use whatever the table
	// holds. gouraud_mame_table off: each side shaded from its own two vertices' colours.
	void polyline()
	{
		if (!o.quirks.gouraud_mame_table && (c.pmod & 4))
		{
			const uint32_t ga = uint32_t(c.grda) * 8;
			uint16_t gd[4];
			for (int i = 0; i < 4; i++) gd[i] = be16(vram, ga + uint32_t(i) * 2);
			const uint16_t xs[5] = { c.xa, c.xb, c.xc, c.xd, c.xa }, ys[5] = { c.ya, c.yb, c.yc, c.yd, c.ya };
			for (int k = 0; k < 4; k++)
			{
				const uint16_t side[4] = { gd[k], gd[(k + 1) & 3], gd[k], gd[(k + 1) & 3] };
				shade_override = side;
				segment(xs[k], ys[k], xs[k + 1], ys[k + 1], true);
			}
			shade_override = nullptr;
			return;
		}
		segment(c.xa, c.ya, c.xb, c.yb, false);
		segment(c.xb, c.yb, c.xc, c.yc, false);
		segment(c.xc, c.yc, c.xd, c.yd, false);
		segment(c.xd, c.yd, c.xa, c.ya, true);
	}

	void run(const vdp1_event &e)
	{
		vram = e.vram->data();
		for (const vdp1_cmd &k : e.cmds)
		{
			command_at(k.addr);
			local_x = k.local_x;
			local_y = k.local_y;
			if (!o.quirks.quad_edge_walk) { hw_command(k); continue; }
			clip = { 0, int(uint16_t(k.sys_x1)), 0, int(uint16_t(k.sys_y1)) };
			widen(clip);
			user_outside = false;
			if (c.pmod & 0x400)
			{
				rect user = { int(uint16_t(k.user_x0)), int(uint16_t(k.user_x1)), int(uint16_t(k.user_y0)), int(uint16_t(k.user_y1)) };
				widen(user);
				if (o.quirks.user_clip_replaces_system) clip = user;
				else if (c.pmod & 0x200) { user_outside = true; user_fine = { user.min_x * n, user.max_x * n + wide, user.min_y * n, user.max_y * n + wide }; }
				else clip = { std::max(user.min_x, clip.min_x), std::min(user.max_x, clip.max_x), std::max(user.min_y, clip.min_y), std::min(user.max_y, clip.max_y) };
			}
			end_codes = 0;
			line_ended = -1;
			clip = { clip.min_x * n, clip.max_x * n + wide, clip.min_y * n, clip.max_y * n + wide };
			const int type = c.ctrl & 0xf;
			ispoly = type >= 4;
			plain_poly = ispoly && !(c.pmod & 0x100) && (c.pmod & 0x80) && !(c.pmod & 7) && !(c.pmod & 0x8000) && !user_outside &&
					(o.quirks.vdp1_8bpp_as_16bpp || !bpp8);
			switch (type)
			{
			case 0x0: normal_sprite(); break;
			case 0x1: scaled_sprite(); break;
			case 0x2: case 0x3: case 0x4: distorted(); break;
			case 0x5: case 0x7: polyline(); break;
			case 0x6: segment(c.xa, c.ya, c.xb, c.yb, false); break;
			default: break;
			}
		}
	}
};

void vdp1_draw::note(const std::string &what)
{
	if (std::find(unported.begin(), unported.end(), what) == unported.end()) unported.push_back(what);
}

void vdp1_draw::set_scale(int s)
{
	m_scale = std::clamp(s, 1, 8);
	const size_t cells = size_t((1024 + m_cap) * 512) * size_t(m_scale * m_scale) + size_t(2048 * m_scale);
	for (auto &f : m_fb) f.assign(cells, 0);
	m_shade.assign(size_t(512 * m_scale), shade_line{});
}

const uint16_t *vdp1_draw::line(int which, int fb_mode, int die, int fy) const
{
	if (fb_mode < 0 || fb_mode > 7) fb_mode = 0;
	const int n = m_scale, lines = native_height(fb_mode, die) * n, stride = (native_width(fb_mode) + m_cap) * n;
	const int y = fy < lines ? fy : fy % n;
	return m_fb[which & 1].data() + size_t(y) * size_t(stride);
}

// vdp1_clear_framebuffer: the erase rectangle from EWLR/EWRR, in 8 or 16 pixel units across; MAME wraps it at
// 1024 x 512 in 8-bit modes and 512 x 512 otherwise
void vdp1_draw::erase(const vdp1_event &e)
{
	const int n = m_scale;
	const int tvm = e.tvmr & 7, die = e.double_interlace == 0xff ? 0 : e.double_interlace + 1;
	const int unit = (tvm & 1) ? 16 : 8;
	const int sx0 = ((e.ewlr & 0x7e00) >> 9) * unit * n, sy = (e.ewlr & 0x1ff) * die * n;
	const int ex0 = ((e.ewrr & 0xfe00) >> 9) * unit * n, ey = ((e.ewrr & 0x1ff) + 1) * die * n;
	const int wrap_x = ((tvm & 1) ? 1024 : 512) * n, wrap_y = 512 * n;
	// widescreen: a rectangle reaching x 0 or the 4:3 right edge reaches the margin too
	int sx = sx0, ex = ex0;
	if (m_wide_l || m_wide_r)
	{
		if (sx <= 0) sx = -m_wide_l * n;
		if (ex >= (m_edge_x + 1) * n) ex += m_wide_r * n;
	}
	const int xoff = m_cap * n, stride = wrap_x + xoff;
	uint16_t *f = m_fb[e.fb & 1].data();
	// the stored column of fine x: MAME's wrap for x >= 0, the margin left of 0
	auto col = [&](int x) { return x < 0 ? x + xoff : x % wrap_x + xoff; };
	const bool split = (tvm & 1) && !quirks.vdp1_8bpp_as_16bpp;
	// 8-bit framebuffer: EWDR's upper byte to even pixels, its lower byte to odd ones (a row made once, then copied)
	std::vector<uint16_t> pat;
	if (split)
	{
		pat.resize(static_cast<size_t>(stride));
		for (int c = 0; c < stride; c++) pat[size_t(c)] = (c / n - m_cap) & 1 ? uint16_t(e.ewdr & 0xff) : uint16_t(e.ewdr >> 8);
	}
	for (int y = sy; y < ey; y++)
	{
		uint16_t *row = f + size_t(y % wrap_y) * size_t(stride);
		if (!split && sx >= 0 && ex - sx >= wrap_x) { std::fill(row + xoff, row + stride, e.ewdr); continue; }
		for (int x = sx; x < ex;)
		{
			const int at = col(x), run = x < 0 ? std::min(ex, 0) - x : std::min(ex - x, wrap_x - x % wrap_x);
			if (split) std::copy(pat.begin() + at, pat.begin() + at + run, row + at);
			else std::fill(row + at, row + at + run, e.ewdr);
			x += run;
		}
	}
}

void vdp1_draw::draw(const vdp1_event &e, workers &pool)
{
	if (!e.vram || e.vram->size() < size_t(vram_size)) return;
	const int n = m_scale;
	const int fb_mode = e.fb_mode == 0xff ? 0 : e.fb_mode, die = e.double_interlace == 0xff ? 0 : e.double_interlace;
	const int width = native_width(fb_mode), height = native_height(fb_mode, die);
	commands += e.cmds.size();

	// spans that run past the line's end write into the next line, so such a list is drawn in one band
	bool spill = false;
	for (const vdp1_cmd &k : e.cmds)
	{
		const uint16_t pmod = be16(e.vram->data(), k.addr + 4);
		const int max_x = (pmod & 0x400) ? int(uint16_t(k.user_x1)) : int(uint16_t(k.sys_x1));
		if (max_x >= width) spill = true;
		if ((e.vram->data()[k.addr + 1] & 0x0f) == 0 && (pmod & 0x38) == 0x30) note("VDP1 sprite colour mode 6 (MAME draws random pixels)");
	}
	const int lines = height * n;
	// (the hardware path wraps columns within the line, so it never spills)
	const int bands = (spill && quirks.quad_edge_walk) ? 1 : std::min(pool.threads(), std::max(1, lines / 16));
	// the hardware path's bands: runs of rows holding about equal shares of the list's drawing (primitives crowd the
	// middle of the screen), estimated from each command's vertices: its area spread over its rows
	std::vector<uint8_t> owner(static_cast<size_t>(lines) * size_t(bands));
	if (!quirks.quad_edge_walk && bands > 1)
	{
		std::vector<double> cost(static_cast<size_t>(height) + 1, 0.0);
		for (const vdp1_cmd &k : e.cmds)
		{
			const uint8_t *m = e.vram->data();
			const uint16_t ctrl = be16(m, k.addr), size = be16(m, k.addr + 0x0a);
			auto s13 = [](uint16_t v) { return int32_t(uint32_t(v & 0x1fff) << 19) >> 19; };
			int x0 = 1 << 30, x1 = -(1 << 30), y0 = 1 << 30, y1 = -(1 << 30);
			for (int i = 0; i < 4; i++)
			{
				const int x = s13(be16(m, k.addr + 0x0c + i * 4)), y = s13(be16(m, k.addr + 0x0e + i * 4));
				x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y);
			}
			if ((ctrl & 0xf) <= 1)   // sprites by position and size (roughly, for scaled ones)
			{
				const int x = s13(be16(m, k.addr + 0x0c)), y = s13(be16(m, k.addr + 0x0e));
				x0 = x; y0 = y; x1 = x + ((size >> 8) & 0x3f) * 8; y1 = y + (size & 0xff);
			}
			y0 = std::clamp(y0 + k.local_y, 0, height - 1); y1 = std::clamp(y1 + k.local_y, 0, height - 1);
			if (y1 < y0) continue;
			const double per = double(std::min(std::max(x1 - x0, 1), 4096) + 8) / 1.0;
			for (int y = y0; y <= y1; y++) cost[size_t(y)] += per;
		}
		double total = 0;
		for (double c : cost) total += c;
		int b = 0;
		double acc = 0;
		for (int y = 0; y < height; y++)
		{
			acc += cost[size_t(y)];
			for (int f = y * n; f < (y + 1) * n; f++) owner[size_t(b) * size_t(lines) + size_t(f)] = 1;
			if (b + 1 < bands && acc >= total * double(b + 1) / bands) b++;
		}
		for (int f = height * n; f < lines; f++) owner[size_t(b) * size_t(lines) + size_t(f)] = 1;
	}
	else
		for (int b = 0; b < bands; b++)
			for (int y = 0; y < lines; y++) owner[size_t(b) * size_t(lines) + size_t(y)] = uint8_t(y >= lines * b / bands && y < lines * (b + 1) / bands);
	pool.run(bands, [&](int i) {
		raster r(*this);
		r.row_mine = owner.data() + size_t(i) * size_t(lines);
		r.fb = m_fb[e.fb & 1].data();
		r.n = n;
		r.wide = n - 1;
		r.cap = m_cap;
		r.xoff = m_cap * n;
		r.stride = (width + m_cap) * n;
		r.wide_l = m_wide_l;
		r.wide_r = m_wide_r;
		r.edge_x = m_edge_x;
		r.lines = lines;
		r.band0 = int(int64_t(lines) * i / bands);
		r.band1 = int(int64_t(lines) * (i + 1) / bands);
		r.xlim = 1024 * n;
		r.ylim = 512 * n;
		r.bpp8 = e.tvmr & 1;
		r.eos = e.fbcr & 0x10;
		r.run(e);
	});
}

void vdp1_draw::apply(const vdp1_event &e, workers &pool)
{
	switch (e.kind)
	{
	case vdp1_event::erase: erase(e); break;
	case vdp1_event::draw: draw(e, pool); break;
	default: break;   // config and swap change nothing drawn; the packet says which buffer is shown
	}
}

} // namespace stv

// See gpu_vdp1.h. The command decoding, clipping and vertex arithmetic are vdp1_draw.cpp's, function for function
// (its raster::run, normal_sprite, scaled_sprite, distorted, polyline, quad, shading and hw_command / hw_quad); where
// vdp1_draw plots pixels this records what the shaders need to plot the same ones.
#include "gpu_vdp1.h"
#include <cmath>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <unordered_map>
#include <utility>

namespace stv {

using namespace gpu;

uint32_t gpu_quirk_bits(const mame_quirks &q)
{
	uint32_t b = 0;
	if (q.poly_colour0_transparent) b |= Q_POLY_COLOUR0_TRANSPARENT;
	if (q.user_clip_replaces_system) b |= Q_USER_CLIP_REPLACES_SYSTEM;
	if (q.end_code_skips_texel) b |= Q_END_CODE_SKIPS_TEXEL;
	if (q.gouraud_mame_table) b |= Q_GOURAUD_MAME_TABLE;
	if (q.quad_edge_walk) b |= Q_QUAD_EDGE_WALK;
	if (q.quad_bottom_on_clip_top_dropped) b |= Q_QUAD_BOTTOM_DROPPED;
	if (q.colour_bank_adds_texel) b |= Q_COLOUR_BANK_ADDS_TEXEL;
	if (q.high_speed_shrink_ignored) b |= Q_HSS_IGNORED;
	if (q.vdp1_8bpp_as_16bpp) b |= Q_VDP1_8BPP_AS_16BPP;
	if (q.msb_on_writes_colour) b |= Q_MSB_ON_WRITES_COLOUR;
	if (q.painter_order) b |= Q_PAINTER_ORDER;
	if (q.nbg_tile_by_tile) b |= Q_NBG_TILE_BY_TILE;
	if (q.roz_black_transparent) b |= Q_ROZ_BLACK_TRANSPARENT;
	if (q.roz_plane_cache) b |= Q_ROZ_PLANE_CACHE;
	if (q.roz_coefficient_quirks) b |= Q_ROZ_COEFFICIENT_QUIRKS;
	if (q.offset_b_off_by_one) b |= Q_OFFSET_B_OFF_BY_ONE;
	if (q.sprite_shadow_halves_painted) b |= Q_SPRITE_SHADOW_HALVES_PAINTED;
	if (q.linescroll_integer_only) b |= Q_LINESCROLL_INTEGER_ONLY;
	return b;
}

namespace {

const int vram_size = 0x80000;

inline uint16_t be16(const uint8_t *m, uint32_t a) { return uint16_t(m[a & (vram_size - 1)] << 8 | m[(a + 1) & (vram_size - 1)]); }
inline int32_t fix(int32_t v) { return int32_t(uint32_t(v) << 16); }
inline int32_t wmul(int32_t a, int32_t b) { return int32_t(uint32_t(a) * uint32_t(b)); }
inline int32_t wadd(int32_t a, int32_t b) { return int32_t(uint32_t(a) + uint32_t(b)); }

struct command
{
	uint16_t ctrl, link, pmod, colr, srca, size, xa, ya, xb, yb, xc, yc, xd, yd, grda;
};
struct vertex { int32_t x, y, u, v; };
struct edge { int32_t x, u, v, dx, du, dv; };
struct shade_edge { int32_t x, r, g, b, dx, dr, dg, db; };

int native_width(int fb_mode) { return fb_mode == 1 ? 1024 : 512; }
int native_height(int fb_mode, int die) { return (fb_mode == 3 ? 512 : 256) << (die ? 1 : 0); }

} // namespace

void gpu_vdp1::note(const std::string &what)
{
	if (std::find(unported.begin(), unported.end(), what) == unported.end()) unported.push_back(what);
}

void gpu_vdp1::set_scale(int n)
{
	m_scale = std::clamp(n, 1, 8);
	m_shade.assign(size_t(512 * m_scale), shade_line{});
}

size_t gpu_vdp1::cells() const { return size_t((1024 + m_cap) * 512) * size_t(m_scale * m_scale) + size_t(2048 * m_scale); }

struct gpu_vdp1::builder
{
	struct rect { int min_x, max_x, min_y, max_y; };

	gpu_vdp1 &o;
	const mame_quirks &q;
	list &L;
	const uint8_t *vram = nullptr;
	int n = 1, wide = 0, lines = 0, stride = 0;
	bool bpp8 = false, eos = false;
	int wide_l = 0, wide_r = 0, edge_x = 0;   // widescreen: how far clips at x 0 / at the 4:3 right edge widen

	command c{};
	rect clip{};
	int local_x = 0, local_y = 0;
	bool ispoly = false, plain_poly = false, user_outside = false;
	rect user_fine{};
	const uint16_t *shade_override = nullptr;

	v1prim cur{};
	int cur_rows = 0;
	int set_y0 = 0, set_y1 = -1;              // the table rows the command's shading just set

	builder(gpu_vdp1 &owner, const mame_quirks &quirks, list &l) : o(owner), q(quirks), L(l) {}

	void command_at(uint32_t addr)
	{
		const uint8_t *m = vram;
		c.ctrl = be16(m, addr + 0x00); c.link = be16(m, addr + 0x02); c.pmod = be16(m, addr + 0x04); c.colr = be16(m, addr + 0x06);
		c.srca = be16(m, addr + 0x08); c.size = be16(m, addr + 0x0a);
		c.xa = be16(m, addr + 0x0c); c.ya = be16(m, addr + 0x0e); c.xb = be16(m, addr + 0x10); c.yb = be16(m, addr + 0x12);
		c.xc = be16(m, addr + 0x14); c.yc = be16(m, addr + 0x16); c.xd = be16(m, addr + 0x18); c.yd = be16(m, addr + 0x1a);
		c.grda = be16(m, addr + 0x1c);
	}
	// widescreen: a clip edge at x 0 or at the 4:3 picture's right edge moves out by the margins (native units)
	void widen(rect &r) const
	{
		if (!wide_l && !wide_r) return;
		if (r.min_x <= 0) r.min_x = -wide_l;
		if (r.max_x >= edge_x) r.max_x += wide_r;
	}
	int x2s(int v) const { return int32_t(int16_t(v)) + local_x; }
	int y2s(int v) const { return int32_t(int16_t(v)) + local_y; }

	// ---------------------------------------------------------------- primitives

	void begin(uint32_t kind)
	{
		cur = v1prim{};
		cur.kind = kind;
		cur.ctrl = c.ctrl; cur.pmod = c.pmod; cur.colr = c.colr;
		cur.clip_x0 = clip.min_x; cur.clip_x1 = clip.max_x; cur.clip_y0 = clip.min_y; cur.clip_y1 = clip.max_y;
		cur.user_x0 = user_fine.min_x; cur.user_x1 = user_fine.max_x; cur.user_y0 = user_fine.min_y; cur.user_y1 = user_fine.max_y;
		if (ispoly) cur.flags |= V1F_ISPOLY;
		if (plain_poly) cur.flags |= V1F_PLAIN_POLY;
		if (user_outside) cur.flags |= V1F_USER_OUTSIDE;
		cur.seg0 = int(L.segs.size());
		cur.unit0 = L.units;
		cur_rows = 0;
	}
	void add_rows(int y0, int rows, int32_t x1, int32_t x2, int32_t u1, int32_t u2, int32_t v1, int32_t v2,
			int32_t dx1 = 0, int32_t dx2 = 0, int32_t du1 = 0, int32_t du2 = 0, int32_t dv1 = 0, int32_t dv2 = 0)
	{
		if (rows <= 0) return;
		v1seg s{};
		s.y0 = y0; s.rows = rows;
		s.x1 = x1; s.u1 = u1; s.v1 = v1; s.x2 = x2; s.u2 = u2; s.v2 = v2;
		s.dx1 = dx1; s.du1 = du1; s.dv1 = dv1; s.dx2 = dx2; s.du2 = du2; s.dv2 = dv2;
		L.segs.push_back(s);
		cur.nseg++;
		cur_rows += rows;
	}
	// the table rows the command's shading set, as it left them (MAME's table before any pixel steps it)
	void shade_rows()
	{
		if (set_y1 < set_y0) return;
		cur.flags |= V1F_SHADE_SET;
		cur.shade0 = int(L.shade.size());
		cur.shade_y0 = set_y0;
		cur.shade_n = set_y1 - set_y0 + 1;
		for (int y = set_y0; y <= set_y1; y++)
		{
			const shade_line &s = o.m_shade[size_t(y)];
			v1shade e{};
			e.x0 = s.x[0]; e.b0 = s.b[0]; e.g0 = s.g[0]; e.r0 = s.r[0]; e.db = s.db; e.dg = s.dg; e.dr = s.dr;
			L.shade.push_back(e);
		}
		set_y0 = 0; set_y1 = -1;
	}
	void finish()
	{
		cur.units = uint32_t(std::max(cur_rows, 0));
		if (c.pmod & 4) { L.rows = true; shade_rows(); }
		// (one drawing nothing is kept if its shading set rows of the table: a later command can draw from them)
		if (!cur.units) L.segs.resize(size_t(cur.seg0));
		if (!cur.units && !(cur.flags & V1F_SHADE_SET)) return;
		cur.first_row = cur.kind == V1K_SPRITE ? cur.spr_y0 : (cur.units ? L.segs[size_t(cur.seg0)].y0 : 0);
		L.units += cur.units;
		L.prims.push_back(cur);
	}

	// ---------------------------------------------------------------- MAME's quad walk (vdp1_draw's quad), as rows

	void last_line(int y, int32_t x1, int32_t x2, int32_t u1, int32_t u2, int32_t v1, int32_t v2)
	{
		const int y0 = std::max(y, std::max(clip.min_y, 0)), y1 = std::min(y + wide, clip.max_y);
		add_rows(y0, y1 - y0 + 1, x1, x2, u1, u2, v1, v2);
	}

	static void step(edge &e, int32_t k) { e.x = wadd(e.x, wmul(k, e.dx)); e.u = wadd(e.u, wmul(k, e.du)); e.v = wadd(e.v, wmul(k, e.dv)); }

	void slope(edge &e1, edge &e2, int32_t y1, int32_t y2)
	{
		if (y1 > clip.max_y) return;
		if (y2 <= clip.min_y) { step(e1, y2 - y1); step(e2, y2 - y1); return; }
		if (y2 > clip.max_y) y2 = clip.max_y + 1;
		if (y1 < clip.min_y) { step(e1, clip.min_y - y1); step(e2, clip.min_y - y1); y1 = clip.min_y; }
		edge *l = &e1, *r = &e2;
		if (e1.x > e2.x || (e1.x == e2.x && e1.dx > e2.dx)) std::swap(l, r);
		// (rows below 0 are nobody's band in vdp1_draw: not drawn, but stepped)
		int32_t yy = y1;
		if (yy < 0) { const int32_t k = std::min(y2, 0) - yy; step(*l, k); step(*r, k); yy += k; }
		if (y2 > yy) add_rows(yy, y2 - yy, l->x, r->x, l->u, r->u, l->v, r->v, l->dx, r->dx, l->du, r->du, l->dv, r->dv);
		if (y2 > yy) { step(*l, y2 - yy); step(*r, y2 - yy); }
	}

	// a quad as one primitive: its rows (none when it is clipped away; it is still kept if its shading set rows of
	// MAME's table)
	void quad(const vertex qv[4], uint32_t pattern, int xsize)
	{
		begin(V1K_QUAD);
		cur.pattern = pattern;
		cur.xsize = xsize;
		quad_rows(qv);
		finish();
	}
	void quad_rows(const vertex qv[4])
	{
		vertex p[8];
		for (int i = 0; i < 4; i++) p[i] = p[i + 4] = vertex{ fix(qv[i].x), qv[i].y, fix(qv[i].u), fix(qv[i].v) };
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
			last_line(cury, x1, x2, u1, u2, v1, v2);
			return;
		}
		if (cury > clip.max_y) return;
		if (limy < clip.min_y || (limy == clip.min_y && q.quad_bottom_on_clip_top_dropped)) return;
		if (limy > clip.max_y) limy = clip.max_y;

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
				slope(e1, e2, cury, ya);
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
				slope(e1, e2, cury, ya);
				cury = ya;
				if (cury >= limy) break;
				a--;
				while (a > 1 && p[a - 1].y == cury) a--;
				start1();
			}
			else
			{
				slope(e1, e2, cury, yb);
				cury = yb;
				if (cury >= limy) break;
				b++;
				while (b < 6 && p[b + 1].y == cury) b++;
				start2();
			}
		}
		if (cury == limy) last_line(cury, e1.x, e2.x, e1.u, e2.u, e1.v, e2.v);
	}

	// ---------------------------------------------------------------- MAME's Gouraud table (vdp1_draw's shading)

	void shade_set(int32_t y, int32_t x1, int32_t x2, int32_t r1, int32_t g1, int32_t b1, int32_t r2, int32_t g2, int32_t b2)
	{
		int xx1 = x1 >> 16, xx2 = x2 >> 16;
		if (xx1 > xx2) { std::swap(xx1, xx2); std::swap(r1, r2); std::swap(g1, g2); std::swap(b1, b2); }
		if (y < 0 || y >= int32_t(o.m_shade.size())) return;
		shade_line &s = o.m_shade[size_t(y)];
		const int32_t dx = xx2 - xx1;
		auto per = [dx](int32_t c1, int32_t c2) { if (dx == 0) return 0; const int32_t d = std::abs(c2 - c1) / dx; return c2 < c1 ? -d : d; };
		s.db = per(b1, b2); s.dg = per(g1, g2); s.dr = per(r1, r2);
		s.x[0] = x1; s.x[1] = x2;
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
	void shading(const vertex qv[4])
	{
		if (!(c.pmod & 4)) return;
		const uint32_t ga = uint32_t(c.grda) * 8;
		uint16_t gd[4];
		for (int i = 0; i < 4; i++) gd[i] = shade_override ? shade_override[i] : be16(vram, ga + uint32_t(i) * 2);
		struct sp { int32_t x, y, r, g, b; } p[8];
		for (int i = 0; i < 4; i++)
			p[i] = p[i + 4] = sp{ fix(qv[i].x), qv[i].y, fix(gd[i] & 0x1f), fix((gd[i] >> 5) & 0x1f), fix((gd[i] >> 10) & 0x1f) };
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
		ey += wide;
		const int32_t table = int32_t(o.m_shade.size());
		if (sy < 0) sy = 0;
		if (sy >= table) return;
		if (ey < 0) return;
		if (ey >= table) ey = table - 1;
		set_y0 = sy; set_y1 = ey;
		for (int32_t y = sy; y <= ey; y++)
		{
			shade_line &s = o.m_shade[size_t(y)];
			while ((s.x[0] >> 16) < clip.min_x)
			{
				s.x[0] += 1 << 16;
				s.b[0] += s.db; s.g[0] += s.dg; s.r[0] += s.dr;
			}
		}
	}

	// ---------------------------------------------------------------- MAME's commands

	void normal_sprite()
	{
		const int x = x2s(c.xa) * n, y = y2s(c.ya) * n;
		const int dir = (c.ctrl >> 4) & 3;
		const int xsize = ((c.size >> 8) & 0x3f) * 8, ysize = c.size & 0xff;
		const uint32_t pattern = uint32_t(c.srca) * 8;
		if (x > clip.max_x || y > clip.max_y) return;
		if (c.pmod & 4)
		{
			const vertex qv[4] = { { x, y, 0, 0 }, { x + xsize * n, y, 0, 0 }, { x + xsize * n, y + ysize * n, 0, 0 }, { x, y + ysize * n, 0, 0 } };
			shading(qv);
		}
		const int y0 = std::max(std::max(y, clip.min_y), 0), y1 = std::min(y + ysize * n - 1, clip.max_y);
		const int x0 = std::max(x, clip.min_x), x1 = std::min(x + xsize * n - 1, clip.max_x);
		begin(V1K_SPRITE);
		cur.pattern = pattern; cur.xsize = xsize; cur.ysize = ysize; cur.dir = dir;
		cur.spr_x = x; cur.spr_y = y; cur.spr_x0 = x0; cur.spr_x1 = x1; cur.spr_y0 = y0;
		cur_rows = (x0 <= x1) ? y1 - y0 + 1 : 0;
		finish();
	}

	static void texels(vertex qv[4], int dir, int xsize, int ysize)
	{
		if (dir & 1) { qv[0].u = qv[3].u = xsize - 1; qv[1].u = qv[2].u = 0; }
		else { qv[0].u = qv[3].u = 0; qv[1].u = qv[2].u = xsize - 1; }
		if (dir & 2) { qv[0].v = qv[1].v = ysize - 1; qv[2].v = qv[3].v = 0; }
		else { qv[0].v = qv[1].v = 0; qv[2].v = qv[3].v = ysize - 1; }
	}
	void to_fine(vertex qv[4]) const { for (int i = 0; i < 4; i++) { qv[i].x *= n; qv[i].y *= n; } }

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
		vertex qv[4];
		if (zoom)
		{
			qv[0] = { x2s(x), y2s(y), 0, 0 };
			qv[1] = { x2s(x) + w, y2s(y), 0, 0 };
			qv[2] = { x2s(x) + w, y2s(y) + h, 0, 0 };
			qv[3] = { x2s(x), y2s(y) + h, 0, 0 };
			if (h_negative) for (auto &v : qv) v.y += h;
		}
		else
		{
			qv[0] = { x2s(x), y2s(y), 0, 0 };
			qv[1] = { x2s(c.xc), y2s(y), 0, 0 };
			qv[2] = { x2s(c.xc), y2s(c.yc), 0, 0 };
			qv[3] = { x2s(x), y2s(c.yc), 0, 0 };
		}
		texels(qv, dir, xsize, ysize);
		to_fine(qv);
		shading(qv);
		quad(qv, pattern, xsize);
	}

	void distorted()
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
		vertex qv[4] = { { x2s(c.xa), y2s(c.ya), 0, 0 }, { x2s(c.xb), y2s(c.yb), 0, 0 }, { x2s(c.xc), y2s(c.yc), 0, 0 }, { x2s(c.xd), y2s(c.yd), 0, 0 } };
		texels(qv, (c.ctrl >> 4) & 3, xsize, ysize);
		to_fine(qv);
		shading(qv);
		quad(qv, pattern, xsize);
	}

	void segment(int xa, int ya, int xb, int yb, bool shade)
	{
		vertex qv[4] = { { x2s(xa), y2s(ya), 0, 0 }, { x2s(xb), y2s(yb), 0, 0 }, { x2s(xa), y2s(ya), 0, 0 }, { x2s(xb), y2s(yb), 0, 0 } };
		to_fine(qv);
		if (shade) shading(qv);
		quad(qv, 0, 1);
	}

	void polyline()
	{
		if (!q.gouraud_mame_table && (c.pmod & 4))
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

	// ---------------------------------------------------------------- the hardware's commands (hw_command, hw_quad)

	uint16_t vram_word(int32_t w) const { return be16(vram, uint32_t(w & 0x3ffff) * 2); }
	static int32_t s13(uint16_t v) { return int32_t(uint32_t(v & 0x1fff) << 19) >> 19; }
	// set_hide_thrown: one corner of a distorted sprite or polygon THROWN_DOTS or more from the other three's middle, and
	// THROWN_RATIO times or more as far as those three lie apart, those three all different points (the command's own
	// words, native dots). Over the six long reference runs and the 4K match, VF Remix and VF Kids: only the match's
	// ring-edge strip (frame 3383). Real thin spikes reach 316 dots at most, and the longer ones (VF Kids' play-p0,
	// frames 3600-3602, 608 dots, a close-up below the screen) are triangles, two of the other corners one point
	static constexpr double THROWN_DOTS = 512, THROWN_RATIO = 8;
	bool thrown() const
	{
		const uint16_t w[8] = { c.xa, c.ya, c.xb, c.yb, c.xc, c.yc, c.xd, c.yd };
		double x[4], y[4];
		for (int i = 0; i < 4; i++) { x[i] = s13(w[i * 2]); y[i] = s13(w[i * 2 + 1]); }
		for (int j = 0; j < 4; j++)
		{
			double cx = 0, cy = 0, spread = 0;
			for (int a = 0; a < 4; a++)
			{
				if (a == j) continue;
				cx += x[a] / 3; cy += y[a] / 3;
				for (int b = a + 1; b < 4; b++)
					if (b != j) spread = std::max(spread, std::hypot(x[a] - x[b], y[a] - y[b]));
			}
			const double d = std::hypot(x[j] - cx, y[j] - cy);
			bool distinct = true;
			for (int a = 0; a < 4; a++)
				for (int b = a + 1; b < 4; b++)
					if (a != j && b != j && x[a] == x[b] && y[a] == y[b]) distinct = false;
			if (distinct && d >= THROWN_DOTS && d >= THROWN_RATIO * std::max(spread, 1.0)) return true;
		}
		return false;
	}

	struct hwv { int32_t x = 0, y = 0; uint16_t g = 0; };

	void hw_corners(hwv p[4]) const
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
	static int32_t hw_dmax(const hwv p[4])
	{
		return std::max({ std::abs(p[3].x - p[0].x), std::abs(p[3].y - p[0].y), std::abs(p[2].x - p[1].x), std::abs(p[2].y - p[1].y) });
	}

	// TexFetch for the polygon test (polygon_opaque): the texel at x of a texture at base 0, as the hardware fetches it
	bool polygon_opaque(int cm, bool ecd, bool spd, int32_t cb_or, const uint16_t *clut) const
	{
		if (cm >= 6) return true;
		const int32_t x = -1;
		uint32_t rtd;
		switch (cm)
		{
		case 0: case 1:
			rtd = (vram_word(x >> 2) >> (((x & 3) ^ 3) << 2)) & 0xf;
			if (!ecd && rtd == 0xf) return false;
			(void)cb_or; (void)clut;
			return !(!spd && rtd == 0);
		case 2: case 3: case 4:
			rtd = (vram_word(x >> 1) >> (((x & 1) ^ 1) << 3)) & 0xff;
			if (!ecd && rtd == 0xff) return false;
			return !(!spd && rtd == 0);
		default:
			rtd = vram_word(x);
			if (!ecd && (rtd & 0xc000) == 0x4000) return false;
			return !(!spd && rtd < 0x4000);
		}
	}

	void hw_command(const vdp1_cmd &k)
	{
		const int type = c.ctrl & 0xf;
		const uint16_t m = c.pmod;
		v1prim h{};
		h.ctrl = c.ctrl; h.pmod = m; h.colr = c.colr;
		h.cm = (m >> 3) & 7;
		uint32_t hm = 0;
		if (m & 0x80) hm |= V1H_ECD;
		if (m & 0x40) hm |= V1H_SPD;
		if (m & 0x100) hm |= V1H_MESH;
		if (m & 0x8000) hm |= V1H_MSB_ON;
		if ((m & 0x8004) == 4) hm |= V1H_GOURAUD;
		if (m & 2) hm |= V1H_HALF_FG;
		if (m & 1) hm |= V1H_HALF_BG;
		if (m & 0x400) hm |= V1H_USER_EN;
		if (m & 0x200) hm |= V1H_USER_OUTSIDE;
		if (m & 0x1000) hm |= V1H_HSS;
		if (m & 0x800) hm |= V1H_PCD;
		{
			rect sys = { 0, uint16_t(k.sys_x1) & 0x3ff, 0, uint16_t(k.sys_y1) & 0x3ff };
			rect user = { uint16_t(k.user_x0) & 0x3ff, uint16_t(k.user_x1) & 0x3ff, uint16_t(k.user_y0) & 0x3ff, uint16_t(k.user_y1) & 0x3ff };
			widen(sys);
			widen(user);
			h.clip_x0 = sys.min_x * n; h.clip_x1 = sys.max_x * n + n - 1; h.clip_y0 = sys.min_y * n; h.clip_y1 = sys.max_y * n + n - 1;
			h.user_x0 = user.min_x * n; h.user_x1 = user.max_x * n + n - 1; h.user_y0 = user.min_y * n; h.user_y1 = user.max_y * n + n - 1;
		}
		const int32_t lx = k.local_x, ly = k.local_y;
		uint16_t words[8] = { c.xa, c.ya, c.xb, c.yb, c.xc, c.yc, c.xd, c.yd };
		// a shadow disc (soft_shadow's test, below) is drawn as VDP1 draws it, at its own corners (smooth motion's
		// in-betweens: its 3D's, rounded), not from its 3D: the games flatten a 32-dot disc to a line or three on the
		// floor, which VDP1 draws as the whole disc's width (each texture row's dots in the few lines), solid up to the
		// soles; from its 3D each dot took one texel, a thin lens tapering to nothing, the shadow's top rows wisps a
		// line or more below the feet (VF Remix: the fighters looked to float above their shadows)
		const bool disc = k3 && n > 1 && (type == 2 || type == 3) && h.cm == 0
			&& soft_shadow(0, ((c.size >> 8) & 0x3f) * 8, c.size & 0xff, int32_t(c.srca) << 2);
		// a command its 3D can't draw (a sliver, edge-on) drawn as VDP1 does at its 3D's corners rounded to the pixels the
		// 3D's neighbours cover; at its own corners (the game's rounding: x up to 2 dots left, y up to 1 down) it stood
		// off its model, a line poking out of a face (VF Remix's noses: docs/lighting.md), and in smooth motion's
		// in-betweens a whole update's motion off it
		if (k3 && type >= 2 && !(disc && !k3_moved))
			for (int i = 0; i < 4; i++)
			{
				const double fx = double(k3->x[i]), fy = double(k3->y[i]);
				auto px = [&](double f, double off) { return n == 1 ? (off > 0 ? double(std::lround(f)) : std::floor(f)) : std::floor(f + off); };
				words[i * 2] = uint16_t(int16_t(px(fx, p3_ox)));
				words[i * 2 + 1] = uint16_t(int16_t(px(fy, p3_oy)));
			}
		hwv p[4];
		if (m & 4)
			for (int i = 0; i < 4; i++) p[i].g = vram_word(int32_t(c.grda) * 4 + i);
		uint16_t clut[16] = {};
		auto store = [&](uint32_t kind) {
			h.kind = kind;
			h.hmode = hm;
			for (int i = 0; i < 8; i++) h.clut[i] = uint32_t(clut[i * 2]) | uint32_t(clut[i * 2 + 1]) << 16;
			for (int i = 0; i < 4; i++) { h.px[i] = p[i].x; h.py[i] = p[i].y; h.pg[i] = p[i].g; }
			h.unit0 = L.units;
			L.units += h.units;
			L.prims.push_back(h);
		};
		if (type >= 4)
		{
			for (int i = 0; i < 4; i++) { p[i].x = s13(words[i * 2]) + lx; p[i].y = s13(words[i * 2 + 1]) + ly; }
			const bool opaque = polygon_opaque(h.cm, hm & V1H_ECD, hm & V1H_SPD, 0, clut);
			if (opaque) h.flags |= V1F_OPAQUE;
			if (type == 4 && k3 && hw_3d(h, hm, false, 0, 0, 0, clut, lx, ly)) return;
			if (type == 4)
			{
				quad_prim(h, p, false, 0, 0, 0);
				h.flags |= V1F_AA;
				if (k3) lit_flat(h, hm);
				store(V1K_HWQUAD);
				return;
			}
			const int count = (c.ctrl & 1) ? 4 : 1;
			const hwv q4[4] = { p[0], p[1], p[2], p[3] };
			for (int i = 0; i < count; i++)
			{
				hwv a = q4[i], b = q4[(i + 1) & 3];
				a.x *= n; a.y *= n; b.x *= n; b.y *= n;
				p[0] = a; p[1] = b; p[2] = p[3] = hwv{};
				h.brush = n;
				h.units = 1;
				store(V1K_HWLINE);
			}
			return;
		}
		const int dir = (c.ctrl >> 4) & 3;
		const int w = ((c.size >> 8) & 0x3f) * 8, ht = c.size & 0xff;
		switch (h.cm)
		{
		case 0: h.cb_or = c.colr & ~0xf; break;
		case 1: for (int i = 0; i < 16; i++) clut[i] = vram_word(((c.colr & ~3) << 2) | i); break;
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
		if (bpp8) hm &= ~V1H_HALF_FG;
		// (Shadows Smooth: a meshed disc, VF Remix's on Sarah's stage, halves the floor as the others do, not a checker of it)
		if (o.m_soft_shadow && n > 1 && bpp8 && (type == 2 || type == 3) && soft_shadow(h.cm, w, ht, h.tex_base)) { h.flags |= V1F_SOFT_SHADOW; hm &= ~V1H_MESH; }
		if (k3 && !disc)
		{
			v1prim h3 = h;
			h3.flags |= V1F_OPAQUE;
			if (hw_3d(h3, hm, true, w, ht, dir, clut, lx, ly)) return;
		}
		h.flags |= V1F_TEXTURED | V1F_OPAQUE | V1F_AA;
		quad_prim(h, p, true, w, ht, dir);
		if (k3) lit_flat(h, hm);
		store(V1K_HWQUAD);
	}

	// Shadows Smooth (gpu_shared.h): a distorted sprite drawn plain (replace, no MSB on or Gouraud; meshed or not) in a
	// 16-colour bank whose texels are see-through (0, SPD clear) or one other colour, both there: the games' shadow discs
	// (VF Remix meshes them on Sarah's stage, pmod 0x0180: a checker of black, half the floor's dots)
	bool soft_shadow(int cm, int w, int ht, int32_t base) const
	{
		if (cm != 0 || (c.pmod & 0x8047) != 0 || w <= 0 || ht <= 0) return false;
		const bool ecd = c.pmod & 0x80;
		uint32_t colour = 0;
		bool clear = false;
		const int stride = w >> 2;
		for (int v = 0; v < ht; v++)
			for (int u = 0; u < w; u += 4)
			{
				const uint16_t word = vram_word(base + v * stride + (u >> 2));
				for (int i = 0; i < 4; i++)
				{
					const uint32_t t = (word >> ((3 - i) * 4)) & 0xf;
					if (t == 0) { clear = true; continue; }
					if (t == 0xf && !ecd) return false;   // an end code
					if (colour && t != colour) return false;
					colour = t;
				}
			}
		return clear && colour;
	}

	void quad_prim(v1prim &h, hwv p[4], bool textured, int w, int ht, int dir)
	{
		static const int wshift[8] = { 2, 2, 1, 1, 1, 0, 0, 0 };
		const int32_t dmax_native = hw_dmax(p) & 0xfff;
		hw_corners(p);
		const int32_t dmax = n == 1 ? dmax_native : hw_dmax(p);
		h.dmax = dmax;
		h.w = w; h.ht = ht; h.dir = dir;
		h.tv0 = (dir & 2) ? (ht ? ht - 1 : 0) : 0;
		h.tv1 = (dir & 2) ? 0 : (ht ? ht - 1 : 0);
		h.stride_w = w >> wshift[h.cm];
		if (dir & 1) h.flags |= V1F_HINV;
		(void)textured;
		h.units = uint32_t(dmax + 1);
		h.line0 = int(L.lines);
		L.lines += h.units;
		L.hw_quads++;
	}

	// ---------------------------------------------------------------- 3D (vdp1_cmd3d)

	// ---------------------------------------------------------------- Lighting (gpu_vdp1.h, set_light)

	std::vector<float> lum;                   // each command's brightness at its corners A-D (64 = 1.0; 0: unlit)
	size_t cmd_i = 0;                         // the command being drawn

	// Model 1's lighting (VF1 Recomp, model1_video.cpp: lum_of), the light fixed for the list: each command's corners
	// lit by its face's normal (hard edge), or by the normals of the faces meeting there (soft), the normal turned
	// toward the eye (the game draws the faces it sees). The view points come back from the projection; any scale of
	// depth gives the same normals. Soft: the faces whose corner is at the same point (within 0.6 native dots across and
	// 2% in depth: a model's parts, head and neck, upper arm and forearm, meet at points close but not the same) and
	// whose normal is within 75 degrees of the face's own (a crease beyond that keeps its edge) are summed, each by its
	// area; without the parts' points merged their seams showed as steps of brightness across faces and shoulders
	void light_list(const vdp1_event &e)
	{
		const light &G = o.m_light;
		const size_t nc = e.cmds.size();
		lum.assign(nc * 4, 0.0f);
		struct v3 { double x = 0, y = 0, z = 0; };
		auto dot = [](v3 a, v3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; };
		auto unit = [&](v3 a) { const double l = std::sqrt(dot(a, a)); if (l > 0) { a.x /= l; a.y /= l; a.z /= l; } return a; };
		std::vector<v3> face(nc), dir(nc);
		std::vector<uint8_t> lit(nc, 0);
		struct corner { uint32_t i; float x, y, w; };
		std::vector<corner> corners;
		for (size_t i = 0; i < nc; i++)
		{
			const vdp1_cmd3d &k = e.cmds3d[i];
			if (k.valid != 1 || k.scenery || k.pad[0]) continue;
			const uint16_t ctrl = be16(vram, e.cmds[i].addr), pmod = be16(vram, e.cmds[i].addr + 4);
			const int type = ctrl & 0xf;
			if (type < 2 || type > 4 || (pmod & 0x8104)) continue;   // (not drawn from its 3D lit: Gouraud, MSB on, mesh)
			v3 P[4];
			bool good = true;
			for (int j = 0; j < 4 && good; j++)
			{
				good = k.w[j] > 0 && std::isfinite(k.w[j]) && std::isfinite(k.x[j]) && std::isfinite(k.y[j]);
				const double z = 1.0 / double(k.w[j]);
				P[j] = { (double(k.x[j]) - G.cx) * G.sx * z / G.focal, (G.cy - double(k.y[j])) * z / G.focal, z };
			}
			if (!good) continue;
			v3 n, c;   // (Newell's normal: any four corners, a triangle's D on its C; its length twice the area)
			for (int j = 0; j < 4; j++)
			{
				const v3 a = P[j], b = P[(j + 1) & 3];
				n.x += (a.y - b.y) * (a.z + b.z); n.y += (a.z - b.z) * (a.x + b.x); n.z += (a.x - b.x) * (a.y + b.y);
				c.x += a.x; c.y += a.y; c.z += a.z;
			}
			if (!(dot(n, n) > 0)) continue;
			if (dot(n, c) > 0) { n.x = -n.x; n.y = -n.y; n.z = -n.z; }
			face[i] = n;
			dir[i] = unit(n);
			lit[i] = 1;
			if (G.mode >= 2)
				for (int j = 0; j < 4; j++) corners.push_back({ uint32_t(i), k.x[j], k.y[j], k.w[j] });
		}
		// soft: the corners sorted by cells of 0.6 native dots, each looked for in its cell and the eight around it
		auto cell = [](int64_t gx, int64_t gy) { return uint64_t(uint32_t(int32_t(gx))) << 32 | uint32_t(int32_t(gy)); };
		auto cell_of = [&](float x, float y) { return cell(int64_t(std::floor(x / 0.6f)), int64_t(std::floor(y / 0.6f))); };
		std::vector<std::pair<uint64_t, uint32_t>> cells(corners.size());
		for (uint32_t m = 0; m < corners.size(); m++) cells[m] = { cell_of(corners[m].x, corners[m].y), m };
		std::sort(cells.begin(), cells.end());
		const double crease = std::cos(75.0 * 3.14159265358979 / 180.0);
		auto smooth = [&](size_t i, int j) {
			const vdp1_cmd3d &k = e.cmds3d[i];
			const float x = k.x[j], y = k.y[j], w = k.w[j];
			const int64_t cx = int64_t(std::floor(x / 0.6f)), cy = int64_t(std::floor(y / 0.6f));
			v3 sum;
			uint32_t seen[32];   // (each face once: a triangle's C and D are the same point)
			int ns = 0;
			for (int64_t gx = cx - 1; gx <= cx + 1; gx++)
				for (int64_t gy = cy - 1; gy <= cy + 1; gy++)
				{
					const uint64_t c = cell(gx, gy);
					for (auto it = std::lower_bound(cells.begin(), cells.end(), std::make_pair(c, 0u)); it != cells.end() && it->first == c; ++it)
					{
						const corner &q = corners[it->second];
						if (std::fabs(q.x - x) > 0.6f || std::fabs(q.y - y) > 0.6f || std::fabs(q.w - w) > 0.02f * w) continue;
						if (dot(dir[q.i], dir[i]) < crease || std::find(seen, seen + ns, q.i) != seen + ns) continue;
						if (ns < 32) seen[ns++] = q.i;
						sum.x += face[q.i].x; sum.y += face[q.i].y; sum.z += face[q.i].z;
					}
				}
			return sum;
		};
		const v3 L = { G.L[0], G.L[1], G.L[2] };
		for (size_t i = 0; i < nc; i++)
			if (lit[i])
				for (int j = 0; j < 4; j++)
				{
					const v3 n = G.mode >= 2 ? smooth(i, j) : face[i];
					const double b = std::min<double>(G.cap, G.ambient + G.diffuse * std::max(0.0, dot(unit(n), L)));
					lum[i * 4 + size_t(j)] = float(std::clamp(b * 64.0, 1.0, 127.0));
				}
	}
	// the command's corners' brightness, when it is lit as this primitive (h: hw_command's)
	const float *lit_corners(const v1prim &h, uint32_t hm) const
	{
		if (lum.empty() || !bpp8 || (hm & (V1H_GOURAUD | V1H_MSB_ON | V1H_MESH)) || (h.flags & V1F_SOFT_SHADOW)) return nullptr;
		const float *l = &lum[cmd_i * 4];
		return l[0] > 0 ? l : nullptr;
	}

	// a lit command its 3D can't draw (a sliver, edge-on: drawn as VDP1 does) lit all over by its corners' mean, so it
	// isn't the one unlit line in a lit model
	void lit_flat(v1prim &h, uint32_t hm) const
	{
		const float *l = lit_corners(h, hm);
		if (!l) return;
		h.flags |= V1F_LIT;
		h.pad1 = uint32_t(std::clamp(std::lround((l[0] + l[1] + l[2] + l[3]) / 4), 1l, 127l));
	}

	const vdp1_cmd3d *k3 = nullptr;           // the command's 3D, when it is to be drawn from it
	bool k3_moved = false;                    // k3 is smooth motion's (blended): not where the command's own corners are
	double p3_ox = 0.5, p3_oy = 0.5;          // a corner at (x, y) is the pixel whose centre is (x + p3_ox, y + p3_oy):
	                                          // frame.h, p3d_offsets

	// the command from its 3D as one primitive (h: its pixel state, from either path). tw, th: its texture (0: none);
	// gd: its Gouraud colours (null: none); [cx0, cx1] x [cy0, cy1]: the fine pixels it may write. False when it can't
	// be (not convex, a sliver, bad numbers): then it is drawn as VDP1 does.
	// lit: the corners' brightness (Lighting), carried as the first Gouraud plane (gd null)
	bool p3d(v1prim &h, int lx, int ly, int tw, int th, int dir, const uint16_t *gd, int cx0, int cx1, int cy0, int cy1,
		const float *lit = nullptr)
	{
		const vdp1_cmd3d &k = *k3;
		const double fn = n, d = 0.5 * fn;
		double X[4], Y[4], IW[4];
		for (int i = 0; i < 4; i++)
		{
			if (!(k.w[i] > 0) || !std::isfinite(k.w[i]) || !std::isfinite(k.x[i]) || !std::isfinite(k.y[i])) return false;
			if (std::fabs(k.x[i]) > 8192 || std::fabs(k.y[i]) > 8192) return false;
			X[i] = (double(k.x[i]) + lx + p3_ox) * fn;
			Y[i] = (double(k.y[i]) + ly + p3_oy) * fn;
			IW[i] = k.w[i];
		}
		double area = 0;
		for (int i = 0; i < 4; i++) area += X[i] * Y[(i + 1) & 3] - X[(i + 1) & 3] * Y[i];
		const double s = area >= 0 ? 1 : -1;
		// convex (corners may meet: a triangle)
		for (int i = 0; i < 4; i++)
		{
			const int a = (i + 3) & 3, b = (i + 1) & 3;
			const double cr = (X[i] - X[a]) * (Y[b] - Y[i]) - (Y[i] - Y[a]) * (X[b] - X[i]);
			if (cr * s < -1e-6 * fn * fn) return false;
		}
		// each triangle's thickness (twice its area over its longest side): under a quarter of a native pixel, its
		// planes would be guesses; the other one draws the quad (both thin: as VDP1 draws it)
		auto thin = [&](int a, int b, int c) {
			const double cr = std::fabs((X[b] - X[a]) * (Y[c] - Y[a]) - (Y[b] - Y[a]) * (X[c] - X[a]));
			const double l = std::max({ std::hypot(X[b] - X[a], Y[b] - Y[a]), std::hypot(X[c] - X[b], Y[c] - Y[b]), std::hypot(X[a] - X[c], Y[a] - Y[c]) });
			return l <= 0 || cr / l < 0.25 * fn;
		};
		const bool thin0 = thin(0, 1, 2), thin1 = thin(0, 2, 3);
		if (thin0 && thin1) return false;
		// Its edges are pushed out half a native pixel, so a sharp corner's point goes out by d / sin(half its angle):
		// a sliver's 2-degree corner by 28 native pixels, a long wisp off a face (VF Remix's chins, noses, fists:
		// docs/lighting.md). The two edges at a corner sharper than 60 degrees are pushed less, 2 sin(half its angle) of
		// the push, so that no point goes out more than a native pixel (twice the push); the other edges as before. Not
		// a ring-edge strip snapped onto the floor's outline (vdp2_draw.h snap_ring_edges, the snapped mark): its
		// 14-degree corners pushed less, its outer edge lay 0.4 to 0.6 of a line off the line it was put on
		double push[4] = { 1, 1, 1, 1 };   // (each edge's share of the push: edge i from corner i to i + 1)
		for (int i = 0; i < 4 && !(k3 && k3->snapped); i++)
		{
			int a = (i + 3) & 3, b = (i + 1) & 3;
			auto same = [&](int j, int k) { return std::fabs(X[j] - X[k]) < 1e-9 && std::fabs(Y[j] - Y[k]) < 1e-9; };
			if (same(a, i)) a = (a + 3) & 3;   // (a triangle: its corner met twice)
			if (same(b, i)) b = (b + 1) & 3;
			if (same(a, i) || same(b, i) || a == b) continue;
			const double ax = X[a] - X[i], ay = Y[a] - Y[i], bx = X[b] - X[i], by = Y[b] - Y[i];
			const double c = (ax * bx + ay * by) / (std::hypot(ax, ay) * std::hypot(bx, by));
			const double k = std::min(1.0, 2 * std::sqrt(std::max(0.0, (1 - std::clamp(c, -1.0, 1.0)) / 2)));   // 2 sin(angle / 2)
			push[i] = std::min(push[i], k);              // (the edge leaving the corner)
			push[(i + 3) & 3] = std::min(push[(i + 3) & 3], k);   // (and the one arriving: through a triangle's double
			if (same((i + 3) & 3, i)) push[(i + 2) & 3] = std::min(push[(i + 2) & 3], k);   // corner, the one before)
		}
		// the rows and columns it may draw
		double x0 = X[0], x1 = X[0], y0 = Y[0], y1 = Y[0];
		for (int i = 1; i < 4; i++) { x0 = std::min(x0, X[i]); x1 = std::max(x1, X[i]); y0 = std::min(y0, Y[i]); y1 = std::max(y1, Y[i]); }
		const int rs = std::max(cy0, int(std::ceil(y0 - d - 0.5))), re = std::min(cy1, int(std::floor(y1 + d - 0.5)));
		const int cs = std::max(cx0, int(std::ceil(x0 - d - 0.5))), ce = std::min(cx1, int(std::floor(x1 + d - 0.5)));
		h.kind = V1K_P3D;
		h.units = 0;
		if (rs > re || cs > ce) return true;   // (nothing of it in the clip)
		const double ox = X[0], oy = Y[0];
		for (int i = 0; i < 4; i++) { X[i] -= ox; Y[i] -= oy; }
		v1p3d R{};
		R.ox = float(ox); R.oy = float(oy); R.x0 = float(cs); R.x1 = float(ce);
		for (int i = 0; i < 4; i++)
		{
			const int b = (i + 1) & 3;
			const double ex = X[b] - X[i], ey = Y[b] - Y[i], len = std::hypot(ex, ey);
			if (len < 1e-9) { R.ex[i] = 0; R.ey[i] = 0; R.e0[i] = 1; continue; }
			R.ex[i] = float(-s * ey / len);
			R.ey[i] = float(s * ex / len);
			R.e0[i] = float(s * (ey * X[i] - ex * Y[i]) / len + d * push[i]);
		}
		if (thin0) { R.dx = 0; R.dy = 0; R.d0 = -1; }
		else if (thin1) { R.dx = 0; R.dy = 0; R.d0 = 1; }
		else
		{
			const double sb = (X[2] * Y[1] - Y[2] * X[1]) >= 0 ? 1 : -1;   // B's side of A-C
			R.dx = float(-Y[2] * sb); R.dy = float(X[2] * sb); R.d0 = 0;
		}
		// texel coordinates at the corners: a corner's pixel takes its texel's centre (A texel 0, B texel tw - 1)
		double U[4] = {}, V[4] = {};
		if (tw > 0 && th > 0)
		{
			const double ul = (dir & 1) ? tw - 0.5 : 0.5, ur = (dir & 1) ? 0.5 : tw - 0.5;
			const double vt = (dir & 2) ? th - 0.5 : 0.5, vb = (dir & 2) ? 0.5 : th - 0.5;
			U[0] = U[3] = ul; U[1] = U[2] = ur;
			V[0] = V[1] = vt; V[2] = V[3] = vb;
		}
		double G[3][4] = {};
		if (gd)
			for (int i = 0; i < 4; i++)
				for (int c = 0; c < 3; c++) G[c][i] = (gd[i] >> (5 * c)) & 0x1f;
		else if (lit)
			for (int i = 0; i < 4; i++) G[0][i] = lit[i];
		static const int tri[2][3] = { { 0, 1, 2 }, { 0, 2, 3 } };
		for (int t = 0; t < 2; t++)
		{
			const int a = tri[t][0], b = tri[t][1], c = tri[t][2];
			const double det = (X[b] - X[a]) * (Y[c] - Y[a]) - (X[c] - X[a]) * (Y[b] - Y[a]);
			if (std::fabs(det) < 1e-12) continue;   // (thin: never chosen)
			for (int q = 0; q < 6; q++)
			{
				auto val = [&](int i) {
					switch (q)
					{
					case 0: return IW[i];
					case 1: return U[i] * IW[i];
					case 2: return V[i] * IW[i];
					default: return G[q - 3][i] * IW[i];
					}
				};
				const double fa = val(a), fb = val(b), fc = val(c);
				const double gx = ((fb - fa) * (Y[c] - Y[a]) - (fc - fa) * (Y[b] - Y[a])) / det;
				const double gy = ((fc - fa) * (X[b] - X[a]) - (fb - fa) * (X[c] - X[a])) / det;
				float *o = &R.q[t * 18 + q * 3];
				o[0] = float(gx); o[1] = float(gy); o[2] = float(fa - gx * X[a] - gy * Y[a]);
			}
		}
		h.first_row = rs;
		h.units = uint32_t(re - rs + 1);
		h.lanes = uint32_t((ce - cs) / V1_LANE + 1);
		h.line0 = int(L.p3d.size());
		h.dir = dir;
		L.p3d.push_back(R);
		return true;
	}

	// MAME's path: a sprite or polygon from its 3D (false: as vdp1_draw draws it)
	bool mame_3d(int type)
	{
		const bool textured = type <= 3;
		int tw = 0, th = 0;
		if (textured)
		{
			tw = ((c.size >> 8) & 0x3f) * 8;
			th = c.size & 0xff;
			if (!tw || !th) return false;
		}
		uint16_t gd[4];
		if (c.pmod & 4) for (int i = 0; i < 4; i++) gd[i] = be16(vram, uint32_t(c.grda) * 8 + uint32_t(i) * 2);
		begin(V1K_P3D);
		cur.pattern = uint32_t(c.srca) * 8;
		cur.xsize = tw; cur.ysize = th;
		const int cx0 = std::max(clip.min_x, -int(L.p.xoff)), cx1 = std::min({ clip.max_x, stride - int(L.p.xoff) - 1, L.p.xlim - 1 });
		const int cy0 = std::max(clip.min_y, 0), cy1 = std::min(clip.max_y, lines - 1);
		if (!p3d(cur, local_x, local_y, tw, th, (c.ctrl >> 4) & 3, (c.pmod & 4) ? gd : nullptr, cx0, cx1, cy0, cy1)) return false;
		if (textured && !(c.pmod & 0x80) && !q.end_code_skips_texel) cur.flags |= V1F_CUTS;
		if (cur.units)
		{
			cur.unit0 = L.units;
			L.units += cur.units;
			L.prims.push_back(cur);
		}
		return true;
	}

	// the hardware's path: h as hw_command set it up (clips, mode, colours, texture)
	bool hw_3d(v1prim &h, uint32_t hm, bool textured, int w, int ht, int dir, const uint16_t clut[16], int32_t lx, int32_t ly)
	{
		static const int wshift[8] = { 2, 2, 1, 1, 1, 0, 0, 0 };
		if (textured && (!w || !ht)) return false;
		int cx0 = std::max(h.clip_x0, -int(L.p.xoff)), cx1 = std::min(h.clip_x1, stride - int(L.p.xoff) - 1);
		int cy0 = std::max(h.clip_y0, 0), cy1 = std::min(h.clip_y1, lines - 1);
		if ((hm & V1H_USER_EN) && !(hm & V1H_USER_OUTSIDE))
		{
			cx0 = std::max(cx0, h.user_x0); cx1 = std::min(cx1, h.user_x1);
			cy0 = std::max(cy0, h.user_y0); cy1 = std::min(cy1, h.user_y1);
		}
		uint16_t gd[4];
		if (hm & V1H_GOURAUD) for (int i = 0; i < 4; i++) gd[i] = vram_word(int32_t(c.grda) * 4 + i);
		const float *lit = lit_corners(h, hm);
		if (!p3d(h, lx, ly, textured ? w : 0, textured ? ht : 0, dir, (hm & V1H_GOURAUD) ? gd : nullptr, cx0, cx1, cy0, cy1, lit)) return false;
		if (lit) h.flags |= V1F_LIT;
		h.hmode = hm;
		for (int i = 0; i < 8; i++) h.clut[i] = uint32_t(clut[i * 2]) | uint32_t(clut[i * 2 + 1]) << 16;
		h.w = w; h.ht = ht;
		h.stride_w = w >> wshift[h.cm];
		if (textured) h.flags |= V1F_TEXTURED;
		if (dir & 1) h.flags |= V1F_HINV;
		if (textured && !(hm & V1H_ECD)) h.flags |= V1F_CUTS;
		// the blends VDP2's post pass does: across texel edges (anti-aliased nearest; above 1x, where texels are
		// bigger than dots) and across the outer edges (not shadows, not meshes: those keep their hard edges)
		const bool plain = !(hm & (V1H_MSB_ON | V1H_MESH));
		if (o.m_sharp && textured && n > 1 && plain) h.flags |= V1F_SHARP;
		// (and a ring-edge strip snapped onto the floor's outline always: past the floor's corner its outer edge is the
		// ring's edge, smooth as the floor's own beside it, vdp2.comp rot_cov)
		if ((o.m_edge || (k3 && k3->snapped)) && plain) h.flags |= V1F_EDGE;
		if (h.units)
		{
			h.unit0 = L.units;
			L.units += h.units;
			L.prims.push_back(h);
		}
		return true;
	}

	// where the game's corners sit in their pixels, each axis (frame.h, p3d_offsets); at 1x as before (one offset for
	// both: rounded 0.5 or truncated 0, from the mean of both axes' words less 3D)
	void p3d_offset(const vdp1_event &e)
	{
		if (n > 1) { p3d_offsets(e, p3_ox, p3_oy); return; }
		double sum = 0;
		int count = 0;
		for (size_t i = 0; i < e.cmds.size(); i++)
		{
			const vdp1_cmd3d &k = e.cmds3d[i];
			if (k.valid != 1) continue;
			command_at(e.cmds[i].addr);
			const int type = c.ctrl & 0xf;
			if (type < 2 || type > 4) continue;
			const uint16_t xs[4] = { c.xa, c.xb, c.xc, c.xd }, ys[4] = { c.ya, c.yb, c.yc, c.yd };
			for (int j = 0; j < 4; j++)
			{
				const double dx = int16_t(xs[j]) - double(k.x[j]), dy = int16_t(ys[j]) - double(k.y[j]);
				if (std::fabs(dx) < 2 && std::fabs(dy) < 2) { sum += dx + dy; count += 2; }
			}
		}
		p3_ox = p3_oy = count && sum / count < -0.25 ? 0.0 : 0.5;
	}

	// is the command's 3D what its own corners say (to a pixel or so)? (sprites: no corners to compare)
	bool p3d_agrees(int type) const
	{
		if (type < 2 || k3->snapped) return true;
		const uint16_t xs[4] = { c.xa, c.xb, c.xc, c.xd }, ys[4] = { c.ya, c.yb, c.yc, c.yd };
		for (int j = 0; j < 4; j++)
			if (std::fabs(int16_t(xs[j]) - double(k3->x[j])) > 2 || std::fabs(int16_t(ys[j]) - double(k3->y[j])) > 2) return false;
		return true;
	}

	// ---------------------------------------------------------------- the list (vdp1_draw's raster::run)

	// own: the event whose 3D the command words are checked against (e itself, or the one e's 3D was blended from)
	void run(const vdp1_event &e, const vdp1_event &own)
	{
		vram = e.vram->data();
		const bool with_3d = o.m_3d && e.cmds3d.size() == e.cmds.size();
		if (with_3d) p3d_offset(own);
		lum.clear();
		if (with_3d && o.m_light.mode > 0 && L.hw && n > 1 && bpp8) light_list(e);
		for (size_t ci = 0; ci < e.cmds.size(); ci++)
		{
			const vdp1_cmd &k = e.cmds[ci];
			cmd_i = ci;
			command_at(k.addr);
			local_x = k.local_x;
			local_y = k.local_y;
			const int type = c.ctrl & 0xf;
			if (o.m_hide_thrown && type >= 2 && type <= 4 && thrown()) continue;   // (gpu_vdp1.h: set_hide_thrown)
			// (and one with a corner past the camera, which the game's projection mirrors: frame.h, valid 2)
			if (o.m_hide_thrown && with_3d && e.cmds3d[ci].valid == 2) continue;
			k3 = with_3d && e.cmds3d[ci].valid == 1 && type <= 4 ? &own.cmds3d[ci] : nullptr;
			if (k3 && !p3d_agrees(type)) k3 = nullptr;
			if (k3) k3 = &e.cmds3d[ci];
			k3_moved = k3 && (std::memcmp(k3->x, own.cmds3d[ci].x, sizeof k3->x) || std::memcmp(k3->y, own.cmds3d[ci].y, sizeof k3->y));
			if (k3_moved && k3->pad[0]) continue;   // (smooth motion's in-between: a face just turned toward the camera, edge-on: gpu_render.cpp's blend)
			if (!q.quad_edge_walk)
			{
				if (type <= 7) hw_command(k);
				continue;
			}
			clip = { 0, int(uint16_t(k.sys_x1)), 0, int(uint16_t(k.sys_y1)) };
			widen(clip);
			user_outside = false;
			user_fine = {};
			if (c.pmod & 0x400)
			{
				rect user = { int(uint16_t(k.user_x0)), int(uint16_t(k.user_x1)), int(uint16_t(k.user_y0)), int(uint16_t(k.user_y1)) };
				widen(user);
				if (q.user_clip_replaces_system) clip = user;
				else if (c.pmod & 0x200) { user_outside = true; user_fine = { user.min_x * n, user.max_x * n + wide, user.min_y * n, user.max_y * n + wide }; }
				else clip = { std::max(user.min_x, clip.min_x), std::min(user.max_x, clip.max_x), std::max(user.min_y, clip.min_y), std::min(user.max_y, clip.max_y) };
			}
			clip = { clip.min_x * n, clip.max_x * n + wide, clip.min_y * n, clip.max_y * n + wide };
			ispoly = type >= 4;
			plain_poly = ispoly && !(c.pmod & 0x100) && (c.pmod & 0x80) && !(c.pmod & 7) && !(c.pmod & 0x8000) && !user_outside &&
					(q.vdp1_8bpp_as_16bpp || !bpp8);
			if (k3 && mame_3d(type)) continue;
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

	// does a primitive's pixel read the framebuffer (and so need everything before it drawn first)?
	bool reads(const v1prim &p) const
	{
		if (L.hw)
		{
			if (bpp8) return p.hmode & V1H_MSB_ON;
			return p.hmode & (V1H_MSB_ON | V1H_HALF_BG);
		}
		if (p.flags & V1F_PLAIN_POLY) return false;
		if (bpp8 && !q.vdp1_8bpp_as_16bpp) return p.pmod & 0x8000;
		if ((p.pmod & 0x8000) && !q.msb_on_writes_colour) return true;
		return (p.pmod & 3) == 1 || (p.pmod & 3) == 3;
	}
	// does one of its units write a framebuffer word another of its units writes too?
	bool self_overlaps(const v1prim &p) const
	{
		if (p.kind == V1K_P3D) return false;   // (its rows are its own, inside the framebuffer)
		if (L.hw) return p.kind == V1K_HWQUAD || p.brush > 1;
		// MAME rows: only through the line table's wrap below the framebuffer, or a span past the line's end
		int last = 0;
		if (p.kind == V1K_SPRITE) last = p.spr_y0 + int(p.units) - 1;
		else for (int i = p.seg0; i < p.seg0 + p.nseg; i++) last = std::max(last, L.segs[size_t(i)].y0 + L.segs[size_t(i)].rows - 1);
		return last >= lines || p.clip_x0 < -L.p.xoff || p.clip_x1 + L.p.xoff >= stride;
	}

	// a primitive's threads (the hardware path's 3D rows: a lane of columns each)
	uint32_t threads_of(const v1prim &p) const { return p.units * (L.hw && p.kind == V1K_P3D ? std::max(p.lanes, 1u) : 1u); }

	// consecutive primitives in one dispatch, up to the serial numbers' room; a primitive that reads the framebuffer
	// (or overwrites its own pixels with new colours) alone
	void groups()
	{
		group g;
		bool open = false, solid = false;   // solid: the open group has a primitive that isn't a Shadows Smooth disc
		for (uint32_t i = 0; i < L.prims.size(); i++)
		{
			const v1prim &p = L.prims[i];
			const bool r = reads(p);
			// Shadows Smooth: a disc reads whether a pixel was drawn before it (gpu_shared.h), so a run of discs after
			// other primitives starts a dispatch of its own (the games draw them first: usually none)
			const bool soft = p.flags & V1F_SOFT_SHADOW;
			if (soft && open && solid) { L.groups.push_back(g); open = false; }
			// hardware lines with a Gouraud brush overwrite their own pixels with new colours: in order
			const bool ordered = L.hw && p.kind == V1K_HWLINE && p.brush > 1 && (p.hmode & V1H_GOURAUD);
			if (r || ordered)
			{
				if (open) { L.groups.push_back(g); open = false; }
				group s;
				s.prim0 = i; s.prim1 = i + 1; s.unit0 = p.unit0; s.units = p.units;
				s.thread0 = p.thread0; s.threads = threads_of(p);
				s.reads = r;
				s.serial = ordered || self_overlaps(p);
				L.groups.push_back(s);
				continue;
			}
			if (open && g.units + p.units > 0xfff0) { L.groups.push_back(g); open = false; }
			if (!open) { g = group{}; g.prim0 = i; g.unit0 = p.unit0; g.thread0 = p.thread0; open = true; solid = false; }
			solid = solid || !soft;
			g.prim1 = i + 1;
			g.units += p.units;
			g.threads += threads_of(p);
		}
		if (open) L.groups.push_back(g);
	}
};

bool gpu_vdp1::build(const vdp1_event &e, const mame_quirks &q, list &out, const vdp1_event *as_3d)
{
	out = list{};
	if (!e.vram || e.vram->size() < size_t(vram_size)) return false;
	const int n = m_scale;
	const int fb_mode = e.fb_mode == 0xff ? 0 : e.fb_mode, die = e.double_interlace == 0xff ? 0 : e.double_interlace;
	const int width = native_width(fb_mode), height = native_height(fb_mode, die);
	for (const vdp1_cmd &k : e.cmds)
	{
		const uint16_t pmod = be16(e.vram->data(), k.addr + 4);
		if ((e.vram->data()[k.addr + 1] & 0x0f) == 0 && (pmod & 0x38) == 0x30) note("VDP1 sprite colour mode 6 (MAME draws random pixels)");
	}
	builder b(*this, q, out);
	b.n = n;
	b.wide = n - 1;
	b.stride = (width + m_cap) * n;
	b.wide_l = m_wide_l;
	b.wide_r = m_wide_r;
	b.edge_x = m_edge_x;
	b.lines = height * n;
	b.bpp8 = e.tvmr & 1;
	b.eos = e.fbcr & 0x10;
	out.hw = !q.quad_edge_walk;
	out.fb = e.fb & 1;
	out.p.n = n;
	out.p.wide = n - 1;
	out.p.stride = b.stride;
	out.p.lines = b.lines;
	out.p.xlim = 1024 * n;
	out.p.ylim = 512 * n;
	out.p.bpp8 = b.bpp8;
	out.p.eos = b.eos;
	out.p.quirks = gpu_quirk_bits(q);
	out.p.xoff = m_cap * n;
	out.p.cap = m_cap;
	out.p.hw = out.hw ? 1 : 0;
	b.run(e, as_3d && as_3d->cmds3d.size() == e.cmds3d.size() ? *as_3d : e);
	// the 3D primitives' end-code cuts, a texture row each, numbered in primitive order (every primitive holds the count
	// so far, so the cut pass finds a row's primitive by binary search)
	uint32_t threads = 0;
	for (v1prim &p : out.prims)
	{
		p.thread0 = threads;
		threads += b.threads_of(p);
		p.cut0 = int(out.cut_rows);
		if (p.kind == V1K_P3D && (p.flags & V1F_CUTS)) out.cut_rows += uint32_t(out.hw ? p.ht : p.ysize);
	}
	b.groups();
	return !out.prims.empty();
}

void gpu_vdp1::erase(const vdp1_event &e, const mame_quirks &q, v1erase &out) const
{
	const int n = m_scale;
	const int tvm = e.tvmr & 7, die = e.double_interlace == 0xff ? 0 : e.double_interlace + 1;
	const int unit = (tvm & 1) ? 16 : 8;
	out = v1erase{};
	out.sx = ((e.ewlr & 0x7e00) >> 9) * unit * n;
	out.sy = (e.ewlr & 0x1ff) * die * n;
	out.ex = ((e.ewrr & 0xfe00) >> 9) * unit * n;
	out.ey = ((e.ewrr & 0x1ff) + 1) * die * n;
	out.wrap_x = ((tvm & 1) ? 1024 : 512) * n;
	// widescreen: a rectangle reaching x 0 or the 4:3 right edge reaches the margin too
	if (m_wide_l || m_wide_r)
	{
		if (out.sx <= 0) out.sx = -m_wide_l * n;
		if (out.ex >= (m_edge_x + 1) * n) out.ex += m_wide_r * n;
	}
	out.xoff = m_cap * n;
	out.cap = m_cap;
	out.stride = out.wrap_x + out.xoff;
	out.wrap_y = 512 * n;
	out.n = n;
	out.split = (tvm & 1) && !q.vdp1_8bpp_as_16bpp;
	out.ewdr = e.ewdr;
	out.mode = 0;
}

} // namespace stv

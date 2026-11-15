// VDP1's two framebuffers, redrawn from the operations a frame packet carries (video/frame.h): erases, buffer swaps
// and command lists. Two ways of drawing, chosen by mame_quirks:
//  - MAME 0.289's saturn_v.cpp (LGPL, read as documentation; this code is ours), quad_edge_walk on: its quad walk
//    with 16.16 edges and whole-line steps, its texel and Gouraud stepping (shading advances only on pixels actually
//    drawn, and its per-line table keeps values from earlier commands), its clipping, colour modes, end codes, mesh,
//    shadow, half-luminance and half-transparency. The other VDP1 flags switch single MAME behaviours inside this walk.
//  - the hardware's, quad_edge_walk off (Sega's VDP1 manual and Mednafen's VDP1 as documentation): every quad drawn
//    as lines from edge to edge, lines with their anti-aliasing pixel, texels / Gouraud / end codes / high-speed
//    shrink stepped along each line, pre-clipping and early line termination, 8-bit framebuffer bytes. See the
//    "hardware's drawing" part of vdp1_draw.cpp.
//
// At scale N the framebuffers are N times finer both ways. MAME's walk: a vertex at native (x, y) goes to (N*x, N*y);
// the same walk then runs on the fine grid, and each span and the last line are widened by N-1 fine pixels to the
// right and below, so a primitive covers exactly the native pixels MAME's inclusive spans cover, while its edges and
// texel steps are computed per fine pixel. The hardware's: vertices go to their native pixels' outer corners and the
// line machinery runs on the fine grid (see vdp1_draw.cpp). Clip rectangles and erase areas are scaled the same way.
// At scale 1 both are exact.
#pragma once
#include "frame.h"
#include "mame_quirks.h"
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace stv {

class workers;

class vdp1_draw
{
public:
	vdp1_draw() { set_scale(1); }
	void set_scale(int n);                     // clears both framebuffers
	int scale() const { return m_scale; }

	// widescreen. set_margin: room for `cap` native pixels left of x 0 in each framebuffer line (clears both
	// framebuffers; 0 for 4:3). set_widen: for the packets that follow, clip rectangles and erase areas that reach x 0
	// move out to -left, and those that reach edge_x (the 4:3 picture's last framebuffer column) move out by right.
	void set_margin(int cap) { m_cap = std::max(cap, 0); set_scale(m_scale); }
	void set_widen(int left, int right, int edge_x) { m_wide_l = std::min(left, m_cap); m_wide_r = right; m_edge_x = edge_x; }
	int margin() const { return m_cap; }

	void apply(const vdp1_event &e, workers &pool);

	// the start of fine line fy of framebuffer `which`, as VDP2 reads it while VDP1's framebuffer mode is fb_mode / die;
	// x 0 is margin() * scale() further in
	// (a line past the framebuffer's height reads line 0, as MAME's line table does; reading past the line's width
	// runs into the next line)
	const uint16_t *line(int which, int fb_mode, int die, int fy) const;

	mame_quirks quirks;                        // on: MAME's behaviour (scale 1 is checked against MAME)
	std::vector<std::string> unported;
	void note(const std::string &what);

	// for timing reports
	uint64_t commands = 0;

private:
	struct shade_line { int32_t x[2] = {}, b[2] = {}, g[2] = {}, r[2] = {}, db = 0, dg = 0, dr = 0; };
	struct raster;
	friend struct raster;

	static int native_width(int fb_mode) { return fb_mode == 1 ? 1024 : 512; }
	static int native_height(int fb_mode, int die) { return (fb_mode == 3 ? 512 : 256) << (die ? 1 : 0); }
	void erase(const vdp1_event &e);
	void draw(const vdp1_event &e, workers &pool);

	int m_scale = 1;
	int m_cap = 0, m_wide_l = 0, m_wide_r = 0, m_edge_x = 0;
	std::vector<uint16_t> m_fb[2];
	std::vector<shade_line> m_shade;           // MAME's per-line Gouraud table (512 lines, times the scale)
};

} // namespace stv

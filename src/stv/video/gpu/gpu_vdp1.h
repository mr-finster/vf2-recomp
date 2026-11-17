// The GPU renderer's CPU half of VDP1: each command list of a frame packet turned into primitives for the shaders
// (gpu_shared.h). It walks the list as vdp1_draw does (video/vdp1_draw.cpp: the same command decoding, clipping,
// vertex arithmetic and, for MAME's path, the same quad walk) but stops short of the pixels: a MAME primitive is the
// rows its quad walk would draw, as a few runs of rows between two edges (v1seg); a hardware primitive is the quad's
// corners and texture setup, its lines stepped out on the GPU (hw_quad's edge steppers). Ours.
//
// Units (a MAME row, a hardware line) are numbered in the order vdp1_draw draws them, which is the order the
// framebuffer serial numbers keep (gpu_shared.h); MAME's walk can draw a row twice (it steps back up a line between
// two edges), the later unit winning as on the CPU. Commands whose pixels read the framebuffer (shadow,
// half-transparency, MSB on) are put in a dispatch of their own, after everything before them and before everything
// after; the hardware's ones run on one thread in order, since a quad's own lines overlap. A MAME list that uses
// Gouraud is drawn a thread a row instead, every command in order, MAME's per-row table carried along on the GPU
// (vdp1_draw keeps it from command to command and list to list, stepped by each pixel drawn).
//
// Widescreen as vdp1_draw: lines with a margin left of x 0, clips and erases at the 4:3 edges widened.
//
// With 3D on (set_3d), a sprite or polygon whose 3D the packet carries (vdp1_cmd3d) is one primitive of its own kind
// on either path: a fine row a unit, each pixel inside its unrounded corners (edges pushed out half a native pixel, as
// VDP1 draws edge pixels whole) taking its texel and Gouraud colour perspective-correctly from one of its two
// triangles; the pixel itself as its path writes it (colour modes, transparency, mesh, shadow, half-transparency,
// clips). End codes cut a texture row where VDP1 would stop the line, found by a pass of their own.
//
// Lighting (set_light): each lit 3D command's brightness at its corners, from the normals its 3D gives, carried across
// it as one more plane and written beside the pixel (gpu_shared.h, V1F_LIT); VDP2 multiplies the dot's colour by it.
#pragma once
#include "../frame.h"
#include "../mame_quirks.h"
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace stv::gpu {
using uint = uint32_t;
#include "gpu_shared.h"
} // namespace stv::gpu

namespace stv {

uint32_t gpu_quirk_bits(const mame_quirks &q);

class gpu_vdp1
{
public:
	struct group
	{
		uint32_t prim0 = 0, prim1 = 0, unit0 = 0, units = 0;
		uint32_t thread0 = 0, threads = 0;    // hardware path: its threads (a 3D row's lanes each one)
		bool serial = false;                  // one thread, every unit in order
		bool reads = false;                   // its pixels read the framebuffer (its own dispatch)
	};
	struct list
	{
		bool hw = false;                      // the hardware's path (quad_edge_walk off)
		bool rows = false;                    // MAME's path with Gouraud: drawn a thread a row (MAME's table, in order)
		int fb = 0;
		gpu::v1params p{};                    // n .. eos and quirks filled; the rest per group
		std::vector<gpu::v1prim> prims;
		std::vector<gpu::v1seg> segs;
		std::vector<gpu::v1shade> shade;
		std::vector<gpu::v1p3d> p3d;          // the 3D primitives' records
		uint32_t units = 0, lines = 0;        // all units; hardware quads' line records
		uint32_t cut_rows = 0;                // 3D: texture rows whose end codes the cut pass finds
		uint32_t hw_quads = 0;                // primitives needing the edge pass
		std::vector<group> groups;
		int64_t bbox_x0 = 0, bbox_x1 = 0;     // (for statistics)
	};

	void set_scale(int n);
	int scale() const { return m_scale; }
	// widescreen, as vdp1_draw's: room for `cap` native pixels left of x 0 in each framebuffer line, and for the
	// packets that follow, clips and erases reaching x 0 or edge_x (the 4:3 picture's last column) moved out
	void set_margin(int cap) { m_cap = std::max(cap, 0); }
	void set_widen(int left, int right, int edge_x) { m_wide_l = std::min(left, m_cap); m_wide_r = right; m_edge_x = edge_x; }
	int margin() const { return m_cap; }
	// commands whose 3D is known (vdp1_event::cmds3d, valid) drawn from it: unrounded corners, perspective-correct
	// texture and Gouraud. Off: every command as VDP1 draws it, from its own words.
	void set_3d(bool on) { m_3d = on; }
	bool use_3d() const { return m_3d; }
	// 3D commands' texel edges anti-aliased (V1F_SHARP), where the pixel is the texel's own colour-bank word
	void set_sharp(bool on) { m_sharp = on; }
	// 3D commands' outer edges anti-aliased (V1F_EDGE)
	void set_edge_aa(bool on) { m_edge = on; }
	// Shadows Smooth (V1F_SOFT_SHADOW, gpu_shared.h): the games' shadow discs marked, above 1x, on the hardware's path
	void set_smooth_shadows(bool on) { m_soft_shadow = on; }
	// a distorted sprite or polygon with one corner thrown far off the other three left out (gpu_render.h, set_hide_thrown)
	void set_hide_thrown(bool on) { m_hide_thrown = on; }
	// Lighting (gpu_render.h, set_lighting): the light the lists built next are lit by. mode 0 off, 1 hard edge (a
	// polygon's own normal, one shade), 2 soft (normals averaged over the corners polygons share, blended across). L:
	// toward the light in the 3D's view space (x right, y up, z into the screen), its length kept (a pulse); a face's
	// brightness is ambient + diffuse * max(0, N.L), at most cap. The projection: a view point (x, y, z) is at screen
	// (cx + x * focal / (sx * z), cy - y * focal / z) in the commands' own coordinates (VF Remix's: docs/vertex3d.md).
	// Lit: the hardware's path above 1x, an 8-bit framebuffer, 3D commands drawn from their 3D (not Gouraud, MSB on,
	// meshes, Shadows Smooth's discs or the stage's own models: vdp1_cmd3d::scenery)
	struct light
	{
		int mode = 0;
		float L[3] = {}, ambient = 0, diffuse = 0, cap = 0;
		float cx = 351, cy = 27, sx = 0.5f, focal = 849.4911f;
	};
	void set_light(const light &l) { m_light = l; }
	const light &lighting() const { return m_light; }
	// one draw event of a packet as primitives; false: nothing to draw. as_3d: the event e's 3D was blended from (smooth
	// motion): its own 3D is what is checked against the command words, e's is drawn
	bool build(const vdp1_event &e, const mame_quirks &q, list &out, const vdp1_event *as_3d = nullptr);
	// an erase event as the erase pass's parameters (vdp1_clear_framebuffer's rectangle)
	void erase(const vdp1_event &e, const mame_quirks &q, gpu::v1erase &out) const;
	// framebuffer cells (as vdp1_draw allocates them)
	size_t cells() const;

	std::vector<std::string> unported;
	void note(const std::string &what);

	struct shade_line { int32_t x[2] = {}, b[2] = {}, g[2] = {}, r[2] = {}, db = 0, dg = 0, dr = 0; };

private:
	struct builder;
	int m_scale = 1;
	int m_cap = 0, m_wide_l = 0, m_wide_r = 0, m_edge_x = 0;
	bool m_3d = false, m_sharp = false, m_edge = false, m_soft_shadow = false, m_hide_thrown = false;
	light m_light;
	std::vector<shade_line> m_shade;          // MAME's per-line Gouraud table, as each command's shading sets it (the
	                                          // drawing's steps along it are the GPU's: its own copy of the table)
};

} // namespace stv

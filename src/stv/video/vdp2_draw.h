// VDP2's picture from a frame packet's registers, VRAM and CRAM (video/frame.h) and VDP1's displayed framebuffer:
// the back screen, NBG0-3, RBG0 (and RBG1 through NBG0's slot), the sprite layer, priorities, colour calculation,
// colour offset, windows, line scroll and the rotation coefficient table. Two compositions, chosen by mame_quirks:
//  - painter_order on: as MAME 0.289's saturn_v.cpp composes them (LGPL, read as documentation; this code is ours):
//    the layers painted back to front for priorities 1-7, each one blending with what is already painted, a line at a
//    time.
//  - painter_order off: the hardware's per-dot mixer (Sega's VDP2 manual; Mednafen's VDP2 renderer as documentation):
//    each layer gives a line of dots carrying colour, priority (with special priority), colour calculation ratio and
//    flags; per dot the top layer is chosen, colour calculation mixes it with the one below (or the line colour, or
//    the extended average), then colour offset and shadow. See mix_line in vdp2_draw.cpp.
// The other VDP2 flags switch single MAME behaviours (tile-by-tile zoom, the rotation plane cache, ...) in either.
//
// At scale 1 with nbg_tile_by_tile every layer is walked MAME's way (zoomed NBGs tile by tile, the rotation plane
// through its 16.16 per-line arithmetic). At scale N each fine pixel takes its own sample at native position
// (x / N, y / N): scrolled and zoomed NBGs from one continuous 16.16 coordinate (fractional scroll included), the
// rotation plane from the same arithmetic run at fractional line and dot counts (coefficients interpolated between
// table entries), fixed layers by nearest pixel, sprites from VDP1's fine framebuffer. Windows stay on native pixels.
//
// Widescreen (aspect wider than 4:3): the picture is widened symmetrically, extra = round(width * aspect / (4/3)) -
// width native dots split left and right. Layers are drawn past the 4:3 edges (scroll maps wrapping as on the
// hardware, rotation planes by the same per-dot arithmetic, sprites from VDP1's framebuffer margins, the back screen
// extended); window edges at a 4:3 edge move to the new edge; HUD layers stay in the 4:3 middle.
#pragma once
#include "frame.h"
#include "mame_quirks.h"
#include <cstdint>
#include <string>
#include <vector>

namespace stv {

class vdp1_draw;
class workers;

class vdp2_draw
{
public:
	// compose the picture at vdp1's scale; w and h get the picture's size in fine pixels
	void compose(const frame_packet &p, const vdp1_draw &v1, workers &pool, std::vector<uint32_t> &pic, int &w, int &h);

	mame_quirks quirks;                        // on: MAME's behaviour (scale 1 is checked against MAME)
	// widescreen: the picture's shape (4:3 = as the arcade), and which NBGs (bit k = NBGk) stay in the 4:3 middle
	// as HUDs; -1: those fixed to the screen across (no horizontal scroll or line scroll)
	double aspect = 4.0 / 3.0;
	int hud_layers = -1;
	// widescreen wings beside full-screen kept panels (see vdp2_draw.cpp, "widescreen wings"): -1 off, 0 flat edge
	// colour, 1 brushed, 2 brushed with shading toward the outer edge (the default), 3 soft noise with shading
	int wing_variant = 2;
	std::vector<std::string> unported;
	void note(const std::string &what);

private:
	struct frame;
	std::vector<uint8_t> m_vram = std::vector<uint8_t>(0x100000), m_cram = std::vector<uint8_t>(0x1000);
	// the pre-drawn rotation planes (parameters A and B), and what MAME's cache of them keys on (see mame_quirks:
	// roz_plane_cache): the layer setup, and the VRAM ranges (dwords) of the map and characters it drew from
	struct plane_cache
	{
		std::vector<uint32_t> plane;
		std::vector<int32_t> key;
		uint32_t map_lo = 0, map_hi = 0, tile_lo = 0, tile_hi = 0;
		bool dirty = true;
	};
	plane_cache m_plane[2];
	// widescreen wings: the procedural texture for the current picture shape, and what it was made for
	std::vector<float> m_wing_tex;
	std::vector<int> m_wing_key;
	std::vector<uint8_t> m_prev_vram = std::vector<uint8_t>(0x100000);
};

} // namespace stv

// The GPU renderer's CPU half of VDP2: a frame packet's registers decoded into the layer records the compose shader
// reads (gpu_shared.h), and the work that is per line rather than per dot done here: line scroll and zoom, MAME's tile
// walk per line, the windows' spans, the back screen and line colour, each rotation parameter's per-line state
// (coefficients read per line included), and the palette with its colour offset copies. The decoding is
// vdp2_draw.cpp's (its frame struct: nbg, rotation, rotation_table, sprites, scrolls, rot_begin, palette ...), the
// same code with its results recorded instead of drawn. Ours.
//
// The rotation planes MAME pre-draws and caches (mame_quirks: roz_plane_cache) are kept here the same way: which
// planes need drawing again this frame is worked out from the VRAM ranges they were drawn from, and the GPU draws
// them (the shader's K_PLANE).
#pragma once
#include "gpu_vdp1.h"
#include <cstdint>
#include <string>
#include <vector>

namespace stv {

class gpu_vdp2
{
public:
	struct plane_job { int rot = 0, word0 = 0, prx = 0, pry = 0; };
	struct frame_data
	{
		gpu::v2frame f{};
		std::vector<int32_t> lines;           // per-line tables
		std::vector<uint32_t> pens;           // 2048 * 3 colours (bit 24 of the first 2048: the CRAM entry's MSB)
		std::vector<uint32_t> data;           // VRAM (0x20000 words), CRAM (0x400), registers (0x100, one a word)
		std::vector<plane_job> planes;        // planes to draw before composing
		const std::vector<float> *wing_tex = nullptr;   // the wings' texture (when F.nhud), and whether it changed
		bool wing_tex_new = false;
		uint32_t plane_words = 0;             // the plane buffer's size
		int w = 0, h = 0;                     // the picture, fine pixels
	};

	// fb_stride / fb_lines / the framebuffer the packet shows are worked out from the packet; n is VDP1's scale
	bool setup(const frame_packet &p, int n, const mame_quirks &q, frame_data &out);

	// widescreen, as vdp2_draw's: the picture's shape, VDP1's framebuffer margin (native pixels), the NBGs kept to the
	// 4:3 middle (-1: those fixed to the screen across)
	double aspect = 4.0 / 3.0;
	int fb_cap = 0, hud_layers = -1;
	int wing_variant = 2;                     // the wings beside full-screen kept panels (vdp2_draw.cpp): -1 off
	bool sharp = false;                       // anti-aliased nearest (its footprints worked out for the rotation planes)
	bool backdrop_smooth = false;             // the background filter: Smooth (gpu_renderer::set_backdrop_filter)
	bool smooth_shadows = false;              // Shadows: Smooth (gpu_renderer::set_smooth_shadows; gpu_shared.h)
	bool lighting = false;                    // Lighting on: lit sprite dots (gpu_renderer::set_lighting; gpu_shared.h)
	bool floor_plane = false;                 // the floor as one plane, above 1x (gpu_renderer::set_floor_plane; gpu_vdp2.cpp fit_floor)
	// smooth motion's in-between pictures, as VF1 Recomp moves its sky by the blended scroll (model1_interp.cpp:
	// smooth_sky_shift): taken mix_t (0-1) of the way from mix_from's values to mix_to's, the rotation planes' parameter
	// tables (matrix, screen start and steps, viewpoint, centre, shift, scaling, coefficient start) and NBG0-3's scroll
	// (and NBG0/1's zoom), each only when both packets have the packet's own set-up for it and the step is a move, not
	// a jump; null (the default): the packet's own values
	const frame_packet *mix_from = nullptr, *mix_to = nullptr;
	double mix_t = 0;
	// the floor's own pair, when it differs (gpu_render.cpp compose_smooth: the packets the two updates' lists were drawn
	// in): the rotation planes' tables blended between these instead, t from 0 (at 0, floor_from's own)
	const frame_packet *floor_from = nullptr, *floor_to = nullptr;
	double floor_t = 0;
	// The backdrop's glide (gpu_vdp2.cpp: mix_nbg_scroll): a scroll that moves in small steps with stills between them
	// is drawn moving on through the stills, each step spread over the time the one before it took (6 frames at most).
	// What it carries from picture to picture, per NBG and direction; kept with smooth motion's other state
	// (gpu_render.cpp) and cleared with it
	struct glide_axis
	{
		bool on = false;              // known: the in-betweens so far follow on from each other
		uint64_t to = 0;              // the update (its packet's frame) the last in-between went towards
		int64_t target = 0;           // its value, 1/256 dots, counted on from the first (no wrap)
		int64_t from = 0;             // the glide: from this value, at moment `start` (frames), over `len` frames
		double start = 0, len = 1;
		uint64_t stepped_at = 0;      // the update the last step came with (0: none yet), and its way (-1, 1)
		int dir = 0;
	};
	struct scroll_glide
	{
		glide_axis ax[4][2];
		uint16_t setup[16] = {};      // the layers' set-up the glides are for
		bool setup_known = false;
		void clear() { *this = scroll_glide{}; }
	};
	// and, for the glide, the two updates' packets and how far between them when the in-between is at either one
	// (glide_t 0 or 1: their own scroll, the glide's lag taken off), and the state (null: no glide, linear as before)
	const frame_packet *glide_from = nullptr, *glide_to = nullptr;
	double glide_t = 0;
	scroll_glide *glide = nullptr;

	std::vector<std::string> unported;
	void note(const std::string &what);

	static const uint32_t data_cram = 0x20000, data_regs = 0x20400, data_words = 0x20500;

private:
	struct frame;
	struct plane_cache
	{
		std::vector<int32_t> key;
		uint32_t map_lo = 0, map_hi = 0, tile_lo = 0, tile_hi = 0;
		bool dirty = true;
		int word0 = -1, words = 0;            // where it is in the plane buffer
	};
	plane_cache m_plane[2];
	uint32_t m_plane_words = 0;
	std::vector<uint8_t> m_vram = std::vector<uint8_t>(0x100000), m_cram = std::vector<uint8_t>(0x1000);
	std::vector<uint8_t> m_prev_vram = std::vector<uint8_t>(0x100000);
	std::vector<uint16_t> m_regs = std::vector<uint16_t>(0x100);   // the packet's registers (the NBGs' scroll blended in smooth motion)
	// the wings' procedural texture for the current picture shape, and what it was made for (vdp2_draw's m_wing_tex)
	std::vector<float> m_wing_tex;
	std::vector<int> m_wing_key;
};

} // namespace stv

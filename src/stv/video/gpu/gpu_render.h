// The ST-V picture on the GPU: the same job as stv::renderer (video/render.h), replaying frame packets into VDP1's
// framebuffers and composing VDP2's layers over them, at any scale, with compute shaders through SDL_GPU (Metal on
// Macs, Vulkan or Direct3D 12 elsewhere). Ours. The pixels follow the CPU renderer's (vdp1_draw.cpp, vdp2_draw.cpp)
// rule for rule, so that at the same scale and profile the two pictures are the same:
//  - VDP1's two framebuffers live on the GPU at the fine scale. Each command list is turned into primitives on the
//    CPU (gpu_vdp1: MAME's rows between edges, or the hardware's lines from edge to edge) and drawn by a thread a
//    row or line, every pixel kept by command order through a serial number beside it (gpu_shared.h).
//  - VDP2's picture is one thread a fine pixel, from the registers decoded on the CPU and per-line tables
//    (gpu_vdp2): back screen, NBG0-3, RBG0, sprites, priorities, colour calculation and offset, windows, shadows.
// The picture stays on the GPU in a texture a player can draw (texture(), on the player's own SDL_GPU device);
// picture() reads it back for screenshots and checks.
//
// Widescreen as the CPU renderer draws it: VDP1's framebuffers with margins left of x 0 and clips widened, VDP2's
// layers drawn past the 4:3 edges (HUDs kept in the middle), and the wings beside full-screen panels.
#pragma once
#include "../frame.h"
#include "../mame_quirks.h"
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace stv {

class gpu_renderer
{
public:
	// On `sdl_gpu_device` (an SDL_GPUDevice *: a player's SDL "gpu" renderer's, so its textures can be drawn
	// straight away), or a device of its own when null. Null if SDL_GPU or the shaders aren't there.
	static std::unique_ptr<gpu_renderer> create(int scale = 1, const mame_quirks &profile = mame_quirks::mame(), void *sdl_gpu_device = nullptr);
	~gpu_renderer();

	void set_scale(int scale);                 // takes effect from the next erase, as stv::renderer's
	void reset();                              // as made: framebuffers cleared, cached rotation planes forgotten
	int scale() const;
	void set_mame_quirks(const mame_quirks &q);
	// widescreen, as stv::renderer's: the picture's shape (4:3 as the arcade; e.g. 16.0 / 9: VDP1's framebuffers get
	// margins, cleared when this changes), the NBGs kept to the 4:3 middle (-1: those fixed to the screen across),
	// and the wings beside full-screen panels kept in the middle (-1 off, 0-3 the variants)
	void set_aspect(double aspect);
	double aspect() const;
	void set_hud_layers(int mask);
	void set_wings(int variant);
	// draw commands whose 3D the packets carry (vdp1_cmd3d) from it: unrounded corners, sub-pixel edges,
	// perspective-correct textures and Gouraud (off, the default: every command as VDP1 draws it)
	void set_3d(bool on);
	bool use_3d() const;
	// anti-aliased nearest ("sharp"): the rotation planes' texels and those of 3D commands (hardware path, not shadows or
	// meshes) stay solid blocks with their edges blended over about an output pixel; transparent texels and end codes
	// keep a hard edge. The 3D's blends are done on the composed picture (VDP1's pixels are palette words), from aux
	// words beside the framebuffer as many as the framebuffer mode in use has (off, the default: every texel exactly as
	// the hardware's)
	void set_sharp(bool on);
	bool sharp() const;
	// edge anti-aliasing (VF1's Antialiasing "Low": the edges smoothed after drawing): each pixel of a 3D command's
	// (hardware path) along its outer edges blended with the picture's dot outside the edge, by how little of the
	// pixel the polygon covers; done on the composed picture, so whatever is behind shows (off, the default)
	void set_edge_aa(bool on);
	bool edge_aa() const;
	// the background filter, VF2 Recomp's "Background filter: Smooth" (model2a::set_backdrop_filter): the stage backdrops
	// (the NBGs behind RBG0, the floor, while it shows: VF Remix's sky and sea, VF Kids' scenery) softened a touch (a
	// Gaussian of 0.6 of their dots) and enlarged with straight lines between their dots' middles instead of as blocks;
	// whether each dot shows, its priority and colour calculation stay its own, and the layers in front (scores, text)
	// stay sharp. Above 1x only (off, the default: every dot exactly as the hardware's)
	void set_backdrop_filter(bool smooth);
	bool backdrop_filter() const;
	// Shadows, VF1 Recomp's Display > Shadows: Smooth (model1::set_arcade_shadows off): the fighters' shadows, which VF
	// Remix and VF Kids draw as solid black discs flattened on the floor, instead halve the picture under them once, as
	// a VDP2 shadow; the fighters, drawn over them, are left alone. Above 1x, VDP1's hardware path and an 8-bit
	// framebuffer only (gpu_shared.h, V1F_SOFT_SHADOW). Off, the default: Arcade, as the board draws them
	void set_smooth_shadows(bool on);
	bool smooth_shadows() const;
	// Thrown corners hidden: a distorted sprite or polygon (2D, VDP1 command types 2-4) with one corner 512 native dots
	// or more from the middle of the other three and 8 times or more as far as those lie apart is left out. The games'
	// own projection throws a corner that has passed the camera across the screen now and then: VF Remix's ring-edge
	// strip, a thin orange line across the sky for one update (frame 3383 of the 4K match, corner (841, -12) against
	// three at x -589..-511). Off, the default: every command drawn, as the board does (docs/step4-picture.md)
	void set_hide_thrown(bool on);
	bool hide_thrown() const;
	// Smooth motion's floor with its 3D: the rotation planes (VF Remix's ring top) drawn from the frames the 3D's lists
	// were drawn in, not shown in. The game writes the floor's table as it draws the list, and VDP2 uses it at once
	// while VDP1 shows the list from its next swap, so the board's floor runs an update ahead of the 3D made with it;
	// blended between updates the ring's top slid along its own sides (VDP1 strips), up to 5 dots at 3x, a wobble.
	// Above 1x, with smooth motion only. Off, the default: the floor of the frame shown, as the board (compose_smooth)
	void set_floor_with_3d(bool on);
	bool floor_with_3d() const;
	// The floor as one plane: a rotation plane drawn with a per-line coefficient table (VF Remix's ring) takes each fine
	// line's coefficient from the flat floor fitted to the table's entries, not from the entries as rounded (a native
	// line's band of the floor each sliding its own way as the camera moves: the sand swimming in streaks). Above 1x
	// only; a table that isn't one flat floor (an entry more than 2 steps off) keeps its own. Off, the default: the
	// board's (gpu_vdp2.cpp, fit_floor)
	void set_floor_plane(bool on);
	bool floor_plane() const;
	// Lighting, VF1 Recomp's Model 1 light on the fighters (VF Remix's Display > Lighting; docs/lighting.md): each 3D
	// command drawn from its 3D (hardware path, above 1x, an 8-bit framebuffer; not the stage's own models, shadows,
	// Gouraud or meshes) lit as Model 1 lights a polygon, brightness = ambient + diffuse * max(0, N.L), its texture's
	// colours times that. Mode 0 off (the default: every dot as the board's), 1 hard edge (one shade a polygon, from its
	// own normal, as Model 1), 2 soft (normals averaged over the corners polygons share, blended across). The light
	// is the packet's stage's (frame_packet::stage); a world light is turned by the camera's turn, read from the floor
	// (rotation parameter table A, while RBG0 shows); no floor or no stage of the set: `other`, fixed to the camera.
	struct light_scene
	{
		bool world = false;                  // dir is the world's (turned with the camera), else the view's
		float dir[3] = { -0.4f, 0.75f, -0.5f };   // toward the light. World: x, z along the floor's plane X, Y; y up.
		                                     // View: x right, y up, z into the screen. Made unit length
		float ambient = 0.75f, diffuse = 0.38f;
		bool pulse = false;                  // VF1 Sarah's: the light's length 0.5 to 1.7 and back every 256 frames
	};
	struct light_set
	{
		std::vector<light_scene> stages;     // by frame_packet::stage
		light_scene other;
		float cap = 1.61f;                   // brightness at most (64ths kept: 127 / 64 is the most there is room for)
		// the game's projection (gpu_vdp1::light): a view point (x, y, z) at (cx + x f / (sx z), cy - y f / z)
		float cx = 351, cy = 27, sx = 0.5f, focal = 849.4911f;
	};
	static light_set vf_remix_lights();      // VF Remix's stages lit by VF1's matching stages (docs/lighting.md)
	void set_lighting(int mode, const light_set &lights);
	int lighting() const;
	// the light a list drawn in packet p is lit by at game time g (frame numbers), in its 3D's view space, from its
	// stage and the floor's turn (yaw: radians, the turn the floor's table gives, when `floor`); for tests and tools
	struct light_now { bool floor = false; double yaw = 0; int scene = -1; float L[3] = {}; float ambient = 0, diffuse = 0; };
	light_now light_at(const frame_packet &p, double g) const;

	// stv::renderer::apply: replay p's VDP1 operations, then compose the picture VDP2 shows (compose = false: a
	// player behind skips the composition). The GPU's work is submitted, not waited for (but see set_wait).
	void apply(const frame_packet &p, bool compose = true);
	// VDP2's picture of p over the framebuffer VDP1 shows, without replaying p's VDP1 operations (after apply(p, false))
	void compose(const frame_packet &p);

	// Smooth motion, as VF1 Recomp's (model1_interp.cpp): the games move their 3D 30 times a second (a new command list
	// every second frame), so pictures between two game updates are drawn by blending. With set_smooth on, apply keeps
	// the command lists VDP1 shows, a game update each; compose_smooth then draws the picture for game time g (frame
	// numbers, fractional): the update shown at g with its 3D commands (vdp1_cmd3d, matched by id) moved back toward
	// the update before, as far as g is from the update's start, and VDP2 from the packet of that moment (recent: the
	// last few packets applied). One game update behind the newest, never ahead of it. Unmatched and 2D commands are
	// drawn as the newer update has them. False when it can't (no 3D, too few updates, MAME's path): compose as usual.
	void set_smooth(bool on);
	bool smooth() const;
	// (rotation: the floor's parameters asked to blend too, between the packets of from and to; see gpu_vdp2.h)
	struct smooth_info { uint64_t from = 0, to = 0, vdp2_frame = 0; double t = 0; uint32_t blended = 0, total = 0; bool rotation = false; };
	bool compose_smooth(double g, const std::vector<const frame_packet *> &recent, smooth_info *info = nullptr);

	int width() const;                         // the picture: the native size times the scale
	int height() const;

	// The last composed picture as an SDL_GPUTexture * (RGBA8, width() x height(), sampler and compute storage
	// usage), on the renderer's device. A few are used in turn, so one handed out stays untouched for the next two
	// applies. texture_generation() changes when they are made again (a new size).
	void *texture() const;
	uint64_t texture_generation() const;
	void *device() const;                      // the SDL_GPUDevice *

	// the last composed picture read back (waits for the GPU): 0x00RRGGBB, row by row
	const std::vector<uint32_t> &picture();

	// tests and timing: wait for each apply's GPU work, and time it (and STV_GPU_DEBUG=bits, tests only, leaves out of
	// the composition 1 the NBGs, 2 RBG0, 4 the sprites, or 8 everything, to time the parts)
	void set_wait(bool wait, bool apart = true);   // apart: VDP1's work submitted and timed on its own (else gpu_ms
	                                               // is the whole frame's, as a player submits it)
	struct timing { double cpu_ms = 0, gpu_ms = 0, vdp1_gpu_ms = 0; uint32_t vdp1_units = 0, vdp1_dispatches = 0; };
	timing last_timing() const;               // gpu_ms: submit to done, VDP2's part when vdp1_gpu_ms is VDP1's
	                                          // (only with set_wait(true): then the two are submitted apart)
	std::vector<std::string> unported() const;

	// The start-up self-check of VF1-VF3 Recomp's "Auto" renderer: a test scene (test_scene: made up here, no game
	// data), then any packets given (a game's first pictures), drawn by a fresh GPU renderer on `sdl_gpu_device` and
	// by the CPU renderer at the same scale and profile, the pictures compared pixel for pixel. False (and why) on a
	// difference, an error or no GPU: the host then draws on the CPU for the run. Costs a few frames' time.
	static bool self_check(void *sdl_gpu_device, int scale, const mame_quirks &profile, const std::vector<frame_packet> &first = {},
			std::string *why = nullptr);
	static std::vector<frame_packet> test_scene();
	const char *device_name() const;

private:
	gpu_renderer();
	struct impl;
	std::unique_ptr<impl> m;
};

} // namespace stv

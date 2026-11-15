// The ST-V picture: VDP1's framebuffers replayed from frame packets (video/frame.h) and VDP2's layers composed over
// them, as MAME 0.289's saturn_v.cpp does (LGPL, read as documentation, no code taken). Ours.
//
// At scale 1 the picture is meant to match the reference's snapshots pixel for pixel. At scale N every VDP1
// framebuffer and VDP2 layer is drawn N times finer (polygon edges, rotation planes, zoomed backgrounds), not
// stretched afterwards. vdp1_draw.h and vdp2_draw.h say how; mame_quirks.h lists where MAME is copied although the
// hardware does otherwise.
#pragma once
#include "frame.h"
#include "mame_quirks.h"
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace stv {

class renderer
{
public:
	// profile: mame_quirks::mame() draws as MAME 0.289 (the snapshots), mame_quirks::hardware() as the hardware
	explicit renderer(int scale = 1, const mame_quirks &profile = mame_quirks::mame());
	~renderer();
	void set_scale(int scale);                 // takes effect from the next erase (the framebuffers start over)
	int scale() const;

	// replay p's VDP1 operations into this renderer's framebuffers, then compose the picture VDP2 shows. A player
	// that is behind passes compose = false for all but the newest packet: VDP1's replay can't be skipped, the
	// composition can.
	void apply(const frame_packet &p, bool compose = true);

	int width() const;                         // the picture in pixels: the native size times the scale
	int height() const;
	const std::vector<uint32_t> &picture() const;   // 0x00RRGGBB, row by row

	struct timing { double vdp1_ms = 0, vdp2_ms = 0; };
	timing last_timing() const;                // the last apply: VDP1 replay and VDP2 composition
	std::vector<std::string> unported() const; // features met that aren't drawn (or only roughly)
	void set_mame_quirks(const mame_quirks &q);   // change the profile (or single quirks) between frames

	// widescreen: the picture's shape (4.0 / 3 as the arcade; e.g. 16.0 / 9). Wider pictures add
	// round(native width x aspect / (4/3)) - native width dots, half each side, times the scale; VDP1's framebuffers
	// get margins (cleared when this changes) and clips and erases at the 4:3 edges move out to the new ones. The
	// game must also be patched to keep what lands there (machine/widescreen.h).
	void set_aspect(double aspect);
	double aspect() const;
	// which NBGs (bit k = NBGk) are HUDs kept in the 4:3 middle; -1 (default): the ones fixed to the screen across
	void set_hud_layers(int mask);
	// beside full-screen panels kept in the middle, the widescreen picture's sides continue the panel: -1 off,
	// 0 flat, 1 brushed, 2 brushed and shaded (default), 3 soft noise and shaded (vdp2_draw.cpp, "widescreen wings")
	void set_wings(int variant);

private:
	struct impl;
	std::unique_ptr<impl> m;
};

} // namespace stv

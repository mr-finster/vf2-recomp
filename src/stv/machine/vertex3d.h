// The 3D behind VDP1's commands, read from each game's own projection (video/frame.h: vdp1_cmd3d). Ours.
//
// Both games project their models on the SH-2s, round the screen points to whole pixels and build VDP1 quads from
// them, so the depth and the fraction of a pixel are gone by the time VDP1 draws. This watches the games' projection
// and polygon code as it runs (a per-instruction hook on a few PCs; the emulation itself is untouched), keeps each
// polygon's corners before rounding and their 1/depth, and when VDP1 has recorded a command list it fills that list's
// cmds3d by matching each command's four corners to those polygons. See docs/vertex3d.md.
//
// Attach once, after the board is made and after anything else that sets the CPUs' trace hooks (it chains to them).
// Only lists recorded for renderers (vdp1::record) get cmds3d.
#pragma once
#include "stv.h"
#include <cstdint>
#include <memory>

namespace stv {

struct vertex3d
{
	struct stats
	{
		uint64_t lists = 0, cmds = 0, distorted = 0, matched = 0;   // commands seen, type-2 (distorted sprite) ones, filled
		uint64_t polys = 0, polys_bad = 0;                          // polygons kept from the game's code, and refused
		uint64_t ambiguous = 0;                                     // commands whose corners fit two different polygons
		uint64_t past = 0;                                          // VF Remix: commands with a corner past the camera (valid 2)
		double worst_dx = 0, worst_dy = 0;                          // largest |unrounded - command corner|, in dots
		double host_ms = 0;                                         // time spent in matching (list ends)
	};
	virtual ~vertex3d() = default;
	virtual const stats &counts() const = 0;
	virtual void detach() = 0;   // restore the CPUs' trace hooks and VDP1's list hook

	// for VF Remix and VF Kids; nullptr for anything else
	static std::unique_ptr<vertex3d> attach(board &b);
};

} // namespace stv

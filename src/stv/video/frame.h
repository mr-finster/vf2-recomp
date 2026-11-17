// What a renderer needs to draw one frame, captured from the board where MAME draws: VDP1's framebuffer operations
// in order (erases, buffer swaps, and each command list as it ran, with VDP1 VRAM as it was then), and VDP2's
// registers, VRAM and CRAM at MAME's screen update (the frame update after VBLANK). Ours.
//
// MAME draws a VDP1 list the moment it starts and composes the screen at each frame update. Recording both lets a
// renderer replay them at any scale, on another thread, without touching the machine: VDP1's pixels never reach
// the CPUs on these boards, so the machine runs the same whether or not anything is drawn.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace stv {

// one draw command (control word 0x0-0x7) as the walk met it, with the clipping and local origin it saw
struct vdp1_cmd
{
	uint32_t addr = 0;                                   // byte address of its 32-byte record in VDP1 VRAM
	int16_t sys_x1 = 0, sys_y1 = 0;                      // system clip: 0,0 to these (set by command 0x9)
	int16_t user_x0 = 0, user_y0 = 0, user_x1 = 0, user_y1 = 0;   // user clip (command 0x8)
	int16_t local_x = 0, local_y = 0;                    // local coordinates (command 0xA)
};

// The 3D behind a draw command, when the game's own projection could be read (machine/vertex3d.h): its corners
// before the game rounded them to whole pixels, and their depth. Renderers use it for perspective-correct texturing,
// sub-pixel edges and blending between frames; without it they draw the command as VDP1 does.
struct vdp1_cmd3d
{
	float x[4] = {}, y[4] = {};                          // corners A-D in VDP1's coordinates (as the command's own XA..YD,
	                                                     // before local coordinates are added), not rounded
	float w[4] = {};                                     // 1 / depth at each corner (any scale the same within a frame; > 0)
	uint8_t valid = 0;                                   // 0: nothing known, draw as VDP1 does
	uint8_t pad[1] = {};                                 // (pad[0]: set only in smooth motion's in-between copies: not drawn)
	uint8_t scenery = 0;                                 // 1: one of the stage's own models (VF Remix's ring edge), not a
	                                                     // fighter's (Lighting lights the fighters only)
	uint8_t spare = 0;
	uint32_t id = 0;                                     // which polygon of which model, the same from frame to frame where
	                                                     // the game's tables allow (0: unknown), for blending between frames
};

struct vdp1_event
{
	enum kind_t : uint8_t { config = 0, erase = 1, swap = 2, draw = 3 } kind = config;
	uint8_t fb = 0;                                      // erase, draw: which framebuffer (0 or 1); swap: the new display one
	uint16_t tvmr = 0, fbcr = 0, ptmr = 0;               // VDP1 registers at the time
	uint16_t ewdr = 0, ewlr = 0, ewrr = 0;               // erase: the erase colour and rectangle registers
	uint8_t fb_mode = 0, double_interlace = 0;           // config: MAME's framebuffer mode (TVM) and DIE
	std::shared_ptr<const std::vector<uint8_t>> vram;    // draw: VDP1 VRAM (0x80000 bytes, big-endian) when the list ran
	std::vector<vdp1_cmd> cmds;                          // draw: the draw commands, in walk order
	std::vector<vdp1_cmd3d> cmds3d;                      // draw: the 3D behind each of cmds, same order; empty when not read
};

struct frame_packet
{
	uint64_t frame = 0;                                  // frame updates so far (the reference's Lua frame_done n;
	                                                     // its snapshot k, 0000.png up, is frame 600 * (k + 1))
	uint64_t vblank_frame = 0;                           // VBLANK-ins so far (the reference's state.tsv frame)
	std::vector<uint16_t> vdp2_regs;                     // 0x100 words from 0x05F80000
	std::vector<uint8_t> vdp2_vram, vdp2_cram;           // 0x80000 and 0x1000 bytes, big-endian
	uint8_t odd = 0;                                     // VDP2's odd-field bit (TVSTAT ODD) at the update
	uint8_t vdp1_display = 0;                            // which VDP1 framebuffer VDP2 shows
	uint8_t vdp1_fb_mode = 0, vdp1_double_interlace = 0; // VDP1's framebuffer mode now
	uint16_t vdp1_tvmr = 0, vdp1_fbcr = 0;
	int16_t stage = -1;                                  // the game's stage at the update (VF Remix: byte 0x0609EA91,
	                                                     // VF Kids: 0x060E0003), for display choices made by stage (the
	                                                     // host's Lighting); -1 not known (packets from before STF3)
	std::vector<vdp1_event> vdp1;                        // VDP1 operations since the previous packet, in order
};

bool save_packet(const frame_packet &p, const std::string &path);
bool load_packet(frame_packet &p, const std::string &path);

} // namespace stv
